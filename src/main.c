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
#include "typecheck.h"
#include "wffdimacs.h"
#include "wfflet.h"
#include "wffprint.h"
#include "wfftptp.h"
#include <errno.h>
#include <limits.h>
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef wff_node N;
typedef const N C;
typedef union mem mem;
union mem {
    struct {
        mem *next;
    } h;
    long double align;
    void *ptr;
};
static mem *memory;
static size_t used, steps, serial;
static jmp_buf error_jump;

static void die(const char *msg) {
    printf("Error: %s\n", msg);
    longjmp(error_jump, 1);
}
static void *alloc(size_t n) {
    mem *p;
    const size_t limit = 128u * 1024u * 1024u;
    if (n > limit - used || sizeof *p > limit - used - n) die("memory limit");
    p = malloc(sizeof *p + n);
    if (!p) die("out of memory");
    p->h.next = memory;
    memory = p;
    used += sizeof *p + n;
    return p + 1;
}
static void reset(void) {
    while (memory) {
        mem *p = memory;
        memory = p->h.next;
        free(p);
    }
    used = steps = serial = 0;
}
static N *copy(C *a) {
    N *n = alloc(sizeof *n);
    *n = *a;
    n->next = NULL;
    return n;
}
static N *node(wff_kind k, N *l, N *r) {
    N n = {.kind = k, .left = l, .right = r};
    return copy(&n);
}
static N *leaf(wff_kind k, const char *s, size_t len) {
    char *t = alloc(len + 1);
    N n = {.kind = k, .text = t, .len = len};
    memcpy(t, s, len);
    t[len] = 0;
    return copy(&n);
}
static size_t idx(C *n) {
    size_t i;
    if (!wff_decimal(n, &i)) die("index too large");
    return i;
}
static N *index_node(size_t i) {
    char b[3 * sizeof(size_t) + 1];
    size_t len = (size_t)snprintf(b, sizeof b, "%zu", i);
    return leaf(WFF_INDEX, b, len);
}
static N *copy_list(C *a) {
    N *l = NULL, **p = &l;
    for (; a; a = a->next) {
        *p = copy(a);
        p = &(*p)->next;
    }
    return l;
}
/* Canonical flattened applications, including after substitution. */
static N *apply(N *head, N *args) {
    if (!args) return copy(head);
    if (head->kind == WFF_CALL) {
        N *r = copy(head), **p = &r->right;
        r->right = copy_list(head->right);
        while (*p)
            p = &(*p)->next;
        *p = args;
        return r;
    }
    return node(WFF_CALL, head, args);
}

/* Generic tree walk. next is a list link, not a child of a term.
 * Type annotations are rigid, and are not traversed as term variables. */
typedef N *(*rewrite)(C *, size_t, const void *);
static N *map_list(C *n, size_t d, const void *ctx, rewrite f) {
    N *l = NULL, **p = &l;
    for (; n; n = n->next) {
        *p = copy(f(n, d, ctx));
        p = &(*p)->next;
    }
    return l;
}
static N *children(C *n, size_t d, const void *ctx, rewrite f) {
    N *r = copy(n);
    if (n->kind == WFF_CONTEXT)
        r->left = map_list(n->left, d, ctx, f);
    else if (n->left)
        r->left = f(n->left, d + wff_is_binder(n->kind), ctx);
    if (n->right) {
        if (n->kind == WFF_CALL || n->kind == WFF_SUBST)
            r->right = map_list(n->right, d, ctx, f);
        else
            r->right = f(n->right, d, ctx);
    }
    if (r->kind == WFF_CALL) return apply(r->left, r->right);
    return r;
}

typedef struct env {
    C *name;
    const struct env *up;
} env;

/* Named or mixed syntax -> locally nameless. */
typedef struct {
    const env *scope;
    int keep_names;
} db_context;

