#ifndef WFFLET_PRINT_H
#define WFFLET_PRINT_H

#include "../wfflet.h"
#include <stdio.h>

static inline void print_type(FILE *out, const wff_node *n) {
    if (n->kind == WFF_IMPL) {
        if (n->left->kind == WFF_IMPL) fputc('(', out);
        print_type(out, n->left);
        if (n->left->kind == WFF_IMPL) fputc(')', out);
        fputs(" -> ", out); print_type(out, n->right);
    } else fwrite(n->text, 1, n->len, out);
}
static inline void print_binding(FILE *out, const wff_node *n) {
    if (n->text) fwrite(n->text, 1, n->len, out);
    if (n->type_node) {
        fputs(" : ", out); print_type(out, n->type_node);
    }
}
static inline int print_precedence(const wff_node *n) {
    int prec = wff_precedence(n->kind);
    if (prec) return prec;
    if (wff_is_binder(n->kind)) return n->dotted ? 0 : WFF_PREC_PREFIX;
    if (n->kind == WFF_NOT) return WFF_PREC_PREFIX;
    if (n->kind == WFF_SUBST) return WFF_PREC_SUBST;
    return WFF_PREC_ATOM;
}
static inline void print_expr(FILE *out, const wff_node *n, int min);
static inline void print_list(FILE *out, const wff_node *n) {
    for (; n; n = n->next) {
        print_expr(out, n, 0);
        if (n->next) fputs(", ", out);
    }
}
static inline void print_expr(FILE *out, const wff_node *n, int min) {
    const wff_node *a;
    int k = n->kind, prec = print_precedence(n), parens = prec < min;
    if (parens) fputc('(', out);
    switch (k) {
    case WFF_NAME: case WFF_INDEX:
        fwrite(n->text, 1, n->len, out); break;
    case WFF_CALL:
        print_expr(out, n->left, WFF_PREC_ATOM);
        fputc('(', out); print_list(out, n->right); fputc(')', out); break;
    case WFF_FORALL: case WFF_EXISTS: case WFF_EPSILON: case WFF_LAMBDA:
        fputs(wff_spelling(n->kind), out);
        print_binding(out, n);
        while (n->kind != WFF_EPSILON && n->text && n->left->kind == n->kind &&
               n->left->text && n->dotted == n->left->dotted &&
               (n->dotted || n->left->type_node)) {
            n = n->left; fputc(' ', out); print_binding(out, n);
        }
        fputs(n->dotted ? ". " : " ", out);
        if (!n->dotted && !n->text) {
            fputc('(', out); print_expr(out, n->left, 0); fputc(')', out);
        } else print_expr(out, n->left, n->dotted ? 0 : WFF_PREC_PREFIX);
        break;
    case WFF_NOT:
        fputs(wff_spelling(n->kind), out); print_expr(out, n->left, WFF_PREC_PREFIX); break;
    case WFF_SEQUENT:
        print_list(out, n->left);
        if (n->left) fputc(' ', out);
        fputs(wff_spelling(n->kind), out);
        if (n->right) { fputc(' ', out); print_list(out, n->right); }
        break;
    case WFF_SUBST:
        print_expr(out, n->left, WFF_PREC_SUBST); fputc('[', out);
        for (a = n->right; a; a = a->next) {
            print_expr(out, a->left, 0); fputs(" := ", out);
            print_expr(out, a->right, 0);
            if (a->next) fputs(", ", out);
        }
        fputc(']', out); break;
    default:
        print_expr(out, n->left, prec + wff_right_assoc(n->kind));
        fprintf(out, " %s ", wff_spelling(n->kind));
        print_expr(out, n->right, prec + !wff_right_assoc(n->kind));
    }
    if (parens) fputc(')', out);
}
static inline void print_formula(FILE *out, const wff_node *n) {
    print_expr(out, n, 0);
}

#endif
