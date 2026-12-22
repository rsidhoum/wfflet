/*
MIT License

Copyright (c) 2026 Romain Sidhoum

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

*/

/*
 * wff -- command-line toolbox for Wfflet (C99).
 * Build: cc -std=c99 -O2 wff.c -o wff
 * Put the Wfflet headers next to this file (or use -I).
 * Every nonblank input line is a separate request (except proof and
 * DIMACS commands). See wff --help.
 */
#include "wfflet.h"
#include "wffproof.h"
#include "tptp.h"
#include "wffprint.h"
#include "wffdimacs.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <setjmp.h>
#include <errno.h>
#include <limits.h>


typedef wff_node N;
typedef const N C;
typedef union mem mem;
union mem { struct { mem *next; } h; long double align; void *ptr; };
static mem *memory;
static size_t used, steps, serial;
static size_t proof_lineno, proof_step_id;
static jmp_buf error_jump;

static void die(const char *msg) {
    if (proof_lineno) {
        printf("Error at proof line %zu",proof_lineno);
        if (proof_step_id) printf(" (step %zu)",proof_step_id);
        printf(": %s\n",msg);
    } else printf("Error: %s\n", msg);
    longjmp(error_jump, 1);
}
static void *alloc(size_t n) {
    mem *p;
    const size_t limit = 128u * 1024u * 1024u;
    if (n > limit - used || sizeof *p > limit - used - n)
        die("memory limit");
    p = malloc(sizeof *p + n);
    if (!p) die("out of memory");
    p->h.next = memory; memory = p; used += sizeof *p + n;
    return p + 1;
}
static void reset(void) {
    while (memory) { mem *p = memory; memory = p->h.next; free(p); }
    used = steps = serial = proof_lineno = proof_step_id = 0;
}
static N *copy(C *a) {
    N *n = alloc(sizeof *n);
    *n = *a; n->next = NULL;
    return n;
}
static N *node(wff_kind k, N *l, N *r) {
    N n = {.kind=k, .left=l, .right=r};
    return copy(&n);
}
static int same_text(C *a, C *b) {
    return a->len == b->len && (!a->len || !memcmp(a->text,b->text,a->len));
}
static N *leaf(wff_kind k, const char *s, size_t len) {
    char *t = alloc(len+1);
    N n = {.kind=k, .text=t, .len=len};
    memcpy(t,s,len); t[len]=0;
    return copy(&n);
}
static size_t idx(C *n) {
    size_t i = 0;
    for (size_t j=0;j<n->len;j++) {
        unsigned d = (unsigned)(n->text[j]-'0');
        if (d>9 || i>(SIZE_MAX-d)/10) die("index too large");
        i=i*10+d;
    }
    return i;
}
static N *index_node(size_t i) {
    char b[3*sizeof(size_t)+1];
    size_t len=(size_t)snprintf(b,sizeof b,"%zu",i);
    return leaf(WFF_INDEX,b,len);
}
static N *copy_list(C *a) {
    N *l=NULL, **p=&l;
    for (;a;a=a->next) { *p=copy(a); p=&(*p)->next; }
    return l;
}
/* Canonical flattened applications, including after substitution. */
static N *apply(N *head, N *args) {
    if (!args) return copy(head);
    if (head->kind == WFF_CALL) {
        N *r=copy(head), **p=&r->right;
        r->right=copy_list(head->right);
        while (*p) p=&(*p)->next;
        *p=args; return r;
    }
    return node(WFF_CALL,head,args);
}

/* Generic tree walk. next is a list link, not a child of a term.
 * Type annotations are rigid, and are not traversed as term variables. */
typedef N *(*rewrite)(C *, size_t, const void *);
static N *map_list(C *n, size_t d, const void *ctx, rewrite f) {
    N *l=NULL, **p=&l;
    for (;n;n=n->next) {
        *p=copy(f(n,d,ctx)); p=&(*p)->next;
    }
    return l;
}
static N *children(C *n, size_t d, const void *ctx, rewrite f) {
    N *r=copy(n);
    if (n->left) r->left=f(n->left,d+wff_is_binder(n->kind),ctx);
    if (n->right) {
        if (n->kind==WFF_CALL || n->kind==WFF_SUBST) r->right=map_list(n->right,d,ctx,f);
        else r->right=f(n->right,d,ctx);
    }
    if (r->kind==WFF_CALL) return apply(r->left,r->right);
    return r;
}

typedef struct env { C *name; const struct env *up; } env;

/* Named or mixed syntax -> locally nameless. */
static N *db(C *n, size_t depth, const void *ctx) {
    const env *e=ctx;
    if (n->kind==WFF_NAME) {
        size_t i=0;
        for (;e;e=e->up,i++)
            if (e->name->text && same_text(n,e->name)) return index_node(i);
    }
    if (wff_is_binder(n->kind)) {
        env s={n,ctx};
        N *r=copy(n); r->text=NULL; r->len=0;
        r->left=db(n->left,depth+1,&s);
        return r;
    }
    return children(n,depth,ctx,db);
}
static int has_name(C *n, C *name) {
    for (;n;n=n->next)
        if ((n->kind==WFF_NAME && same_text(n,name)) ||
            has_name(n->left,name) || has_name(n->right,name)) return 1;
    return 0;
}
typedef struct { C *root; const env *e; } naming;
static N *named(C *n, size_t depth, const void *ctx) {
    const naming *c=ctx;
    if (n->kind==WFF_INDEX) {
        const env *e=c->e;
        size_t i=idx(n);
        while (e && i) { e=e->up; --i; }
        if (e) return copy(e->name);
    }
    if (wff_is_binder(n->kind)) {
        N *r=copy(n), *name;
        char b[64];
        do {
            size_t len=(size_t)snprintf(b,sizeof b,"_v%zu",serial++);
            name=leaf(WFF_NAME,b,len);
        } while (has_name(c->root,name));
        env s={name,c->e};
        naming child={c->root,&s};
        r->text=name->text; r->len=name->len;
        r->left=named(n->left,depth+1,&child); return r;
    }
    return children(n,depth,ctx,named);
}
static N *pretty(C *n) {
    naming c={n,NULL}; serial=0;
    return named(n,0,&c);
}

/* Lift free indices by the number of enclosing binders. */
static N *shift(C *n,size_t d,const void *ctx) {
    size_t k=*(const size_t *)ctx;
    if (n->kind==WFF_INDEX && k) {
        size_t i=idx(n);
        if (i>=d) {
            if (i>SIZE_MAX-k) die("index overflow");
            return index_node(i+k);
        }
    }
    return children(n,d,ctx,shift);
}

/* Open one binder: [0 := arg], decrement more distant indices. */
static N *open_body(C *n,size_t d,const void *ctx) {
    if (n->kind==WFF_INDEX) {
        size_t i=idx(n);
        if (i==d) return shift(ctx,0,&d);
        if (i>d) return index_node(i-1);
    }
    return children(n,d,ctx,open_body);
}
static int same(C *a,C *b) {
    while (a && b) {
        if (a->kind!=b->kind || !same_text(a,b) ||
            !same(a->type_node,b->type_node) || !same(a->left,b->left) ||
            !same(a->right,b->right)) return 0;
        a=a->next; b=b->next;
    }
    return !a && !b;
}
static int same_term(C *a,C *b) {
    N x=*a,y=*b; x.next=y.next=NULL;
    return same(&x,&y);
}
static int target(C *a,C *b,size_t depth) {
    if (a->kind!=b->kind) return 0;
    if (a->kind==WFF_NAME) return same_text(a,b);
    if (a->kind==WFF_INDEX) {
        size_t i=idx(a);
        return i>=depth && i-depth==idx(b);
    }
    return 0;
}
/* Parallel, capture-avoiding substitution (not recursive on replacements). */
static N *replace(C *n,size_t d,const void *ctx) {
    for (C *b=ctx;b;b=b->next)
        if (target(n,b->left,d)) return shift(b->right,0,&d);
    return children(n,d,ctx,replace);
}
static N *subst(C *n,size_t d,const void *ctx) {
    (void)ctx;
    N *r=children(n,d,NULL,subst);
    if (r->kind!=WFF_SUBST) return r;
    for (C *a=r->right;a;a=a->next)
        for (C *b=a->next;b;b=b->next)
            if (target(a->left,b->left,0)) die("duplicate substitution target");
    return replace(r->left,0,r->right);
}

/* Leftmost-outermost beta reduction, under every logical constructor.
 * Do not normalize the argument before contracting a redex. */
static N *beta_step(C *n,size_t d,const void *ctx) {
    int *changed=(int *)ctx;
    if (*changed) return copy(n);
    if (n->kind==WFF_CALL && n->left->kind==WFF_LAMBDA) {
        N *r=open_body(n->left->left,0,n->right);
        *changed=1;
        return apply(r,copy_list(n->right->next));
    }
    if (n->kind==WFF_SUBST || n->kind==WFF_BINDING)
        die("evaluate explicit substitutions first (use norm)");
    return children(n,d,ctx,beta_step);
}
static N *beta(C *n) {
    for (;;) {
        int changed=0;
        N *r=beta_step(n,0,&changed);
        if (!changed) return r;
        if (++steps>10000) die("beta reduction limit (possibly divergent)");
        n=r;
    }
}
static N *norm(C *n) { return beta(subst(db(n,0,NULL),0,NULL)); }