static N *to_debruijn(C *n, size_t depth, const void *ctx) {
    const db_context *options = ctx;
    const env *e = options->scope;
    if (n->kind == WFF_NAME) {
        size_t i = 0;
        for (; e; e = e->up, i++)
            if (e->name->text && wff_same_text(n, e->name)) return index_node(i);
    }
    if (wff_is_binder(n->kind)) {
        env scope = {n, e};
        db_context child = {&scope, options->keep_names};
        N *r = copy(n);
        if (!options->keep_names) {
            r->text = NULL;
            r->len = 0;
        }
        r->left = to_debruijn(n->left, depth + 1, &child);
        return r;
    }
    return children(n, depth, ctx, to_debruijn);
}
static N *db(C *n, int keep_names) {
    db_context options = {NULL, keep_names};
    return to_debruijn(n, 0, &options);
}
static int has_name(C *n, C *name) {
    for (; n; n = n->next)
        if ((n->kind == WFF_NAME && wff_same_text(n, name)) || has_name(n->left, name) ||
            has_name(n->right, name))
            return 1;
    return 0;
}
typedef struct {
    C *root;
    const env *e;
} naming;
static int name_taken(const naming *c, C *name) {
    for (const env *e = c->e; e; e = e->up)
        if (wff_same_text(e->name, name)) return 1;
    return has_name(c->root, name);
}
static N *named(C *n, size_t depth, const void *ctx) {
    const naming *c = ctx;
    if (n->kind == WFF_INDEX) {
        const env *e = c->e;
        size_t i = idx(n);
        while (e && i) {
            e = e->up;
            --i;
        }
        if (e) return copy(e->name);
    }
    if (wff_is_binder(n->kind)) {
        N *r = copy(n);
        N *name;
        if (n->text && !name_taken(c, n)) {
            name = leaf(WFF_NAME, n->text, n->len);
        } else {
            const char letters[] = "xyz";
            char b[64];
            do {
                size_t i = serial++, len = 1;
                b[0] = letters[i % 3];
                if (i >= 3) len += (size_t)snprintf(b + 1, sizeof b - 1, "%zu", i / 3);
                name = leaf(WFF_NAME, b, len);
            } while (name_taken(c, name));
        }
        env s = {name, c->e};
        naming child = {c->root, &s};
        r->text = name->text;
        r->len = name->len;
        r->left = named(n->left, depth + 1, &child);
        return r;
    }
    return children(n, depth, ctx, named);
}
static N *pretty(C *n) {
    naming c = {n, NULL};
    serial = 0;
    return named(n, 0, &c);
}

/* Lift free indices by the number of enclosing binders. */
static N *shift(C *n, size_t d, const void *ctx) {
    size_t k = *(const size_t *)ctx;
    if (n->kind == WFF_INDEX && k) {
        size_t i = idx(n);
        if (i >= d) {
            if (i > SIZE_MAX - k) die("index overflow");
            return index_node(i + k);
        }
    }
    return children(n, d, ctx, shift);
}

/* Open one binder: [0 := arg], decrement more distant indices. */
static N *open_body(C *n, size_t d, const void *ctx) {
    if (n->kind == WFF_INDEX) {
        size_t i = idx(n);
        if (i == d) return shift(ctx, 0, &d);
        if (i > d) return index_node(i - 1);
    }
    return children(n, d, ctx, open_body);
}
static int target(C *a, C *b, size_t depth) {
    if (a->kind != b->kind) return 0;
    if (a->kind == WFF_NAME) return wff_same_text(a, b);
    if (a->kind == WFF_INDEX) {
        size_t i = idx(a);
        return i >= depth && i - depth == idx(b);
    }
    return 0;
}
/* Parallel, capture-avoiding substitution (not recursive on replacements). */
static N *replace(C *n, size_t d, const void *ctx) {
    for (C *b = ctx; b; b = b->next)
        if (target(n, b->left, d)) return shift(b->right, 0, &d);
    return children(n, d, ctx, replace);
}
static N *subst(C *n, size_t d, const void *ctx) {
    (void)ctx;
    N *r = children(n, d, NULL, subst);
    if (r->kind != WFF_SUBST) return r;
    for (C *a = r->right; a; a = a->next)
        for (C *b = a->next; b; b = b->next)
            if (target(a->left, b->left, 0)) die("duplicate substitution target");
    return replace(r->left, 0, r->right);
}

/* Leftmost-outermost beta reduction, under every logical constructor.
 * Do not normalize the argument before contracting a redex. */
static N *beta_step(C *n, size_t d, const void *ctx) {
    int *changed = (int *)ctx;
    if (*changed) return copy(n);
    if (n->kind == WFF_CALL && n->left->kind == WFF_LAMBDA) {
        N *r = open_body(n->left->left, 0, n->right);
        *changed = 1;
        return apply(r, copy_list(n->right->next));
    }
    if (n->kind == WFF_SUBST || n->kind == WFF_BINDING)
        die("evaluate explicit substitutions first (use norm)");
    return children(n, d, ctx, beta_step);
}
static N *beta(C *n) {
    for (;;) {
        int changed = 0;
        N *r = beta_step(n, 0, &changed);
        if (!changed) return r;
        if (++steps > 10000) die("beta reduction limit (possibly divergent)");
        n = r;
    }
}
static N *norm(C *n) { return beta(subst(db(n, 0), 0, NULL)); }

/* Translate quantifiers into epsilon terms in the same representation. */
static N *epsilon(C *n, size_t d, const void *ctx) {
    N *r = children(n, d, ctx, epsilon);
    if (r->kind == WFF_FORALL || r->kind == WFF_EXISTS) {
        N *e = copy(r);
        e->kind = WFF_EPSILON;
        if (r->kind == WFF_FORALL) e->left = node(WFF_NOT, r->left, NULL);
        return open_body(r->left, 0, e);
    }
    return r;
}

