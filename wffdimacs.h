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

#ifndef WFFDIMACS_H
#define WFFDIMACS_H
#include "wfflet.h"
#include <limits.h>
#include <stdint.h>
#include <stdio.h>

/* Allocation-free propositional Tseitin encoding.
 * Call wff_cnf_requirements(left,right,&sizes), supply arrays of at least
 * those lengths in wff_cnf, then call wff_cnf_encode(left,right,&cnf).
 * Each side is a context expression (a comma tree, WFF_EMPTY, or a single
 * formula); legacy next-linked lists are also accepted. They denote a
 * conjunction of left formulas and negated right formulas (a counterexample). For a single formula pass
 * (formula,NULL) for SAT, or (NULL,formula) for a validity test.
 * Only propositional connectives and truth constants are interpreted.
 * All other nodes are opaque, structurally compared atoms. Normalize or
 * convert binders to De Bruijn indices first if that is desired.
 * The AST and its borrowed text must outlive the encoding.
 * Requirements/encode/write return 1 on success, 0 on failure.
 */
typedef struct { int lit[3]; } wff_cnf_clause; /* zero ends a clause */
typedef struct { const wff_node *term; int var; } wff_cnf_atom;
typedef struct { wff_kind kind; int a,b,z; } wff_cnf_gate;
typedef struct { size_t atoms, gates, clauses, variables; } wff_cnf_sizes;
typedef struct {
    wff_cnf_atom *atoms;
    wff_cnf_gate *gates;
    wff_cnf_clause *clauses;
    size_t atom_cap, gate_cap, clause_cap;
    size_t count, nclauses; /* output atom and clause counts */
    int vars;              /* output number of SAT variables */
} wff_cnf;

static inline int wff_cnf_constant(const wff_node *n) {
    if (n->kind != WFF_NAME) return -1;
    const char *const names[] = {"⊤", "true", "top", "⊥", "false", "bot"};
    for (size_t i=0; i<sizeof names/sizeof *names; ++i)
        if (n->len==strlen(names[i]) && !memcmp(n->text,names[i],n->len))
            return i<3;
    return -1;
}
static inline int wff_cnf_connective(wff_kind k) {
    return k==WFF_NOT || k==WFF_AND || k==WFF_OR || k==WFF_IMPL || k==WFF_IFF || k==WFF_XOR;
}
static inline int wff_cnf_same(const wff_node *a,const wff_node *b) {
    while (a && b) {
        if (a->kind!=b->kind || a->len!=b->len ||
            (a->len && memcmp(a->text,b->text,a->len)) ||
            !wff_cnf_same(a->type_node,b->type_node) ||
            !wff_cnf_same(a->left,b->left) ||
            !wff_cnf_same(a->right,b->right)) return 0;
        a=a->next; b=b->next;
    }
    return !a && !b;
}
static inline int wff_cnf_same_term(const wff_node *a,const wff_node *b) {
    wff_node x=*a,y=*b; x.next=y.next=NULL;
    return wff_cnf_same(&x,&y);
}
/* Count only the Boolean skeleton, with an overflow-safe bound. */
static inline int wff_cnf_measure(const wff_node *n,size_t *count) {
    if (!n || *count >= (size_t)(INT_MAX-1)/5 || *count >= (SIZE_MAX-1)/5)
        return 0;
    ++*count;
    if (!wff_cnf_connective(n->kind)) return 1;
    return wff_cnf_measure(n->left,count) &&
           (n->kind==WFF_NOT || wff_cnf_measure(n->right,count));
}
/* Comma and empty are interpreted only at a context boundary, not inside
 * an arbitrary formula/opaque atom. next-linked lists remain supported. */
static inline int wff_cnf_measure_context(const wff_node *n,size_t *count) {
    for (;n;n=n->next) {
        if (n->kind==WFF_EMPTY) continue;
        if (n->kind==WFF_COMMA) {
            if (!wff_cnf_measure_context(n->left,count) ||
                !wff_cnf_measure_context(n->right,count)) return 0;
        } else if (!wff_cnf_measure(n,count)) return 0;
    }
    return 1;
}
static inline int wff_cnf_requirements(const wff_node *l,const wff_node *r,
                                      wff_cnf_sizes *out) {
    size_t n=0;
    if (!wff_cnf_measure_context(l,&n) || !wff_cnf_measure_context(r,&n)) return 0;
    *out=(wff_cnf_sizes){n+1,2*n+1,5*n+1,n+1};
    return out->atoms<=SIZE_MAX/sizeof(wff_cnf_atom) &&
           out->gates<=SIZE_MAX/sizeof(wff_cnf_gate) &&
           out->clauses<=SIZE_MAX/sizeof(wff_cnf_clause);
}
static inline void wff_cnf_clause_add(wff_cnf *s,int a,int b,int c) {
    int lit[3]={a,b,c};
    wff_cnf_clause r={{0,0,0}};
    int len=0;
    for (int i=0;i<3;i++) {
        if (!lit[i]) continue;
        int j=0;
        for (;j<len;j++) {
            if (r.lit[j]==-lit[i]) return; /* tautology */
            if (r.lit[j]==lit[i]) break;   /* duplicate */
        }
        if (j==len) r.lit[len++]=lit[i];
    }
    s->clauses[s->nclauses++]=r;
}
static inline int wff_cnf_atom_get(wff_cnf *s,const wff_node *n) {
    for (size_t i=0;i<s->count;i++)
        if (wff_cnf_same_term(s->atoms[i].term,n)) return s->atoms[i].var;
    int v=++s->vars;
    s->atoms[s->count++]=(wff_cnf_atom){n,v};
    return v;
}
/* Share equivalent Boolean gates across formulas. In particular, if
 * a premise asserts A and another contains not A, both refer to the
 * very same Tseitin literal. The table stays below 50% occupancy. */