/* Translate quantifiers into epsilon terms in the same representation. */
static N *epsilon(C *n,size_t d,const void *ctx) {
    N *r=children(n,d,ctx,epsilon);
    if (r->kind==WFF_FORALL || r->kind==WFF_EXISTS) {
        N *e=copy(r);
        e->kind=WFF_EPSILON;
        if (r->kind==WFF_FORALL) e->left=node(WFF_NOT,r->left,NULL);
        return open_body(r->left,0,e);
    }
    return r;
}

/* First-order syntactic unification over the applicative term algebra.
 * All free names are variables; indices and constructors are rigid.
 * Worklists, not recursive unification calls. */
typedef struct rule { C *var,*value; struct rule *next; } rule;
typedef struct job { C *a,*b; size_t depth; struct job *next; } job;
static C *deref(C *n,const rule *s) {
    while (n && n->kind==WFF_NAME) {
        const rule *r=s;
        while (r && !same_text(n,r->var)) r=r->next;
        if (!r) break;
        n=r->value;
    }
    return n;
}
static void push(job **q,C *a,C *b,size_t d) {
    job *j=alloc(sizeof *j);
    *j=(job){a,b,d,*q}; *q=j;
}
/* Occurs check and scope check. A free name's substitution must be closed
 * with respect to bound indices; internal binders are allowed. */
static int admissible(C *var,C *t,const rule *s) {
    job *q=NULL; push(&q,t,NULL,0);
    while (q) {
        C *n=deref(q->a,s);
        size_t d=q->depth; q=q->next;
        if (n->kind==WFF_NAME && same_text(n,var)) return 0;
        if (n->kind==WFF_INDEX && idx(n)>=d) return 0;
        if (n->left) push(&q,n->left,NULL,d+wff_is_binder(n->kind));
        if (n->kind==WFF_CALL || n->kind==WFF_SUBST) {
            for (C *a=n->right;a;a=a->next) push(&q,a,NULL,d);
        } else if (n->right) push(&q,n->right,NULL,d);
    }
    return 1;
}
/* Split a flattened call into its prefix and last argument. */
static N *prefix(C *n,C **last) {
    C *a=n->right;
    N *l=NULL, **p=&l;
    for (;a->next;a=a->next) { *p=copy(a); p=&(*p)->next; }
    *last=a;
    return apply(copy(n->left),l);
}
static int unify_terms(C *a,C *b,rule **s) {
    job *q=NULL; push(&q,a,b,0);
    while (q) {
        a=deref(q->a,*s); b=deref(q->b,*s); q=q->next;
        if (!a || !b) { if (a!=b) return 0; continue; }
        if (a==b || (a->kind==WFF_NAME && b->kind==WFF_NAME && same_text(a,b))) continue;
        if (a->kind==WFF_NAME || b->kind==WFF_NAME) {
            if (a->kind!=WFF_NAME) { C *t=a; a=b; b=t; }
            if (!admissible(a,b,*s)) return 0;
            rule *r=alloc(sizeof *r); *r=(rule){a,b,*s}; *s=r;
            continue;
        }
        if (a->kind!=b->kind || !same_text(a,b) || !same(a->type_node,b->type_node)) return 0;
        if (a->kind==WFF_CALL) {
            C *x,*y;
            N *f=prefix(a,&x), *g=prefix(b,&y);
            push(&q,f,g,0); push(&q,x,y,0);
        } else {
            push(&q,a->left,b->left,0);
            push(&q,a->right,b->right,0);
        }
    }
    return 1;
}
static N *resolve(C *n,size_t d,const void *ctx) {
    return children(deref(n,ctx),d,ctx,resolve);
}

/* Propositional checking. Other constructors (including equality,
 * quantifiers and predicates) are opaque, alpha-canonical atoms.
 * Encode the counterexample formula with Tseitin clauses, then use DPLL.
 * Signed literals are +/- variable IDs; 0 marks an unused clause slot. */
typedef struct { size_t mark; int other; } decision;
typedef struct {
    wff_cnf cnf;
    signed char *value; /* -1 false, 0 unassigned, +1 true */
    int *trail;
    decision *decisions;
    size_t ntrail, visits;
} sat;

static void *sat_array(size_t n,size_t size) {
    if (n>SIZE_MAX/size) die("propositional encoding too large");
    return alloc(n*size);
}
static void encode(sat *s,C *l,C *r) {
    wff_cnf_sizes need;
    if (!wff_cnf_requirements(l,r,&need)) die("propositional encoding too large");
    s->cnf=(wff_cnf){
        .atoms=sat_array(need.atoms,sizeof(wff_cnf_atom)),
        .gates=sat_array(need.gates,sizeof(wff_cnf_gate)),
        .clauses=sat_array(need.clauses,sizeof(wff_cnf_clause)),
        .atom_cap=need.atoms, .gate_cap=need.gates, .clause_cap=need.clauses
    };
    if (!wff_cnf_encode(l,r,&s->cnf)) die("propositional encoding failed");
    s->value=sat_array(need.variables+1,sizeof *s->value);
    memset(s->value,0,(need.variables+1)*sizeof *s->value);
    s->trail=sat_array(need.variables,sizeof *s->trail);
    s->decisions=sat_array(need.variables,sizeof *s->decisions);
}
static void dimacs_atom(FILE *out,C *n,void *ctx) {
    (void)ctx;
    wff_print(out,pretty(n));
}
static void print_dimacs(const sat *s,int sequent) {
    puts(sequent ? "c sequent counterexample" : "c formula satisfiability");
    if (!wff_dimacs_write(stdout,&s->cnf,dimacs_atom,NULL)) die("DIMACS output failed");
}
static int lit_value(const sat *s,int lit) {
    return lit>0 ? s->value[lit] : -s->value[-lit];
}
static void assign(sat *s,int lit) {
    int v=abs(lit);
    s->value[v]=lit>0 ? 1 : -1;
    s->trail[s->ntrail++]=v;
}
static void undo(sat *s,size_t mark) {
    while (s->ntrail>mark) s->value[s->trail[--s->ntrail]]=0;
}
/* Propagate unit clauses to a fixed point. Return INT_MIN for conflict,
 * 0 for a model, or a branching literal from a shortest open clause. */
static int propagate(sat *s) {
    for (;;) {
        size_t mark=s->ntrail;
        int branch=0, best=4;
        for (size_t i=0;i<s->cnf.nclauses;i++) {
            const wff_cnf_clause *c=&s->cnf.clauses[i];
            int open=0, last=0, satisfied=0;
            for (int j=0;j<3 && c->lit[j];j++) {
                int lit=c->lit[j], v=lit_value(s,lit);
                if (v>0) { satisfied=1; break; }
                if (!v) { ++open; last=lit; }
            }
            if (satisfied) continue;
            if (!open) return INT_MIN;
            if (open==1) assign(s,last);
            else if (open<best) { best=open; branch=last; }
        }
        if (s->ntrail==mark) return branch;
    }
}
/* Iterative DPLL: decision stack stores rollback points and alternatives.
 * Satisfiable leaves retain their model; UNSAT exhausts the search tree. */
static int satisfiable(sat *s) {
    size_t depth=0;
    for (;;) {
        if (++s->visits>2000000) die("propositional search limit");
        int lit=propagate(s);
        if (!lit) return 1;
        if (lit!=INT_MIN) {
            s->decisions[depth++]=(decision){s->ntrail,-lit};
            assign(s,lit);
            continue;
        }
        while (depth) {
            decision *d=&s->decisions[depth-1];
            undo(s,d->mark);
            if (d->other) {
                assign(s,d->other);
                d->other=0;
                break;
            }
            --depth;
        }
        if (!depth) return 0;
    }
}
static void output(C *n) { wff_print(stdout,n); putchar('\n'); }
static void pair(C *n,C **a,C **b) {
    if (n->kind!=WFF_SEQUENT || !n->left || !n->right)
        die("expected exactly two expressions: A |- B");
    *a=n->left; *b=n->right;
}

/* Type inference, adapted from Wfflet's MIT-licensed typecheck example. */
/* Simply typed unification: sorts, variables, and function types. */
typedef struct ty {
    struct ty *parent, *next, *domain, *codomain;
    const char *tag;  /* concrete sort, explicit 'a, or NULL for a fresh variable */
    size_t len;
    char generated[64];
    wff_node view;
} ty;

typedef struct symbol {
    struct symbol *next;
    const wff_node *name;
    ty *type;
} symbol;

typedef struct scope {
    const struct scope *parent;
    const wff_node *binder;
    ty *type;
} scope;