/* First-order syntactic unification over the applicative term algebra.
 * All free names are variables; indices and constructors are rigid.
 * Worklists, not recursive unification calls. */
typedef struct rule {
    C *var, *value;
    struct rule *next;
} rule;
typedef struct job {
    C *a, *b;
    size_t depth;
    struct job *next;
} job;
static C *deref(C *n, const rule *s) {
    while (n && n->kind == WFF_NAME) {
        const rule *r = s;
        while (r && !wff_same_text(n, r->var))
            r = r->next;
        if (!r) break;
        n = r->value;
    }
    return n;
}
static void push(job **q, C *a, C *b, size_t d) {
    job *j = alloc(sizeof *j);
    *j = (job){a, b, d, *q};
    *q = j;
}
/* Occurs check and scope check. A free name's substitution must be closed
 * with respect to bound indices; internal binders are allowed. */
static int admissible(C *var, C *t, const rule *s) {
    job *q = NULL;
    push(&q, t, NULL, 0);
    while (q) {
        C *n = deref(q->a, s);
        size_t d = q->depth;
        q = q->next;
        if (n->kind == WFF_NAME && wff_same_text(n, var)) return 0;
        if (n->kind == WFF_INDEX && idx(n) >= d) return 0;
        if (n->kind == WFF_CONTEXT) {
            for (C *a = n->left; a; a = a->next)
                push(&q, a, NULL, d);
        } else if (n->left)
            push(&q, n->left, NULL, d + wff_is_binder(n->kind));
        if (n->kind == WFF_CALL || n->kind == WFF_SUBST) {
            for (C *a = n->right; a; a = a->next)
                push(&q, a, NULL, d);
        } else if (n->right)
            push(&q, n->right, NULL, d);
    }
    return 1;
}
/* Split a flattened call into its prefix and last argument. */
static N *prefix(C *n, C **last) {
    C *a = n->right;
    N *l = NULL, **p = &l;
    for (; a->next; a = a->next) {
        *p = copy(a);
        p = &(*p)->next;
    }
    *last = a;
    return apply(copy(n->left), l);
}
static int unify_terms(C *a, C *b, rule **s) {
    job *q = NULL;
    push(&q, a, b, 0);
    while (q) {
        a = deref(q->a, *s);
        b = deref(q->b, *s);
        q = q->next;
        if (!a || !b) {
            if (a != b) return 0;
            continue;
        }
        if (a == b || (a->kind == WFF_NAME && b->kind == WFF_NAME && wff_same_text(a, b))) continue;
        if (a->kind == WFF_NAME || b->kind == WFF_NAME) {
            if (a->kind != WFF_NAME) {
                C *t = a;
                a = b;
                b = t;
            }
            if (!admissible(a, b, *s)) return 0;
            rule *r = alloc(sizeof *r);
            *r = (rule){a, b, *s};
            *s = r;
            continue;
        }
        if (a->kind != b->kind || !wff_same_text(a, b) || !wff_same(a->type_node, b->type_node))
            return 0;
        if (a->kind == WFF_CALL) {
            C *x, *y;
            N *f = prefix(a, &x), *g = prefix(b, &y);
            push(&q, f, g, 0);
            push(&q, x, y, 0);
        } else if (a->kind == WFF_CONTEXT) {
            C *x = a->left, *y = b->left;
            for (; x && y; x = x->next, y = y->next)
                push(&q, x, y, 0);
            if (x || y) return 0;
        } else {
            push(&q, a->left, b->left, 0);
            push(&q, a->right, b->right, 0);
        }
    }
    return 1;
}
static N *resolve(C *n, size_t d, const void *ctx) {
    return children(deref(n, ctx), d, ctx, resolve);
}

/* Propositional checking. Other constructors (including equality,
 * quantifiers and predicates) are opaque, alpha-canonical atoms.
 * Encode the counterexample formula with Tseitin clauses, then use DPLL.
 * Signed literals are +/- variable IDs; 0 marks an unused clause slot. */
typedef struct {
    size_t mark;
    int other;
} decision;
typedef struct {
    wff_cnf cnf;
    signed char *value; /* -1 false, 0 unassigned, +1 true */
    int *trail;
    decision *decisions;
    size_t ntrail, visits;
} sat;