static inline int wff_cnf_gate_get(wff_cnf *s,wff_kind kind,int a,int b) {
    if (kind==WFF_AND) {
        if (a==-1 || b==-1 || a==-b) return -1;
        if (a==1 || a==b) return b;
        if (b==1) return a;
    } else if (kind==WFF_OR) {
        if (a==1 || b==1 || a==-b) return 1;
        if (a==-1 || a==b) return b;
        if (b==-1) return a;
    } else { /* equivalence */
        if (a==b) return 1;
        if (a==-b) return -1;
        if (a==1) return b;
        if (b==1) return a;
        if (a==-1) return -b;
        if (b==-1) return -a;
    }
    if (a>b) { int tmp=a; a=b; b=tmp; }
    size_t i=((size_t)(unsigned)a*2654435761u ^
              (size_t)(unsigned)b*2246822519u ^
              (size_t)kind*3266489917u)%s->gate_cap;
    while (s->gates[i].z) {
        wff_cnf_gate *g=&s->gates[i];
        if (g->kind==kind && g->a==a && g->b==b) return g->z;
        if (++i==s->gate_cap) i=0;
    }
    int z=++s->vars;
    s->gates[i]=(wff_cnf_gate){kind,a,b,z};
    if (kind==WFF_AND) {
        wff_cnf_clause_add(s,-z,a,0); wff_cnf_clause_add(s,-z,b,0); wff_cnf_clause_add(s,z,-a,-b);
    } else if (kind==WFF_OR) {
        wff_cnf_clause_add(s,z,-a,0); wff_cnf_clause_add(s,z,-b,0); wff_cnf_clause_add(s,-z,a,b);
    } else {
        wff_cnf_clause_add(s,z,-a,-b); wff_cnf_clause_add(s,z,a,b);
        wff_cnf_clause_add(s,-z,-a,b); wff_cnf_clause_add(s,-z,a,-b);
    }
    return z;
}
/* Return a literal equivalent to the formula. Negation costs no new
 * variable. Variable 1 is constrained true, so -1 means false. */
static inline int wff_cnf_literal(wff_cnf *s,const wff_node *n) {
    int c=wff_cnf_constant(n);
    if (c>=0) return c ? 1 : -1;
    if (!wff_cnf_connective(n->kind)) return wff_cnf_atom_get(s,n);
    int a=wff_cnf_literal(s,n->left);
    if (n->kind==WFF_NOT) return -a;
    int b=wff_cnf_literal(s,n->right);
    if (n->kind==WFF_IMPL) return wff_cnf_gate_get(s,WFF_OR,-a,b);
    if (n->kind==WFF_XOR) return -wff_cnf_gate_get(s,WFF_IFF,a,b);
    return wff_cnf_gate_get(s,n->kind,a,b);
}

static inline void wff_cnf_assert_context(wff_cnf *s,const wff_node *n,int sign) {
    for (;n;n=n->next) {
        if (n->kind==WFF_EMPTY) continue;
        if (n->kind==WFF_COMMA) {
            wff_cnf_assert_context(s,n->left,sign);
            wff_cnf_assert_context(s,n->right,sign);
        } else wff_cnf_clause_add(s,sign*wff_cnf_literal(s,n),0,0);
    }
}

static inline int wff_cnf_encode(const wff_node *l,const wff_node *r,wff_cnf *s) {
    wff_cnf_sizes need;
    s->count=s->nclauses=0; s->vars=0;
    if (!wff_cnf_requirements(l,r,&need) ||
        !s->atoms || !s->gates || !s->clauses ||
        s->atom_cap<need.atoms || s->gate_cap<need.gates ||
        s->clause_cap<need.clauses || s->gate_cap>SIZE_MAX/sizeof *s->gates)
        return 0;
    memset(s->gates,0,s->gate_cap*sizeof *s->gates);
    s->vars=1;
    wff_cnf_clause_add(s,1,0,0);
    wff_cnf_assert_context(s,l,1);
    wff_cnf_assert_context(s,r,-1);
    return 1;
}

/* Emit ordinary DIMACS, optionally with a comment for each original atom.
 * The printer callback must write only a single line, without a newline. */
typedef void (*wff_dimacs_atom_printer)(FILE *,const wff_node *,void *);
static inline int wff_dimacs_write(FILE *out,const wff_cnf *s,
                                   wff_dimacs_atom_printer print,void *ctx) {
    fputs("c constant 1 true\n",out);
    if (print) for (size_t i=0;i<s->count;i++) {
        fprintf(out,"c %d ",s->atoms[i].var);
        print(out,s->atoms[i].term,ctx);
        fputc('\n',out);
    }
    fprintf(out,"p cnf %d %zu\n",s->vars,s->nclauses);
    for (size_t i=0;i<s->nclauses;i++) {
        for (int j=0;j<3 && s->clauses[i].lit[j];j++)
            fprintf(out,"%d ",s->clauses[i].lit[j]);
        fputs("0\n",out);
    }
    return !ferror(out);
}
#endif