typedef struct {
    wff_node *arena;
    ty **bound, *types, *formula, *context, *bad_a, *bad_b;
    symbol *symbols;
    const char *error;
    const wff_node *where;
    size_t names;
} checker;

static int equal(const char *a, size_t al, const char *b, size_t bl) {
    return a && b && al == bl && !memcmp(a, b, al);
}
static ty *fail(checker *c, const char *message, const wff_node *where) {
    if (!c->error) { c->error = message; c->where = where; }
    return NULL;
}
static ty *fresh(checker *c, const char *tag, size_t len) {
    ty *t = calloc(1, sizeof *t);
    if (!t) return fail(c, "out of memory", NULL);
    t->tag = tag; t->len = len; t->parent = t;
    t->next = c->types; c->types = t;
    return t;
}
static ty *find_type(checker *c, const char *tag, size_t len) {
    ty *t;
    for (t = c->types; t; t = t->next)
        if (equal(t->tag, t->len, tag, len)) return t;
    return NULL;
}
static ty *arrow(checker *c, ty *a, ty *b) {
    ty *t;
    if (!a || !b || !(t = fresh(c, NULL, 0))) return NULL;
    t->domain = a; t->codomain = b; return t;
}
static ty *annotation(checker *c, const wff_node *n) {
    ty *t, *a, *b;
    if (!n) return fresh(c, NULL, 0);
    if (n->kind == WFF_IMPL) {
        a = annotation(c, n->left); b = annotation(c, n->right);
        return arrow(c, a, b);
    }
    t = find_type(c, n->text, n->len);
    return t ? t : fresh(c, n->text, n->len);
}
static ty *representative(ty *t) {
    while (t->parent != t) {
        t->parent = t->parent->parent; t = t->parent;
    }
    return t;
}
static int variable(ty *t) {
    return !t->domain && (!t->tag || t->tag[0] == '\'');
}
static int occurs(ty *v, ty *t) {
    t = representative(t);
    return v == t || (t->domain && (occurs(v, t->domain) || occurs(v, t->codomain)));
}
static int unify(checker *c, ty *a, ty *b) {
    if (!a || !b) return 0;
    a = representative(a); b = representative(b);
    if (a == b) return 1;
    if (variable(a) && variable(b)) {
        if (!a->tag && b->tag) a->parent = b;
        else b->parent = a;
        return 1;
    }
    if (variable(a) || variable(b)) {
        if (!variable(a)) { ty *tmp = a; a = b; b = tmp; }
        if (occurs(a, b)) {
            fail(c, "infinite type (occurs check)", NULL);
            c->bad_a = a; c->bad_b = b; return 0;
        }
        a->parent = b; return 1;
    }
    if (a->domain && b->domain)
        return unify(c, a->domain, b->domain) && unify(c, a->codomain, b->codomain);
    if (!a->domain && !b->domain && equal(a->tag, a->len, b->tag, b->len)) return 1;
    fail(c, "incompatible types", NULL);
    c->bad_a = a; c->bad_b = b;
    return 0;
}

static const scope *lookup(const scope *e, const wff_node *n) {
    while (e && !equal(e->binder->text, e->binder->len, n->text, n->len)) e = e->parent;
    return e;
}
static const scope *lookup_index(const scope *e, const wff_node *n) {
    size_t i = 0, index = 0;
    for (; i < n->len; ++i) {
        unsigned d = (unsigned)(n->text[i] - '0');
        if (index > (SIZE_MAX - d) / 10) return NULL;
        index = index * 10 + d;
    }
    while (e && index) { e = e->parent; --index; }
    return e;
}
/* Check duplicate targets without depending on the substitution evaluator. */
static int same_target(const wff_node *a, const wff_node *b, const scope *e) {
    const scope *v;
    if (a->kind != b->kind) return 0;
    if (a->kind == WFF_NAME) return equal(a->text, a->len, b->text, b->len);
    return a->kind == WFF_INDEX && (v = lookup_index(e, a)) && v == lookup_index(e, b);
}
static ty *symbol_type(checker *c, const wff_node *n) {
    symbol **p = &c->symbols, *s;
    for (; *p; p = &(*p)->next) {
        s = *p;
        if (equal(s->name->text, s->name->len, n->text, n->len)) return s->type;
    }
    if (!(s = calloc(1, sizeof *s))) return fail(c, "out of memory", n);
    *p = s; s->name = n;
    return s->type = fresh(c, NULL, 0);
}

static ty *infer(checker *c, const wff_node *n, const scope *e);
/* At a context boundary a single formula is a singleton context. A ctx
 * parameter, a comma tree and the empty expression already denote contexts.
 * This is a type-checker convention, not a parser restriction. */
static int infer_context(checker *c, const wff_node *n, const scope *e) {
    ty *t=infer(c,n,e);
    if (!t) return 0;
    t=representative(t);
    if (!t->domain && equal(t->tag,t->len,"ctx",3)) return 1;
    return unify(c,t,c->formula);
}

static ty *infer(checker *c, const wff_node *n, const scope *e) {
    const scope *v;
    const wff_node *a;
    ty *t, *u, *result;
    if (!n) return fail(c, "missing operand", NULL);
    switch (n->kind) {
    case WFF_NUMBER: case WFF_NEG:
    case WFF_ADD: case WFF_SUB: case WFF_MUL: case WFF_DIV: case WFF_MOD:
    case WFF_LT: case WFF_LE: case WFF_GT: case WFF_GE:
        if (!(t = fresh(c, NULL, 0))) return NULL;
        if (n->kind != WFF_NUMBER && !unify(c, infer(c, n->left, e), t)) return NULL;
        if (n->kind != WFF_NUMBER && n->kind != WFF_NEG &&
            !unify(c, infer(c, n->right, e), t)) return NULL;
        return n->kind == WFF_LT || n->kind == WFF_LE ||
               n->kind == WFF_GT || n->kind == WFF_GE ? c->formula : t;
    case WFF_INDEX:
        v = lookup_index(e, n);
        return v ? v->type : fail(c, "unbound De Bruijn index", n);
    case WFF_NAME:
        v = lookup(e, n);
        return v ? v->type : symbol_type(c, n);
    case WFF_CALL:
        if (!(t = infer(c, n->left, e))) return NULL;
        for (a = n->right; a; a = a->next) {
            if (!(u = infer(c, a, e)) || !(result = fresh(c, NULL, 0)) ||
                !unify(c, t, arrow(c, u, result))) return NULL;
            t = result;
        }
        return t;
    case WFF_FORALL: case WFF_EXISTS: case WFF_EPSILON: case WFF_LAMBDA: {
        scope b = {e, n, annotation(c, n->type_node)};
        if (!b.type) return NULL;
        c->bound[n - c->arena] = b.type;
        if (n->kind == WFF_LAMBDA) return arrow(c, b.type, infer(c, n->left, &b));
        if (!unify(c, infer(c, n->left, &b), c->formula)) return NULL;
        return n->kind == WFF_EPSILON ? b.type : c->formula;
    }
    case WFF_EMPTY:
        return c->context;
    case WFF_COMMA: case WFF_SEQUENT:
        if (!infer_context(c,n->left,e) || !infer_context(c,n->right,e)) return NULL;
        return n->kind==WFF_COMMA ? c->context : c->formula;
    case WFF_SUBST:
        if (!(t = infer(c, n->left, e))) return NULL;
        for (a = n->right; a; a = a->next) {
            const wff_node *prev;
            for (prev = n->right; prev != a; prev = prev->next)
                if (same_target(prev->left, a->left, e))
                    return fail(c, "duplicate substitution target", a->left);
            if (!(u = infer(c, a->left, e)) ||
                !(result = infer(c, a->right, e)) || !unify(c, u, result)) return NULL;
        }
        return t;
    case WFF_NOT:
        return unify(c, infer(c, n->left, e), c->formula) ? c->formula : NULL;
    case WFF_EQ: case WFF_NE:
        if (!(t = infer(c, n->left, e)) || !(u = infer(c, n->right, e))) return NULL;
        return unify(c, t, u) ? c->formula : NULL;
    case WFF_AND: case WFF_OR: case WFF_XOR: case WFF_IMPL: case WFF_IFF:
        if (!unify(c, infer(c, n->left, e), c->formula) ||
            !unify(c, infer(c, n->right, e), c->formula)) return NULL;
        return c->formula;
    default:
        return fail(c, "unsupported expression", n);
    }
}