static void *sat_array(size_t n, size_t size) {
    if (n > SIZE_MAX / size) die("propositional encoding too large");
    return alloc(n * size);
}
static void encode(sat *s, C *l, C *r) {
    wff_cnf_sizes need;
    if (!wff_cnf_requirements(l, r, &need)) die("propositional encoding too large");
    s->cnf = (wff_cnf){.atoms = sat_array(need.atoms, sizeof(wff_cnf_atom)),
                       .gates = sat_array(need.gates, sizeof(wff_cnf_gate)),
                       .clauses = sat_array(need.clauses, sizeof(wff_cnf_clause)),
                       .atom_cap = need.atoms,
                       .gate_cap = need.gates,
                       .clause_cap = need.clauses};
    if (!wff_cnf_encode(l, r, &s->cnf)) die("propositional encoding failed");
    s->value = sat_array(need.variables + 1, sizeof *s->value);
    memset(s->value, 0, (need.variables + 1) * sizeof *s->value);
    s->trail = sat_array(need.variables, sizeof *s->trail);
    s->decisions = sat_array(need.variables, sizeof *s->decisions);
}
static void dimacs_atom(FILE *out, C *n, void *ctx) {
    (void)ctx;
    wff_print(out, pretty(n));
}
static void print_dimacs(const sat *s, int sequent) {
    puts(sequent ? "c sequent counterexample" : "c formula satisfiability");
    if (!wff_dimacs_write(stdout, &s->cnf, dimacs_atom, NULL)) die("DIMACS output failed");
}
static int lit_value(const sat *s, int lit) { return lit > 0 ? s->value[lit] : -s->value[-lit]; }
static void assign(sat *s, int lit) {
    int v = abs(lit);
    s->value[v] = lit > 0 ? 1 : -1;
    s->trail[s->ntrail++] = v;
}
static void undo(sat *s, size_t mark) {
    while (s->ntrail > mark)
        s->value[s->trail[--s->ntrail]] = 0;
}
/* Propagate unit clauses to a fixed point. Return INT_MIN for conflict,
 * 0 for a model, or a branching literal from a shortest open clause. */
static int propagate(sat *s) {
    for (;;) {
        size_t mark = s->ntrail;
        int branch = 0, best = 4;
        for (size_t i = 0; i < s->cnf.nclauses; i++) {
            const wff_cnf_clause *c = &s->cnf.clauses[i];
            int open = 0, last = 0, satisfied = 0;
            for (int j = 0; j < 3 && c->lit[j]; j++) {
                int lit = c->lit[j], v = lit_value(s, lit);
                if (v > 0) {
                    satisfied = 1;
                    break;
                }
                if (!v) {
                    ++open;
                    last = lit;
                }
            }
            if (satisfied) continue;
            if (!open) return INT_MIN;
            if (open == 1)
                assign(s, last);
            else if (open < best) {
                best = open;
                branch = last;
            }
        }
        if (s->ntrail == mark) return branch;
    }
}
/* Iterative DPLL: decision stack stores rollback points and alternatives.
 * Satisfiable leaves retain their model; UNSAT exhausts the search tree. */
static int satisfiable(sat *s) {
    size_t depth = 0;
    for (;;) {
        if (++s->visits > 2000000) die("propositional search limit");
        int lit = propagate(s);
        if (!lit) return 1;
        if (lit != INT_MIN) {
            s->decisions[depth++] = (decision){s->ntrail, -lit};
            assign(s, lit);
            continue;
        }
        while (depth) {
            decision *d = &s->decisions[depth - 1];
            undo(s, d->mark);
            if (d->other) {
                assign(s, d->other);
                d->other = 0;
                break;
            }
            --depth;
        }
        if (!depth) return 0;
    }
}
static void output(C *n) {
    wff_print(stdout, n);
    putchar('\n');
}
static void pair(C *n, C **a, C **b) {
    if (n->kind != WFF_SEQUENT || !n->left->left || !n->right->left || n->left->left->next ||
        n->right->left->next)
        die("expected exactly two expressions: A |- B");
    *a = n->left->left;
    *b = n->right->left;
}

static char *read_document(FILE *in, size_t *len) {
    size_t cap = 4096;
    *len = 0;
    char *s = alloc(cap);
    int ch;
    while ((ch = fgetc(in)) != EOF) {
        if (!ch) die("unexpected NUL byte");
        if (*len + 1 == cap) {
            if (cap >= 16u * 1024u * 1024u) die("input document too large");
            char *b = alloc(cap *= 2);
            memcpy(b, s, *len);
            s = b;
        }
        s[(*len)++] = (char)ch;
    }
    if (ferror(in)) die("read error");
    s[*len] = 0;
    return s;
}
/* Translate the representable subset of the TPTP AST to Wfflet. Keep
 * the parser itself independent: TPTP types, wff_quoted atoms, distinct
 * objects and TSTP annotations have no exact general Wfflet counterpart. */