/* Unsolved types are printed as 'a, 'b, ..., 'z, 'a1, ... . */
static ty *display(checker *c, ty *t) {
    t = representative(t);
    if (!t->domain && !t->tag && !t->generated[0]) {
        do {
            size_t i = c->names++;
            if (i < 26) snprintf(t->generated, sizeof t->generated, "'%c", (int)('a' + i));
            else snprintf(t->generated, sizeof t->generated, "'%c%zu", (int)('a' + i % 26), i / 26);
        } while (find_type(c, t->generated, strlen(t->generated)));
    }
    return t;
}
/* Reuse the shared example type printer for inferred types too. */
static wff_node *type_view(checker *c, ty *t) {
    t = display(c, t);
    if (t->domain) {
        t->view.kind = WFF_IMPL;
        t->view.left = type_view(c, t->domain);
        t->view.right = type_view(c, t->codomain);
    } else {
        t->view.kind = WFF_NAME;
        t->view.text = t->tag ? t->tag : t->generated;
        t->view.len = t->tag ? t->len : strlen(t->generated);
    }
    return &t->view;
}
static void print_inferred_type(checker *c, ty *t) {
    wff_print_type(stdout, type_view(c, t));
}
static void annotate(checker *c, wff_node *n) {
    ty *t;
    if (!n) return;
    if ((t = c->bound[n - c->arena])) {
        n->type_node = type_view(c, t);
    }
    annotate(c, n->left);
    annotate(c, n->right);
    annotate(c, n->next);
}
static void print_signatures(checker *c) {
    symbol *s;
    for (s = c->symbols; s; s = s->next) {
        fwrite(s->name->text, 1, s->name->len, stdout); fputs(" : ", stdout);
        print_inferred_type(c, s->type); fputc('\n', stdout);
    }
}
static void cleanup(checker *c) {
    while (c->types) { ty *t = c->types; c->types = t->next; free(t); }
    while (c->symbols) { symbol *s = c->symbols; c->symbols = s->next; free(s); }
    free(c->bound);
}

static int check(const char *input, size_t len, wff_node *arena, wff_node *root) {
    checker c = {.arena = arena};
    ty *t;
    int status = 1;
    (void)input;
    if (len >= SIZE_MAX / sizeof *c.bound ||
        !(c.bound = calloc(len + 1, sizeof *c.bound))) {
        fputs("Out of memory\n", stdout); return 1;
    }
    c.formula = fresh(&c, NULL, 0);
    c.context = fresh(&c, "ctx", 3);
    t = c.formula && c.context ? infer(&c, root, NULL) : NULL;
    if (!t) {
        fprintf(stdout, "Type error: %s", c.error ? c.error : "unknown error");
        if (c.where && c.where->text) {
            fputs(" at ", stdout); fwrite(c.where->text, 1, c.where->len, stdout);
        }
        if (c.bad_a) { fputs(": ", stdout); print_inferred_type(&c, c.bad_a); fputs(" vs ", stdout); print_inferred_type(&c, c.bad_b); }
        fputc('\n', stdout); goto done;
    }
    annotate(&c, root);
    wff_print(stdout, root); putchar('\n');
    print_signatures(&c);
    fputs("type : ", stdout); print_inferred_type(&c, t); fputc('\n', stdout);
    status = 0;
done:
    cleanup(&c);
    return status;
}


/* Proof-table formatting policy belongs to the CLI. */
static int latex_wrap;
static void math_expr(FILE *out,C *n,int min,wff_math_style style) {
    wff_math_expr(out,n,min,style,latex_wrap);
}
static void math_inline(FILE *out,C *n,wff_math_style style) {
    wff_math_inline(out,n,style,latex_wrap);
}

/* Wfflet certificate format:
 * let NAME = term;
 * NUMBER: formula or sequent @ rule(arguments);
 * The built-in checker below handles formula refutations only.
 * Percent comments (including SZS) are ignored. One refutation per file.
 * Input statements are trusted here, not compared against a TPTP file.
 */
typedef struct proof_entry {
    size_t id;
    N *formula, *original;
    const char *rule, *annotation;
    C *args;
    int conjecture;
    struct proof_entry *next;
} proof_entry;
typedef struct {
    N *defs, *original_defs;
    proof_entry *entries;
    size_t ndefs, nsteps, ninputs;
} proof;

static char *proof_string(wffproof_slice text) {
    char *s=alloc(text.len+1); memcpy(s,text.text,text.len); s[text.len]=0; return s;
}
static N *proof_parse(wffproof_slice text,int args) {
    size_t len=text.len;
    if (len>=SIZE_MAX/sizeof(N)) die("proof expression too large");
    N *arena=alloc((len+1)*sizeof *arena);
    wff_error e;
    N *r=args ? wffproof_arguments(text,arena,len+1,&e) :
                wffproof_expr(text,arena,len+1,&e);
    if (!r && (e.kind!=WFF_OK || !args)) {
        char msg[100];
        snprintf(msg,sizeof msg,"parse error at expression byte %zu",e.offset);
        die(msg);
    }
    return r;
}
/* Numeric indices in certificates must refer to enclosing binders. */
static int locally_closed(C *n,size_t depth) {
    for (;n;n=n->next) {
        if (n->kind==WFF_INDEX && idx(n)>=depth) return 0;
        if (!locally_closed(n->left,depth+wff_is_binder(n->kind)) ||
            !locally_closed(n->right,depth)) return 0;
    }
    return 1;
}
static int proof_has_context_syntax(C *n) {
    for (;n;n=n->next) {
        if (n->kind==WFF_SEQUENT || n->kind==WFF_COMMA || n->kind==WFF_EMPTY ||
            proof_has_context_syntax(n->left) || proof_has_context_syntax(n->right)) return 1;
    }
    return 0;
}
static N *proof_norm(proof *p,C *n) {
    if (proof_has_context_syntax(n)) die("the formula checker does not support context expressions or sequents");
    N *r=subst(db(n,0,NULL),0,NULL);
    if (p->defs) r=replace(r,0,p->defs);
    r=beta(r);
    if (!locally_closed(r,0)) die("unbound De Bruijn index");
    return r;
}
static proof_entry *proof_find(proof *p,size_t id) {
    for (proof_entry *e=p->entries;e;e=e->next)
        if (e->id==id) return e;
    return NULL;
}
static proof_entry *proof_ref(proof *p,C *arg) {
    if (!arg || arg->kind!=WFF_NUMBER || !idx(arg)) die("expected a proof step reference");
    proof_entry *e=proof_find(p,idx(arg));
    if (!e) die("unknown or forward proof step reference");
    return e;
}
static void proof_def(proof *p,const wffproof_record *r) {
    if (p->entries) die("let definitions must precede proof steps");
    N *name=proof_parse(r->name,0);
    if (name->kind!=WFF_NAME || wff_cnf_constant(name)>=0) die("expected a fresh definition name");
    for (C *b=p->defs;b;b=b->next) {
        if (same_text(name,b->left)) die("duplicate let definition");
        if (has_name(b->right,name)) die("forward let reference or name capture");
    }
    N *original=proof_parse(r->formula,0);
    if (original->kind==WFF_SEQUENT) die("the formula checker does not support sequent definitions");
    N *value=proof_norm(p,original);
    if (has_name(value,name)) die("recursive let definition");
    N *b=node(WFF_BINDING,name,value);
    b->next=p->defs; p->defs=b; ++p->ndefs;
    N *raw=node(WFF_BINDING,name,original);
    raw->next=p->original_defs; p->original_defs=raw;
}
static void proof_equal(C *actual,C *expected) {
    if (same_term(actual,expected)) return;
    puts("Expected:");
    output(pretty(expected));
    puts("Found:");
    output(pretty(actual));
    die("incorrect inference conclusion");
}
/* Parse annotations using Wfflet's own application syntax for rule
 * arguments: critical(e(a,b), t), propositional(1,2), etc. Input labels
 * are opaque strings rather than formula syntax. */
static void proof_statement(proof *p,const wffproof_record *r) {
    steps=0;
    if (r->kind==WFFPROOF_LET) { proof_def(p,r); return; }
    size_t id=r->id;
    proof_step_id=id;
    if (proof_find(p,id)) die("duplicate proof step number");
    N *original=proof_parse(r->formula,0);
    if (original->kind==WFF_SEQUENT) die("the formula checker does not support sequent inferences");
    N *f=proof_norm(p,original);
    char *rule=proof_string(r->rule), *annotation=proof_string(r->annotation);
    int is_conjecture=!strcmp(rule,"conjecture");
    C *rule_args=NULL;
    if (is_conjecture || !strcmp(rule,"hypothesis") ||
        !strcmp(rule,"axiom") || !strcmp(rule,"negated_conjecture")) {
        if (!r->args.len) die("missing input formula label");
        ++p->ninputs;
    } else {
        C *a=proof_parse(r->args,1);
        rule_args=a;
        if (!strcmp(rule,"negate") || !strcmp(rule,"translation")) {
            if (!a || a->next) die("expected exactly one proof step reference");
            proof_entry *e=proof_ref(p,a);
            if (!strcmp(rule,"negate")) {
                if (!e->conjecture) die("negate may only reference a conjecture");
                proof_equal(f,node(WFF_NOT,e->formula,NULL));
            } else {
                if (e->conjecture) die("cannot use an unproved conjecture as a premise");
                proof_equal(f,beta(epsilon(e->formula,0,NULL)));
            }
        } else if (!strcmp(rule,"critical")) {
            if (!a || !a->next || a->next->next) die("expected critical(epsilon, witness)");
            N *e=proof_norm(p,a), *t=proof_norm(p,a->next);
            if (e->kind!=WFF_EPSILON) die("critical requires an epsilon term");
            proof_equal(f,beta(node(WFF_IMPL,open_body(e->left,0,t),
                                    open_body(e->left,0,e))));
        } else if (!strcmp(rule,"propositional")) {
            N *premises=NULL, **tail=&premises;
            for (;a;a=a->next) {
                proof_entry *e=proof_ref(p,a);
                if (e->conjecture) die("cannot use an unproved conjecture as a premise");
                *tail=copy(e->formula); tail=&(*tail)->next;
            }
            sat solver={0};
            encode(&solver,premises,f);
            if (satisfiable(&solver)) die("propositional conclusion does not follow");
        } else die("unsupported proof rule");
    }
    proof_entry *e=alloc(sizeof *e);
    *e=(proof_entry){.id=id,.formula=f,.original=original,
        .rule=rule,.annotation=annotation,.args=rule_args,
        .conjecture=is_conjecture,.next=p->entries};
    p->entries=e; ++p->nsteps;
}