static N *tptp_name_node(const wff_tptp_node *n) {
    wff_tptp_slice s = n->lexeme;
    char category = n->kind == WFF_TPTP_VARIABLE ? 'v' : n->kind == WFF_TPTP_DISTINCT ? 'd' : 'a';
    if (n->kind == WFF_TPTP_NAME && wff_tptp_is(s, "$true")) return leaf(WFF_NAME, "top", 3);
    if (n->kind == WFF_TPTP_NAME && wff_tptp_is(s, "$false")) return leaf(WFF_NAME, "bot", 3);
    if (n->kind == WFF_TPTP_QUOTED || n->kind == WFF_TPTP_DISTINCT) {
        char *decoded = alloc(s.len + 1);
        size_t j = 0;
        for (size_t i = 1; i + 1 < s.len; ++i) {
            if (s.text[i] == '\\' && i + 2 < s.len) ++i;
            decoded[j++] = s.text[i];
        }
        s = (wff_tptp_slice){decoded, j};
    } else if (n->kind == WFF_TPTP_NAME && s.len && s.text[0] == '$')
        category = 's';
    N tmp[1];
    if ((category == 'v' || (category == 'a' && s.len && s.text[0] >= 'a' && s.text[0] <= 'z')) &&
        !(s.len >= 6 && !memcmp(s.text, "_tptp_", 6)) && !wff_tptp_is(s, "top") &&
        !wff_tptp_is(s, "bot") && !wff_tptp_is(s, "true") && !wff_tptp_is(s, "false")) {
        int simple = 1;
        for (size_t i = 0; i < s.len; ++i)
            if (!wff_tptp_wordchar(s.text[i])) simple = 0;
        N *a;
        if (simple && wff_parse(s.text, s.len, tmp, 1, &a, NULL).kind == WFF_OK &&
            a->kind == WFF_NAME)
            return leaf(WFF_NAME, s.text, s.len);
    }
    /* Injective escape for names not representable in Wfflet. Quoted
       ordinary lower-case names and unquoted names share a category. */
    if (s.len > (SIZE_MAX - 9) / 2) die("TPTP name too long");
    char *r = alloc(9 + 2 * s.len);
    static const char hex[] = "0123456789abcdef";
    memcpy(r, "_tptp_", 6);
    r[6] = category;
    r[7] = '_';
    for (size_t i = 0; i < s.len; ++i) {
        unsigned char c = (unsigned char)s.text[i];
        r[8 + 2 * i] = hex[c >> 4];
        r[9 + 2 * i] = hex[c & 15];
    }
    r[8 + 2 * s.len] = 0;
    return leaf(WFF_NAME, r, 8 + 2 * s.len);
}
static N *tptp_type_node(const wff_tptp_node *n) {
    if (n->kind == WFF_TPTP_ARROW)
        return node(WFF_IMPL, tptp_type_node(n->left), tptp_type_node(n->right));
    if (n->kind == WFF_TPTP_NAME || n->kind == WFF_TPTP_VARIABLE || n->kind == WFF_TPTP_QUOTED)
        return tptp_name_node(n);
    die("TPTP type cannot be represented by Wfflet's name/arrow types");
    return NULL;
}
static N *tptp_convert(const wff_tptp_node *n);
static N *tptp_convert_list(const wff_tptp_node *a) {
    N *l = NULL, **tail = &l;
    for (; a; a = a->next) {
        *tail = tptp_convert(a);
        tail = &(*tail)->next;
    }
    return l;
}
static N *context_node(N *list) { return node(WFF_CONTEXT, list, NULL); }
static N *tptp_convert(const wff_tptp_node *n) {
    N *r, *l, *b;
    wff_kind k;
    switch (n->kind) {
    case WFF_TPTP_NAME:
    case WFF_TPTP_QUOTED:
    case WFF_TPTP_VARIABLE:
    case WFF_TPTP_DISTINCT:
        return tptp_name_node(n);
    case WFF_TPTP_NUMBER: {
        wff_tptp_slice s = n->lexeme;
        int neg = s.len && s.text[0] == '-';
        if (s.len && (s.text[0] == '-' || s.text[0] == '+')) {
            ++s.text;
            --s.len;
        }
        for (size_t i = 0; i < s.len; ++i)
            if (!wff_tptp_digit(s.text[i]))
                die("non-integer TPTP literal is not representable in Wfflet");
        while (s.len > 1 && s.text[0] == '0') {
            ++s.text;
            --s.len;
        }
        r = leaf(WFF_NUMBER, s.text, s.len);
        return neg ? node(WFF_NEG, r, NULL) : r;
    }
    case WFF_TPTP_CALL:
        if (n->left->kind == WFF_TPTP_NAME && n->left->lexeme.len >= 4 &&
            (!memcmp(n->left->lexeme.text, "$let", 4) || !memcmp(n->left->lexeme.text, "$ite", 4)))
            die("TPTP let/if expressions are not representable in Wfflet");
        return apply(tptp_convert(n->left), tptp_convert_list(n->right));
    case WFF_TPTP_APPLY:
        return apply(tptp_convert(n->left), tptp_convert(n->right));
    case WFF_TPTP_FORALL:
    case WFF_TPTP_EXISTS:
    case WFF_TPTP_LAMBDA:
    case WFF_TPTP_CHOICE: {
        N *head = NULL, **tail = &head;
        k = n->kind == WFF_TPTP_FORALL   ? WFF_FORALL
            : n->kind == WFF_TPTP_EXISTS ? WFF_EXISTS
            : n->kind == WFF_TPTP_LAMBDA ? WFF_LAMBDA
                                         : WFF_EPSILON;
        if (k == WFF_EPSILON && n->left->next)
            die("multiple-variable TPTP choice not representable");
        for (const wff_tptp_node *v = n->left; v; v = v->next) {
            const wff_tptp_node *name = v->kind == WFF_TPTP_COLON ? v->left : v;
            b = tptp_name_node(name);
            b->kind = k;
            if (v->kind == WFF_TPTP_COLON) b->type_node = tptp_type_node(v->right);
            *tail = b;
            tail = &b->left;
        }
        *tail = tptp_convert(n->right);
        return head;
    }
    case WFF_TPTP_NOT:
        return node(WFF_NOT, tptp_convert(n->left), NULL);
    case WFF_TPTP_REV_IMPL:
        return node(WFF_IMPL, tptp_convert(n->right), tptp_convert(n->left));
    case WFF_TPTP_NAND:
    case WFF_TPTP_NOR:
        k = n->kind == WFF_TPTP_NAND ? WFF_AND : WFF_OR;
        return node(WFF_NOT, node(k, tptp_convert(n->left), tptp_convert(n->right)), NULL);
    case WFF_TPTP_SEQUENT:
        if (n->left->kind != WFF_TPTP_LIST || n->right->kind != WFF_TPTP_LIST)
            die("expected TPTP sequent lists");
        return node(WFF_SEQUENT, context_node(tptp_convert_list(n->left->left)),
                    context_node(tptp_convert_list(n->right->left)));
    case WFF_TPTP_IFF:
        k = WFF_IFF;
        break;
    case WFF_TPTP_XOR:
        k = WFF_XOR;
        break;
    case WFF_TPTP_IMPL:
        k = WFF_IMPL;
        break;
    case WFF_TPTP_OR:
        k = WFF_OR;
        break;
    case WFF_TPTP_AND:
        k = WFF_AND;
        break;
    case WFF_TPTP_EQ:
        k = WFF_EQ;
        break;
    case WFF_TPTP_NE:
        k = WFF_NE;
        break;
    default:
        die("TPTP construct not representable in Wfflet");
        return NULL;
    }
    l = tptp_convert(n->left);
    r = tptp_convert(n->right);
    return node(k, l, r);
}
/* CNF variables are implicitly universally quantified in TPTP. */
static void tptp_cnf_variables(const wff_tptp_node *n, N **vars) {
    for (; n; n = n->next) {
        if (n->kind == WFF_TPTP_VARIABLE) {
            N *v = tptp_name_node(n);
            N **tail = vars;
            while (*tail && !wff_same_text(*tail, v))
                tail = &(*tail)->next;
            if (!*tail) *tail = v;
        }
        tptp_cnf_variables(n->left, vars);
        tptp_cnf_variables(n->right, vars);
    }
}
static N *tptp_formula(const wff_tptp_record *r) {
    if (r->language == WFF_TPTP_INCLUDE)
        die("include directive: resolve includes before conversion");
    if (wff_tptp_is(r->role, "type") || wff_tptp_is(r->role, "logic"))
        die("standalone TPTP type/logic declarations cannot be represented in Wfflet");
    N *f = tptp_convert(r->formula);
    if (r->language == WFF_TPTP_CNF) {
        N *vars = NULL, *head = NULL, **tail = &head;
        tptp_cnf_variables(r->formula, &vars);
        for (N *v = vars; v;) {
            N *next = v->next;
            v->next = NULL;
            v->kind = WFF_FORALL;
            *tail = v;
            tail = &v->left;
            v = next;
        }
        *tail = f;
        if (head) f = head;
    }
    return f;
}
static int tptp_stream(FILE *in, int convert) {
    if (setjmp(error_jump)) {
        reset();
        fflush(stdout);
        return 1;
    }
    size_t len, cap = 256;
    char *s = read_document(in, &len);
    const char *cur = s, *end = s + len, *next;
    wff_tptp_node *arena = alloc(cap * sizeof *arena);
    for (;;) {
        wff_tptp_record r;
        wff_tptp_error e = wff_tptp_read(cur, (size_t)(end - cur), arena, cap, &r, &next);
        if (e.kind == WFF_TPTP_EOF) break;
        if (e.kind == WFF_TPTP_ERR_ARENA) {
            if (cap > SIZE_MAX / 2 / sizeof *arena) die("TPTP arena too large");
            cap *= 2;
            arena = alloc(cap * sizeof *arena);
            continue;
        }
        if (e.kind != WFF_TPTP_OK) {
            printf("TPTP parse error at byte %zu: %s\n", (size_t)(cur - s) + e.offset,
                   wff_tptp_error_message(e.kind));
            reset();
            return 1;
        }
        if (convert)
            output(tptp_formula(&r));
        else {
            fwrite(cur + r.start, 1, r.end - r.start, stdout);
            putchar('\n');
        }
        cur = next;
    }
    reset();
    return fflush(stdout) == EOF;
}
typedef enum {
    PRINT,
    ASCII,
    DB,
    NAMED,
    SUBST,
    BETA,
    NORM,
    EPS,
    ALPHA,
    EQUAL,
    UNIFY,
    INST,
    CRITICAL,
    PROP,
    UNSAT,
    DIMACS,
    TYPE,
    LATEX,
    TYPST,
    WFF_TPTP_PRINT,
    FROM_TPTP
} command;
static const struct {
    const char *name, *description;
    command cmd;
} commands[] = {
    {"print", "Print Unicode (default)", PRINT},
    {"ascii", "Print ASCII operators", ASCII},
    {"db", "Use De Bruijn indices", DB},
    {"named", "Name binders", NAMED},
    {"subst", "Apply substitutions", SUBST},
    {"beta", "Beta-normalize", BETA},
    {"norm", "Apply substitutions and beta-normalize", NORM},
    {"eps", "Translate quantifiers to epsilon terms", EPS},
    {"alpha", "Test alpha-equivalence of A |- B", ALPHA},
    {"equal", "Compare normalized forms of A |- B", EQUAL},
    {"unify", "Unify A |- B syntactically", UNIFY},
    {"inst", "Instantiate binder |- term", INST},
    {"critical", "Generate a critical formula from epsilon-term |- witness", CRITICAL},
    {"prop", "Check propositional validity", PROP},
    {"unsat", "Check propositional unsatisfiability", UNSAT},
    {"dimacs", "Export DIMACS CNF", DIMACS},
    {"type", "Infer simple types and signatures", TYPE},
    {"tptp", "Print TPTP/TSTP records", WFF_TPTP_PRINT},
    {"from-tptp", "Convert TPTP formulas to Wfflet", FROM_TPTP},
    {"latex", "Print LaTeX math", LATEX},
    {"typst", "Print Typst math", TYPST},
};
static void help(void) {
    puts("Usage: wfflet [command] [file ...]\n"
         "\nCommands:");
    for (size_t i = 0; i < sizeof commands / sizeof *commands; i++)
        printf("  %-9s %s\n", commands[i].name, commands[i].description);
}
static int execute(command cmd, N *root, N *arena, size_t len) {
    C *a, *b;
    N *r;
    switch (cmd) {
    case PRINT:
        output(root);
        break;
    case ASCII:
        wff_print_ascii(stdout, root);
        putchar('\n');
        break;
    case DB:
        output(db(root, 0));
        break;
    case NAMED:
        output(pretty(db(root, 0)));
        break;
    case SUBST:
        output(pretty(subst(db(root, 0), 0, NULL)));
        break;
    case BETA:
        output(pretty(beta(db(root, 0))));
        break;
    case NORM:
        output(pretty(norm(root)));
        break;
    case EPS:
        output(pretty(epsilon(beta(subst(db(root, 1), 0, NULL)), 0, NULL)));
        break;
    case ALPHA:
        pair(root, &a, &b);
        if (!wff_same(db(a, 0), db(b, 0))) {
            puts("no");
            return 1;
        }
        puts("yes");
        break;
    case EQUAL:
        pair(root, &a, &b);
        if (!wff_same(norm(a), norm(b))) {
            puts("no");
            return 1;
        }
        puts("yes");
        break;
    case UNIFY: {
        rule *s = NULL;
        pair(root, &a, &b);
        if (!unify_terms(norm(a), norm(b), &s)) {
            puts("Unification failed");
            return 1;
        }
        putchar('[');
        for (rule *v = s; v; v = v->next) {
            wff_print(stdout, v->var);
            fputs(" := ", stdout);
            wff_print_expr(stdout, pretty(resolve(v->value, 0, s)), WFF_PREC_SEQUENT + 1);
            if (v->next) fputs(", ", stdout);
        }
        puts("]");
        break;
    }
    case INST:
        pair(root, &a, &b);
        a = norm(a);
        b = norm(b);
        if (!wff_is_binder(a->kind)) die("left side must be a binder");
        output(pretty(beta(open_body(a->left, 0, b))));
        break;
    case CRITICAL:
        pair(root, &a, &b);
        a = norm(a);
        b = norm(b);
        if (a->kind != WFF_EPSILON) die("left side must be an epsilon term");
        r = node(WFF_IMPL, open_body(a->left, 0, b), open_body(a->left, 0, a));
        output(pretty(beta(r)));
        break;
    case DIMACS: {
        sat s = {0};
        r = norm(root);
        int seq = r->kind == WFF_SEQUENT;
        encode(&s, seq ? r->left : r, seq ? r->right : NULL);
        print_dimacs(&s, seq);
        break;
    }
    case PROP:
    case UNSAT: {
        sat s = {0};
        r = norm(root);
        if (cmd == UNSAT) {
            if (r->kind == WFF_SEQUENT) die("unsat expects a formula");
            a = r;
            b = NULL;
        } else if (r->kind == WFF_SEQUENT) {
            a = r->left;
            b = r->right;
        } else {
            a = NULL;
            b = r;
        }
        encode(&s, a, b);
        if (!satisfiable(&s)) {
            puts(cmd == UNSAT ? "unsat" : "valid");
            break;
        }
        puts(cmd == UNSAT ? "sat" : "invalid");
        for (size_t i = 0; i < s.cnf.count; i++) {
            wff_print(stdout, pretty(s.cnf.atoms[i].term));
            printf(" = %s\n", s.value[s.cnf.atoms[i].var] > 0 ? "true" : "false");
        }
        return 1;
    }
    case TYPE:
        return wfflet_typecheck(len, arena, root);
    case LATEX:
    case TYPST:
        wff_math_expr(stdout, root, 0, cmd == LATEX ? WFF_MATH_LATEX : WFF_MATH_TYPST, 0);
        putchar('\n');
        break;
    case WFF_TPTP_PRINT:
    case FROM_TPTP:
        die("internal error: expected a document stream");
        break;
    }
    return 0;
}
static int submit(command cmd, char *s, size_t len) {
    if (setjmp(error_jump)) {
        reset();
        fflush(stdout);
        return 1;
    }
    s[len] = 0;
    if (memchr(s, 0, len)) die("unexpected NUL byte");
    if (strspn(s, " \t\r\n\v\f") == len) {
        if (cmd == DIMACS) die("expected a formula or sequent");
        return 0;
    }
    if (len >= SIZE_MAX / sizeof(N)) die("input too large");
    N *arena = alloc((len + 1) * sizeof *arena);
    N *root;
    wff_error error = wff_parse(s, len, arena, len + 1, &root, NULL);
    if (error.kind != WFF_OK) {
        printf("Parse error at byte %zu", error.offset);
        const char *expected = wff_spelling(error.expected);
        if (expected) printf(" (expected %s)", expected);
        putchar('\n');
        reset();
        fflush(stdout);
        return 1;
    }
    int status = execute(cmd, root, arena, len);
    reset();
    return fflush(stdout) == EOF || status;
}
static int stream(command cmd, FILE *in, const char *name) {
    switch (cmd) {
    case WFF_TPTP_PRINT:
        return tptp_stream(in, 0);
    case FROM_TPTP:
        return tptp_stream(in, 1);
    default:
        break;
    }
    size_t cap = 256, len = 0;
    char *s = malloc(cap);
    int ch, status = 0;
    if (!s) {
        puts("Error: out of memory");
        return 1;
    }
    while ((ch = fgetc(in)) != EOF) {
        if (ch == '\n' && cmd != DIMACS) {
            status |= submit(cmd, s, len);
            len = 0;
            continue;
        }
        if (len + 1 == cap) {
            if (cap >= 16u * 1024u * 1024u) {
                puts("Error: input too large");
                status = 1;
                goto done;
            }
            char *p = realloc(s, cap *= 2);
            if (!p) {
                puts("Error: out of memory");
                status = 1;
                goto done;
            }
            s = p;
        }
        s[len++] = (char)ch;
    }
    if (ferror(in)) {
        printf("%s: read error\n", name);
        status = 1;
    } else if (len || cmd == DIMACS)
        status |= submit(cmd, s, len);
done:
    free(s);
    fflush(stdout);
    return status;
}
int main(int argc, char **argv) {
    command cmd = PRINT;
    int i = 1, status = 0;
    if (argc > 1 && (!strcmp(argv[1], "--help") || !strcmp(argv[1], "-h"))) {
        help();
        return 0;
    }
    if (argc > 1) {
        size_t k;
        for (k = 0; k < sizeof commands / sizeof *commands; k++)
            if (!strcmp(argv[1], commands[k].name)) {
                cmd = commands[k].cmd;
                ++i;
                break;
            }
    }
    if (cmd == DIMACS && argc - i > 1) {
        puts("Error: dimacs expects one input file or stdin");
        return 1;
    }
    if (i == argc) return stream(cmd, stdin, "-");
    for (; i < argc; i++) {
        if (!strcmp(argv[i], "-"))
            status |= stream(cmd, stdin, "-");
        else {
            FILE *f = fopen(argv[i], "r");
            if (!f) {
                printf("%s: %s\n", argv[i], strerror(errno));
                status = 1;
            } else {
                status |= stream(cmd, f, argv[i]);
                if (fclose(f) == EOF) status = 1;
            }
        }
    }
    return status;
}