typedef enum { PROOF_CHECK, PROOF_LATEX, PROOF_TYPST, PROOF_BUSS, PROOF_DOT } proof_format;

/* Lists are stored in reverse declaration order. Render in input order. */
static proof_entry **proof_order(proof *p) {
    proof_entry **v=alloc(p->nsteps*sizeof *v);
    size_t i=p->nsteps;
    for (proof_entry *e=p->entries;e;e=e->next) v[--i]=e;
    return v;
}
static C **definitions_order(proof *p) {
    C **v=alloc(p->ndefs*sizeof *v);
    size_t i=p->ndefs;
    for (C *d=p->original_defs;d;d=d->next) v[--i]=d;
    return v;
}
static C *proof_dependencies(proof_entry *e) {
    return (!strcmp(e->rule,"translation") || !strcmp(e->rule,"negate") ||
            !strcmp(e->rule,"propositional")) ? e->args : NULL;
}
static void definition_math(FILE *out,C *d,wff_math_style style) {
    math_expr(out,d->left,0,style);
    fputs(style==WFF_MATH_LATEX ? " \\mathrel{:=} " : " := ",out);
    math_expr(out,d->right,0,style);
}
static void latex_definitions(proof *p) {
    C **v=definitions_order(p);
    if (!p->ndefs) return;
    puts("\\begin{tabular}{@{}l@{}}");
    for (size_t i=0;i<p->ndefs;i++) {
        fputc('$',stdout); definition_math(stdout,v[i],WFF_MATH_LATEX);
        puts("$ \\\\");
    }
    puts("\\end{tabular}\\par\\medskip");
}
static void latex_rule(proof_entry *e) {
    /* Keep term-valued rule arguments in math mode. Other labels are
     * escaped text, including opaque original problem labels. */
    if (!strcmp(e->rule,"critical")) {
        fputs("critical(",stdout);
        if (latex_wrap) fputs("\\allowbreak{}",stdout);
        for (C *a=e->args;a;a=a->next) {
            math_inline(stdout,a,WFF_MATH_LATEX);
            if (a->next) fputs(", ",stdout);
        }
        fputc(')',stdout);
    } else {
        for (const char *s=e->annotation;*s;s++) {
            wff_tex_escape(stdout,s,1);
            if (*s=='_' || *s=='(' || *s==',') fputs("\\allowbreak{}",stdout);
        }
    }
}
static void latex_table(proof *p) {
    proof_entry **v=proof_order(p);
    /* Paginate larger certificates rather than create an oversized box. */
    const char *env=p->nsteps>12 ? "longtable" : "tabular";
    if (p->nsteps>12) puts("% Requires \\usepackage{longtable}.");
    printf("\\begin{%s}{@{}r p{.58\\linewidth} p{.24\\linewidth}@{}}\n",env);
    puts("\\textbf{Step} & \\textbf{Formula} & \\textbf{Rule} \\\\ \\hline");
    if (p->nsteps>12) puts("\\endhead");
    latex_wrap=1;
    for (size_t i=0;i<p->nsteps;i++) {
        proof_entry *e=v[i];
        printf("%zu & ",e->id); math_inline(stdout,e->original,WFF_MATH_LATEX);
        fputs(" & ",stdout); latex_rule(e); puts(" \\\\");
    }
    latex_wrap=0;
    printf("\\end{%s}\n",env);
}
static void typst_proof(proof *p) {
    C **defs=definitions_order(p);
    proof_entry **v=proof_order(p);
    printf("// Verified derivation; %zu input statements not checked against source.\n",p->ninputs);
    if (p->ndefs) {
        puts("#table(columns: (1fr,), stroke: none,");
        for (size_t i=0;i<p->ndefs;i++) {
            fputs("  [$",stdout); definition_math(stdout,defs[i],WFF_MATH_TYPST); puts("$],");
        }
        puts(")");
    }
    puts("#table(\n  columns: (auto, 2fr, 1fr), align: (right, left, left),\n  stroke: none,\n  [*Step*], [*Formula*], [*Rule*],\n  table.hline(),");
    for (size_t i=0;i<p->nsteps;i++) {
        proof_entry *e=v[i];
        printf("  [%zu], [",e->id); math_inline(stdout,e->original,WFF_MATH_TYPST);
        fputs("], [#text(",stdout); wff_quoted(stdout,e->annotation,strlen(e->annotation));
        puts(")],");
    }
    puts(")");
}
static void dot_proof(proof *p) {
    C **defs=definitions_order(p);
    proof_entry **v=proof_order(p);
    printf("// Verified derivation; %zu input statements not checked against source.\n",p->ninputs);
    puts("digraph proof {\n  rankdir=TB;\n  node [shape=box];");
    if (p->ndefs) {
        puts("  subgraph cluster_definitions {\n    label=\"Definitions\";");
        for (size_t i=0;i<p->ndefs;i++) {
            printf("    d%zu [label=\"",i); wff_print(stdout,defs[i]->left);
            fputs(" := ",stdout); wff_print(stdout,defs[i]->right); puts("\"];");
        }
        puts("  }");
    }
    for (size_t i=0;i<p->nsteps;i++) {
        proof_entry *e=v[i];
        /* Formula printing uses only lexer identifiers and canonical
         * Unicode operators (no double quotes or backslashes). */
        printf("  s%zu [label=\"%zu: ",e->id,e->id);
        wff_print(stdout,e->original); fputs("\\n",stdout);
        for (const char *s=e->annotation;*s;s++) {
            if (*s=='"' || *s=='\\') fputc('\\',stdout);
            fputc(*s,stdout);
        }
        fputs("\"",stdout);
        if (e->conjecture) fputs(", style=dashed",stdout);
        if (e==p->entries) fputs(", peripheries=2",stdout);
        puts("];");
        for (C *a=proof_dependencies(e);a;a=a->next)
            printf("  s%zu -> s%zu%s;\n",idx(a),e->id,
                   !strcmp(e->rule,"negate") ? " [style=dashed]" : "");
    }
    puts("}");
}
/* A conjecture is a goal, not an available premise. Its negation is a
 * refutation assumption; show the source goal as a separate declaration.
 * Render ordinary DAG dependencies as a tree only when it stays small.
 * Bussproofs supports at most five premises; use explicit numbered
 * premises in a compact proof for wide/shared derivations. */
static C *tree_dependencies(proof_entry *e) {
    return !strcmp(e->rule,"negate") ? NULL : proof_dependencies(e);
}
static int tree_fits(proof *p,proof_entry *e,size_t *budget) {
    if (!*budget) return 0;
    --*budget;
    size_t n=0;
    for (C *a=tree_dependencies(e);a;a=a->next) {
        if (++n>5 || !tree_fits(p,proof_ref(p,a),budget)) return 0;
    }
    return 1;
}
static const char *const inf_command[]={
    "UnaryInfC","UnaryInfC","BinaryInfC","TrinaryInfC","QuaternaryInfC","QuinaryInfC"
};
static void buss_conclusion(proof_entry *e,const char *macro) {
    printf("\\%s{$",macro);
    math_expr(stdout,e->original,0,WFF_MATH_LATEX);
    printf("\\;{\\scriptstyle[%zu]}$}\n",e->id);
}
static void buss_label(proof_entry *e) {
    fputs("\\RightLabel{\\scriptsize ",stdout);
    if (!strcmp(e->rule,"negate")) {
        printf("negated conjecture %zu",idx(e->args));
    } else latex_rule(e);
    puts("}");
}
static void buss_tree(proof *p,proof_entry *e) {
    size_t n=0;
    for (C *a=tree_dependencies(e);a;a=a->next) {
        buss_tree(p,proof_ref(p,a)); ++n;
    }
    if (!n) puts("\\AxiomC{}");
    buss_label(e); buss_conclusion(e,inf_command[n]);
}
static void buss_compact(proof *p) {
    /* List every step so all references in the compact tree are explicit. */
    puts("% Large derivation: numbered premises refer to the table above.");
    latex_table(p);
    puts("\\par\\medskip");
    proof_entry *e=p->entries;
    puts("\\begin{prooftree}");
    C *a=tree_dependencies(e);
    if (!a) puts("\\AxiomC{}");
    else {
        fputs("\\AxiomC{\\shortstack{",stdout);
        size_t k=0;
        for (;a;a=a->next) {
            if (k) fputs(k%8==0 ? "\\\\ " : ", ",stdout);
            printf("[%zu]",idx(a)); ++k;
        }
        puts("}}");
    }
    if (tree_dependencies(e)) {
        fputs("\\RightLabel{\\scriptsize ",stdout);
        wff_tex_escape(stdout,e->rule,strlen(e->rule)); puts("}");
    } else buss_label(e);
    buss_conclusion(e,"UnaryInfC");
    puts("\\end{prooftree}");
}
static void render_proof(proof *p,proof_format fmt) {
    if (fmt==PROOF_CHECK) {
        printf("valid (%zu steps, %zu definitions; %zu input statements not checked against source)\n",
               p->nsteps,p->ndefs,p->ninputs); return;
    }
    if (fmt==PROOF_TYPST) { typst_proof(p); return; }
    if (fmt==PROOF_DOT) { dot_proof(p); return; }
    printf("%% Verified derivation; %zu input statements not checked against source.\n",p->ninputs);
    if (fmt==PROOF_BUSS) puts("% Requires \\usepackage{bussproofs}.");
    latex_definitions(p);
    if (fmt==PROOF_LATEX) { latex_table(p); return; }
    size_t budget=64;
    if (!tree_fits(p,p->entries,&budget)) { buss_compact(p); return; }
    proof_entry **v=proof_order(p);
    for (size_t i=0;i<p->nsteps;i++) {
        if (v[i]->conjecture) {
            printf("\\noindent\\textit{Conjecture [%zu]:} ",v[i]->id);
            math_inline(stdout,v[i]->original,WFF_MATH_LATEX);
            puts("\\par");
        }
    }
    puts("\\begin{prooftree}");
    buss_tree(p,p->entries);
    puts("\\end{prooftree}");
}

/* Document commands read through EOF; ordinary formula commands still
 * stream one formula per line. Retain the source for borrowed AST slices. */
static char *read_document(FILE *in,size_t *len) {
    size_t cap=4096; *len=0;
    char *s=alloc(cap);
    int ch;
    while ((ch=fgetc(in))!=EOF) {
        if (!ch) die("unexpected NUL byte");
        if (*len+1==cap) {
            if (cap>=16u*1024u*1024u) die("input document too large");
            char *b=alloc(cap*=2); memcpy(b,s,*len); s=b;
        }
        s[(*len)++]=(char)ch;
    }
    if (ferror(in)) die("read error");
    s[*len]=0; return s;
}
static size_t line_at(const char *a,const char *b,size_t line) {
    for (;a<b;++a) if (*a=='\n') ++line;
    return line;
}
static int proof_stream(FILE *in,proof_format fmt) {
    if (setjmp(error_jump)) { reset(); fflush(stdout); return 1; }
    proof p={0};
    size_t len,line=1;
    char *s=read_document(in,&len);
    wffproof_strip_comments(s,len);
    const char *cur=s,*end=s+len,*next;
    while (cur<end) {
        wffproof_record r; wffproof_error e;
        int status=wffproof_read(cur,(size_t)(end-cur),&r,&next,&e);
        proof_step_id=0;
        if (status<0) {
            proof_lineno=line_at(cur,cur+e.offset,line);
            die(e.message);
        }
        if (!status) break;
        proof_lineno=line_at(cur,cur+r.start,line);
        proof_statement(&p,&r);
        line=line_at(cur,next,line); cur=next;
    }
    if (!p.entries || p.entries->conjecture || wff_cnf_constant(p.entries->formula)!=0)
        die("proof must end with a verified contradiction (⊥ or bot)");
    render_proof(&p,fmt);
    reset();
    return fflush(stdout)==EOF;
}

/* Translate the representable subset of the TPTP AST to Wfflet. Keep
 * the parser itself independent: TPTP types, wff_quoted atoms, distinct
 * objects and TSTP annotations have no exact general Wfflet counterpart. */
static N *tptp_name_node(const tptp_node *n) {
    tptp_slice s=n->lexeme;
    char category=n->kind==TPTP_VARIABLE ? 'v' : n->kind==TPTP_DISTINCT ? 'd' : 'a';
    if (n->kind==TPTP_NAME && tptp_is(s,"$true")) return leaf(WFF_NAME,"top",3);
    if (n->kind==TPTP_NAME && tptp_is(s,"$false")) return leaf(WFF_NAME,"bot",3);
    if (n->kind==TPTP_QUOTED || n->kind==TPTP_DISTINCT) {
        char *decoded=alloc(s.len+1); size_t j=0;
        for (size_t i=1;i+1<s.len;++i) {
            if (s.text[i]=='\\' && i+2<s.len) ++i;
            decoded[j++]=s.text[i];
        }
        s=(tptp_slice){decoded,j};
    } else if (n->kind==TPTP_NAME && s.len && s.text[0]=='$') category='s';
    N tmp[1];
    if ((category=='v' || (category=='a' && s.len && s.text[0]>='a'&&s.text[0]<='z')) &&
        !(s.len>=6 && !memcmp(s.text,"_tptp_",6)) &&
        !tptp_is(s,"top") && !tptp_is(s,"bot") && !tptp_is(s,"true") && !tptp_is(s,"false")) {
        int simple=1;
        for (size_t i=0;i<s.len;++i) if (!tptp_wordchar(s.text[i])) simple=0;
        N *a=simple ? wff_parse(s.text,s.len,tmp,1,NULL,NULL) : NULL;
        if (a && a->kind==WFF_NAME) return leaf(WFF_NAME,s.text,s.len);
    }
    /* Injective escape for names not representable in Wfflet. Quoted
       ordinary lower-case names and unquoted names share a category. */
    if (s.len>(SIZE_MAX-9)/2) die("TPTP name too long");
    char *r=alloc(9+2*s.len);
    static const char hex[]="0123456789abcdef";
    memcpy(r,"_tptp_",6); r[6]=category; r[7]='_';
    for (size_t i=0;i<s.len;++i) {
        unsigned char c=(unsigned char)s.text[i];
        r[8+2*i]=hex[c>>4]; r[9+2*i]=hex[c&15];
    }
    r[8+2*s.len]=0;
    return leaf(WFF_NAME,r,8+2*s.len);
}
static N *tptp_type_node(const tptp_node *n) {
    if (n->kind==TPTP_ARROW) return node(WFF_IMPL,tptp_type_node(n->left),tptp_type_node(n->right));
    if (n->kind==TPTP_NAME||n->kind==TPTP_VARIABLE||n->kind==TPTP_QUOTED)
        return tptp_name_node(n);
    die("TPTP type cannot be represented by Wfflet's name/arrow types");
    return NULL;
}
static N *tptp_convert(const tptp_node *n);
static N *tptp_convert_list(const tptp_node *a) {
    N *l=NULL,**tail=&l;
    for (;a;a=a->next) { *tail=tptp_convert(a); tail=&(*tail)->next; }
    return l;
}
/* Turn a TPTP formula list into an ordinary left-associated comma tree. */
static N *context_tree(C *list) {
    N *r;
    if (!list) return node(WFF_EMPTY,NULL,NULL);
    r=copy(list);
    for (list=list->next;list;list=list->next) r=node(WFF_COMMA,r,copy(list));
    return r;
}
static N *tptp_convert(const tptp_node *n) {
    N *r,*l,*b;
    wff_kind k;
    switch (n->kind) {
    case TPTP_NAME: case TPTP_QUOTED: case TPTP_VARIABLE: case TPTP_DISTINCT:
        return tptp_name_node(n);
    case TPTP_NUMBER: {
        tptp_slice s=n->lexeme; int neg=s.len&&s.text[0]=='-';
        if (s.len&&(s.text[0]=='-'||s.text[0]=='+')) { ++s.text; --s.len; }
        for (size_t i=0;i<s.len;++i)
            if (!tptp_digit(s.text[i])) die("non-integer TPTP literal is not representable in Wfflet");
        while (s.len>1&&s.text[0]=='0') { ++s.text; --s.len; }
        r=leaf(WFF_NUMBER,s.text,s.len);
        return neg?node(WFF_NEG,r,NULL):r;
    }
    case TPTP_CALL:
        if (n->left->kind==TPTP_NAME && n->left->lexeme.len>=4 &&
            (!memcmp(n->left->lexeme.text,"$let",4)||!memcmp(n->left->lexeme.text,"$ite",4)))
            die("TPTP let/if expressions are not representable in Wfflet");
        return apply(tptp_convert(n->left),tptp_convert_list(n->right));
    case TPTP_APPLY: return apply(tptp_convert(n->left),tptp_convert(n->right));
    case TPTP_FORALL: case TPTP_EXISTS: case TPTP_LAMBDA: case TPTP_CHOICE: {
        N *head=NULL,**tail=&head;
        k=n->kind==TPTP_FORALL?WFF_FORALL:n->kind==TPTP_EXISTS?WFF_EXISTS:
          n->kind==TPTP_LAMBDA?WFF_LAMBDA:WFF_EPSILON;
        if (k==WFF_EPSILON && n->left->next) die("multiple-variable TPTP choice not representable");
        for (const tptp_node *v=n->left;v;v=v->next) {
            const tptp_node *name=v->kind==TPTP_COLON?v->left:v;
            b=tptp_name_node(name); b->kind=k;
            if (v->kind==TPTP_COLON) b->type_node=tptp_type_node(v->right);
            *tail=b; tail=&b->left;
        }
        *tail=tptp_convert(n->right); return head;
    }
    case TPTP_NOT: return node(WFF_NOT,tptp_convert(n->left),NULL);
    case TPTP_REV_IMPL: return node(WFF_IMPL,tptp_convert(n->right),tptp_convert(n->left));
    case TPTP_NAND: case TPTP_NOR:
        k=n->kind==TPTP_NAND?WFF_AND:WFF_OR;
        return node(WFF_NOT,node(k,tptp_convert(n->left),tptp_convert(n->right)),NULL);
    case TPTP_SEQUENT:
        if (n->left->kind!=TPTP_LIST || n->right->kind!=TPTP_LIST) die("expected TPTP sequent lists");
        return node(WFF_SEQUENT,context_tree(tptp_convert_list(n->left->left)),
                               context_tree(tptp_convert_list(n->right->left)));
    case TPTP_IFF: k=WFF_IFF; break;
    case TPTP_XOR: k=WFF_XOR; break;
    case TPTP_IMPL: k=WFF_IMPL; break;
    case TPTP_OR: k=WFF_OR; break;
    case TPTP_AND: k=WFF_AND; break;
    case TPTP_EQ: k=WFF_EQ; break;
    case TPTP_NE: k=WFF_NE; break;
    default: die("TPTP construct not representable in Wfflet"); return NULL;
    }
    l=tptp_convert(n->left); r=tptp_convert(n->right); return node(k,l,r);
}
/* CNF variables are implicitly universally quantified in TPTP. */
static void tptp_cnf_variables(const tptp_node *n,N **vars) {
    for (;n;n=n->next) {
        if (n->kind==TPTP_VARIABLE) {
            N *v=tptp_name_node(n); N **tail=vars;
            while (*tail && !same_text(*tail,v)) tail=&(*tail)->next;
            if (!*tail) *tail=v;
        }
        tptp_cnf_variables(n->left,vars);
        tptp_cnf_variables(n->right,vars);
    }
}
static N *tptp_formula(const tptp_record *r) {
    if (r->language==TPTP_INCLUDE) die("include directive: resolve includes before conversion");
    if (tptp_is(r->role,"type")||tptp_is(r->role,"logic"))
        die("standalone TPTP type/logic declarations cannot be represented in Wfflet");
    N *f=tptp_convert(r->formula);
    if (r->language==TPTP_CNF) {
        N *vars=NULL,*head=NULL,**tail=&head;
        tptp_cnf_variables(r->formula,&vars);
        for (N *v=vars;v;) {
            N *next=v->next; v->next=NULL; v->kind=WFF_FORALL;
            *tail=v; tail=&v->left; v=next;
        }
        *tail=f; if (head) f=head;
    }
    return f;
}
static int tptp_stream(FILE *in,int convert) {
    if (setjmp(error_jump)) { reset(); fflush(stdout); return 1; }
    size_t len,cap=256;
    char *s=read_document(in,&len);
    const char *cur=s,*end=s+len,*next;
    tptp_node *arena=alloc(cap*sizeof *arena);
    for (;;) {
        tptp_record r; tptp_error e;
        int status=tptp_read(cur,(size_t)(end-cur),arena,cap,&r,&next,&e);
        if (status<0 && e.kind==TPTP_ERR_ARENA) {
            if (cap>SIZE_MAX/2/sizeof *arena) die("TPTP arena too large");
            cap*=2; arena=alloc(cap*sizeof *arena); continue;
        }
        if (status<0) {
            printf("TPTP parse error at byte %zu: %s\n",(size_t)(cur-s)+e.offset,
                   tptp_error_message(e.kind));
            reset(); return 1;
        }
        if (!status) break;
        if (convert) output(tptp_formula(&r));
        else { fwrite(cur+r.start,1,r.end-r.start,stdout); putchar('\n'); }
        cur=next;
    }
    reset(); return fflush(stdout)==EOF;
}
/* Syntax-only view of the proof format, including unknown rule names.
 * Unlike 'check', this neither trusts nor verifies inferences. */
static int proof_print_stream(FILE *in) {
    if (setjmp(error_jump)) { reset(); fflush(stdout); return 1; }
    size_t len,line=1;
    char *s=read_document(in,&len);
    wffproof_strip_comments(s,len);
    const char *cur=s,*end=s+len,*next;
    while (cur<end) {
        wffproof_record r; wffproof_error e;
        int status=wffproof_read(cur,(size_t)(end-cur),&r,&next,&e);
        proof_step_id=0;
        if (status<0) { proof_lineno=line_at(cur,cur+e.offset,line); die(e.message); }
        if (!status) break;
        proof_lineno=line_at(cur,cur+r.start,line);
        N *f=proof_parse(r.formula,0);
        if (r.kind==WFFPROOF_LET) {
            N *name=proof_parse(r.name,0);
            if (name->kind!=WFF_NAME) die("expected definition name");
            fputs("let ",stdout); wff_print(stdout,name); fputs(" = ",stdout);
            wff_print(stdout,f); puts(";");
        } else {
            if (wffproof_is(r.rule,"hypothesis") || wffproof_is(r.rule,"axiom") ||
                wffproof_is(r.rule,"conjecture") || wffproof_is(r.rule,"negated_conjecture")) {
                if (!r.args.len) die("missing input formula label");
            } else (void)proof_parse(r.args,1);
            printf("%zu: ",r.id); wff_print(stdout,f); fputs(" @ ",stdout);
            fwrite(r.annotation.text,1,r.annotation.len,stdout); puts(";");
        }
        line=line_at(cur,next,line); cur=next;
    }
    reset(); return fflush(stdout)==EOF;
}

typedef enum {
    PRINT, DB, NAMED, SUBST, BETA, NORM, EPS, ALPHA, EQUAL, UNIFY, INST, CRITICAL, PROP, UNSAT, DIMACS, TYPE, CHECK, LATEX, TYPST, BUSS, PRINT_PROOF_LATEX, PRINT_PROOF_TYPST, PRINT_PROOF_DOT, TPTP_PRINT, FROM_TPTP, PROOF_PRINT
} command;
static const struct { const char *name,*description; command cmd; } commands[] = {
    {"print", "canonical Unicode printing (default)", PRINT},
    {"db", "convert named binders to De Bruijn indices", DB},
    {"named", "give De Bruijn binders fresh names", NAMED},
    {"subst", "evaluate explicit substitutions", SUBST},
    {"beta", "beta-normalize (no explicit substitutions)", BETA},
    {"norm", "evaluate substitutions, then beta-normalize", NORM},
    {"eps", "translate quantifiers into epsilon terms", EPS},
    {"alpha", "A |- B: test alpha-equivalence", ALPHA},
    {"equal", "A |- B: compare normalized forms", EQUAL},
    {"unify", "A |- B: syntactic MGU (free names are variables)", UNIFY},
    {"inst", "binder |- term: instantiate the binder body", INST},
    {"critical", "epsilon-term |- witness: generate critical formula", CRITICAL},
    {"prop", "propositional tautology or sequent validity", PROP},
    {"unsat", "F: propositional unsatisfiability", UNSAT},
    {"dimacs", "export formula or sequent counterexample as DIMACS CNF", DIMACS},
    {"type", "simply typed inference and signatures", TYPE},
    {"check", "verify an Wfflet refutation (one per file)", CHECK},
    {"proof", "parse and print Wffproof syntax", PROOF_PRINT},
    {"tptp", "parse and print TPTP/TSTP records (CNF/FOF/TFF/THF)", TPTP_PRINT},
    {"from-tptp", "convert representable TPTP formulas to Wfflet", FROM_TPTP},
    {"latex", "render formula as LaTeX math source", LATEX},
    {"typst", "render formula as Typst math source", TYPST},
    {"bussproofs", "render verified a proof as a LaTeX proof tree", BUSS},
    {"proof-latex", "render verified a proof as a LaTeX table", PRINT_PROOF_LATEX},
    {"proof-typst", "render verified a proof as a Typst table", PRINT_PROOF_TYPST},
    {"proof-dot", "render verified a proof as a Graphviz DAG", PRINT_PROOF_DOT},
};
static void help(void) {
    puts("Usage: wff [command] [file ...]\n"
         "Input: one expression/sequent per line; - or no files means stdin.\n"
         "Proof commands: semicolon-terminated statements; % comments ignored.\n"
         "Dimacs: one formula or sequent through EOF (newlines allowed).\n"
         "TPTP commands: complete annotated documents, including TSTP annotations.\n"
         "Commands:");
    for (size_t i=0;i<sizeof commands/sizeof *commands;i++)
        printf("  %-9s %s\n",commands[i].name,commands[i].description);
    puts("\nTransforms print alpha-equivalent named terms unless db is used.\n"
         "Unify normalizes substitutions and beta-redexes, but is syntactic,\n"
         "not higher-order unification modulo beta/eta.\n"
         "Prop/unsat/dimacs recognize top/true/⊤ and bot/false/⊥ as truth constants;\n"
         "comparisons, arithmetic, quantifiers and predicates are otherwise opaque atoms.\n"
         "Proof checking trusts input labels/formulas; 'proof' only parses syntax.\n"
         "From-tptp closes CNF variables; names/types not representable in Wfflet\n"
         "are escaped or rejected. Include directives are not expanded.\n"
         "Formula renderers output math source; proof renderers output document snippets.\n"
         "Answers and diagnostics go to stdout; a negative answer or error\n"
         "makes the exit status nonzero. Limits: 10000 beta steps,\n"
         "2 million DPLL search nodes, 128 MiB scratch per request.");
}
static int execute(command cmd,N *root,N *arena,const char *input,size_t len) {
    C *a,*b;
    N *r;
    switch (cmd) {
    case PRINT: output(root); break;
    case DB: output(db(root,0,NULL)); break;
    case NAMED: output(pretty(db(root,0,NULL))); break;
    case SUBST: output(pretty(subst(db(root,0,NULL),0,NULL))); break;
    case BETA: output(pretty(beta(db(root,0,NULL)))); break;
    case NORM: output(pretty(norm(root))); break;
    case EPS: output(pretty(epsilon(norm(root),0,NULL))); break;
    case ALPHA:
        pair(root,&a,&b);
        if (!same(db(a,0,NULL),db(b,0,NULL))) { puts("no"); return 1; }
        puts("yes"); break;
    case EQUAL:
        pair(root,&a,&b);
        if (!same(norm(a),norm(b))) { puts("no"); return 1; }
        puts("yes"); break;
    case UNIFY: {
        rule *s=NULL;
        pair(root,&a,&b);
        if (!unify_terms(norm(a),norm(b),&s)) { puts("Unification failed"); return 1; }
        putchar('[');
        for (rule *v=s;v;v=v->next) {
            wff_print(stdout,v->var); fputs(" := ",stdout);
            wff_print_expr(stdout,pretty(resolve(v->value,0,s)),WFF_PREC_COMMA + 1);
            if (v->next) fputs(", ",stdout);
        }
        puts("]"); break;
    }
    case INST:
        pair(root,&a,&b);
        a=norm(a); b=norm(b);
        if (!wff_is_binder(a->kind)) die("left side must be a binder");
        output(pretty(beta(open_body(a->left,0,b)))); break;
    case CRITICAL:
        pair(root,&a,&b);
        a=norm(a); b=norm(b);
        if (a->kind!=WFF_EPSILON) die("left side must be an epsilon term");
        r=node(WFF_IMPL,open_body(a->left,0,b),open_body(a->left,0,a));
        output(pretty(beta(r))); break;
    case DIMACS: {
        sat s={0};
        r=norm(root);
        int seq=r->kind==WFF_SEQUENT;
        encode(&s,seq ? r->left : r,seq ? r->right : NULL);
        print_dimacs(&s,seq);
        break;
    }
    case PROP: case UNSAT: {
        sat s={0};
        r=norm(root);
        if (cmd==UNSAT) {
            if (r->kind==WFF_SEQUENT) die("unsat expects a formula");
            a=r; b=NULL;
        } else if (r->kind==WFF_SEQUENT) { a=r->left; b=r->right; }
        else { a=NULL; b=r; }
        encode(&s,a,b);
        if (!satisfiable(&s)) {
            puts(cmd==UNSAT ? "unsat" : "valid"); break;
        }
        puts(cmd==UNSAT ? "sat" : "invalid");
        for (size_t i=0;i<s.cnf.count;i++) {
            wff_print(stdout,pretty(s.cnf.atoms[i].term));
            printf(" = %s\n",s.value[s.cnf.atoms[i].var]>0 ? "true" : "false");
        }
        return 1;
    }
    case TYPE: return check(input,len,arena,root);
    case LATEX: case TYPST:
        math_expr(stdout,root,0,cmd==LATEX ? WFF_MATH_LATEX : WFF_MATH_TYPST);
        putchar('\n'); break;
    case CHECK: case BUSS: case PRINT_PROOF_LATEX: case PRINT_PROOF_TYPST:
    case PRINT_PROOF_DOT: case TPTP_PRINT: case FROM_TPTP: case PROOF_PRINT:
        die("internal error: expected a document stream"); break;
    }
    return 0;
}
static int submit(command cmd,char *s,size_t len) {
    if (setjmp(error_jump)) { reset(); fflush(stdout); return 1; }
    s[len]=0;
    if (memchr(s,0,len)) die("unexpected NUL byte");
    if (strspn(s," \t\r\n\v\f")==len) {
        if (cmd==DIMACS) die("expected a formula or sequent");
        return 0;
    }
    if (len>=SIZE_MAX/sizeof(N)) die("input too large");
    N *arena=alloc((len+1)*sizeof *arena);
    wff_error error;
    N *root=wff_parse(s,len,arena,len+1,NULL,&error);
    if (!root) {
        printf("Parse error at byte %zu",error.offset);
        const char *expected=wff_spelling(error.expected);
        if (expected) printf(" (expected %s)",expected);
        putchar('\n'); reset(); fflush(stdout); return 1;
    }
    int status=execute(cmd,root,arena,s,len);
    reset();
    return fflush(stdout)==EOF || status;
}
static int stream(command cmd,FILE *in,const char *name) {
    switch (cmd) {
    case TPTP_PRINT: return tptp_stream(in,0);
    case FROM_TPTP: return tptp_stream(in,1);
    case PROOF_PRINT: return proof_print_stream(in);
    case CHECK: return proof_stream(in,PROOF_CHECK);
    case BUSS: return proof_stream(in,PROOF_BUSS);
    case PRINT_PROOF_LATEX: return proof_stream(in,PROOF_LATEX);
    case PRINT_PROOF_TYPST: return proof_stream(in,PROOF_TYPST);
    case PRINT_PROOF_DOT: return proof_stream(in,PROOF_DOT);
    default: break;
    }
    size_t cap=256,len=0;
    char *s=malloc(cap);
    int ch,status=0;
    if (!s) { puts("Error: out of memory"); return 1; }
    while ((ch=fgetc(in))!=EOF) {
        if (ch=='\n' && cmd!=DIMACS) { status|=submit(cmd,s,len); len=0; continue; }
        if (len+1==cap) {
            if (cap>=16u*1024u*1024u) {
                puts("Error: input too large"); status=1; goto done;
            }
            char *p=realloc(s,cap*=2);
            if (!p) { puts("Error: out of memory"); status=1; goto done; }
            s=p;
        }
        s[len++]=(char)ch;
    }
    if (ferror(in)) { printf("%s: read error\n",name); status=1; }
    else if (len || cmd==DIMACS) status|=submit(cmd,s,len);
done:
    free(s); fflush(stdout); return status;
}
int main(int argc,char **argv) {
    command cmd=PRINT;
    int i=1,status=0;
    if (argc>1 && (!strcmp(argv[1],"--help") || !strcmp(argv[1],"-h"))) {
        help(); return 0;
    }
    if (argc>1) {
        size_t k;
        for (k=0;k<sizeof commands/sizeof *commands;k++)
            if (!strcmp(argv[1],commands[k].name)) {
                cmd=commands[k].cmd; ++i; break;
            }
    }
    if (cmd==DIMACS && argc-i>1) {
        puts("Error: dimacs expects one input file or stdin"); return 1;
    }
    if (i==argc) return stream(cmd,stdin,"-");
    for (;i<argc;i++) {
        if (!strcmp(argv[i],"-")) status|=stream(cmd,stdin,"-");
        else {
            FILE *f=fopen(argv[i],"r");
            if (!f) { printf("%s: %s\n",argv[i],strerror(errno)); status=1; }
            else { status|=stream(cmd,f,argv[i]); if (fclose(f)==EOF) status=1; }
        }
    }
    return status;
}
