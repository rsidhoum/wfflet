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


#ifndef WFFPRINT_H
#define WFFPRINT_H

#include "wfflet.h"
#include <stdio.h>

/* One printer writes every notation. A style gives the spelling of each
   operator and what goes around names, binders, calls and lists. */
typedef struct {
    const char *op[WFF_KIND_COUNT];             /* NULL: wff_spelling */
    const char *arrow;                          /* in a function type */
    const char *binder_gap;                     /* after the symbol of a binder */
    const char *name_gap;                       /* between the variables of a binder */
    const char *dot;                            /* before the body of a binder */
    const char *not_gap, *neg_gap;              /* after a negation, a unary minus */
    const char *index;                          /* before the digits of an index */
    const char *lbrace, *rbrace;                /* around a context */
    const char *lcall, *comma;                  /* opening and separating arguments */
    const char *top, *bottom;                   /* truth constants; NULL: as named */
    void (*name)(FILE *, const char *, size_t); /* NULL: as it is */
    int anonymous;                              /* indices instead of variable names */
    int brace_sides; /* braces around a side of a sequent that starts with a context,
                        which is what the parser needs to read it back */
} wff_style;

/* The binders around the node being printed, innermost first. name is
   the binder, or NULL when its variable is printed as an index. */
typedef struct wff_print_scope {
    const wff_node *name;
    const struct wff_print_scope *parent;
} wff_print_scope;

/* The parser has no truth constants: they are names. A style for math
   writes these ones as symbols. 1 for truth, 0 for falsity, -1 otherwise. */
static inline int wff_print_constant(const wff_node *n) {
    static const char *const names[] = {"⊤", "true", "top", "$true", "⊥", "false", "bot", "$false"};
    if (n->kind != WFF_NAME) return -1;
    for (size_t i = 0; i < sizeof names / sizeof *names; ++i)
        if (n->len == strlen(names[i]) && !memcmp(n->text, names[i], n->len)) return i < 4;
    return -1;
}
/* Whether a name occurs in a list of expressions. */
static inline int wff_has_free_name(const wff_node *n, const wff_node *name) {
    for (; n; n = n->next)
        for (const wff_node *a = n; a; a = a->left) {
            if ((a->kind == WFF_NAME && wff_same_text(a, name)) ||
                wff_has_free_name(a->right, name))
                return 1;
            if (a->kind == WFF_CONTEXT) {
                if (wff_has_free_name(a->left, name)) return 1;
                break;
            }
        }
    return 0;
}
/* A binder is printed with its name, unless its body has a free name
   that would then read as the variable. */
static inline const wff_node *wff_display_binder(const wff_node *n, const wff_style *s) {
    return !s->anonymous && n->text && !wff_has_free_name(n->left, n) ? n : NULL;
}
/* An index is printed as the name of its binder, unless a closer binder
   has the same name. */
static inline const wff_node *wff_display_index(const wff_node *n, const wff_print_scope *scope) {
    const wff_print_scope *binder = scope;
    size_t index;
    if (!wff_decimal(n, &index)) return NULL;
    for (; binder && index; --index)
        binder = binder->parent;
    if (!binder || !binder->name) return NULL;
    for (; scope != binder; scope = scope->parent)
        if (scope->name && wff_same_text(scope->name, binder->name)) return NULL;
    return binder->name;
}
static inline int wff_print_precedence(const wff_node *n) {
    int prec = wff_precedence(n->kind);
    if (prec) return prec;
    if (n->kind == WFF_SEQUENT) return WFF_PREC_SEQUENT;
    if (n->kind == WFF_NAME && n->type_node) return WFF_PREC_SEQUENT + 1;
    if (wff_is_binder(n->kind)) return 0;
    if (n->kind == WFF_NOT) return WFF_PREC_PREFIX;
    if (n->kind == WFF_NEG) return WFF_PREC_NEG;
    if (n->kind == WFF_SUBST) return WFF_PREC_SUBST;
    return WFF_PREC_ATOM;
}
static inline const char *wff_style_op(const wff_style *s, wff_kind k) {
    return s->op[k] ? s->op[k] : wff_spelling(k);
}
static inline void wff_style_name(FILE *out, const wff_style *s, const wff_node *n) {
    if (s->name)
        s->name(out, n->text, n->len);
    else
        fwrite(n->text, 1, n->len, out);
}
static inline void wff_print_styled(FILE *out, const wff_node *n, int min, int follow,
                                    const wff_style *s, const wff_print_scope *scope);
/* a -> (b -> c) -> d. Anything else than a name or an arrow is printed
   as an expression. */
static inline void wff_style_type(FILE *out, const wff_node *n, const wff_style *s,
                                  const wff_print_scope *scope) {
    for (;; n = n->right) {
        const wff_node *a = n->kind == WFF_IMPL ? n->left : n;
        if (a->kind == WFF_NAME)
            wff_style_name(out, s, a);
        else if (a->kind == WFF_IMPL) {
            fputc('(', out);
            wff_style_type(out, a, s, scope);
            fputc(')', out);
        } else
            wff_print_styled(out, a, WFF_PREC_ATOM, WFF_PREC_ATOM, s, scope);
        if (a == n) break;
        fprintf(out, " %s ", s->arrow);
    }
}
static inline void wff_style_list(FILE *out, const wff_node *n, const wff_style *s,
                                  const wff_print_scope *scope) {
    for (; n; n = n->next) {
        wff_print_styled(out, n, n->kind == WFF_SEQUENT ? WFF_PREC_SEQUENT + 1 : 0, 0, s, scope);
        if (n->next) fputs(s->comma, out);
    }
}
static inline void wff_style_side(FILE *out, const wff_node *context, const wff_style *s,
                                  const wff_print_scope *scope) {
    if (s->brace_sides && context->left->kind == WFF_CONTEXT)
        wff_print_styled(out, context, 0, 0, s, scope);
    else
        wff_style_list(out, context->left, s, scope);
}
/* The variable of a binder, then the binders that share its symbol, then
   the body. These share a frame, sixteen at a time, so that a long list
   of variables takes little stack. */
static inline void wff_style_binders(FILE *out, const wff_node *n, const wff_style *s,
                                     const wff_print_scope *scope, const wff_node *name) {
    wff_print_scope block[16];
    for (size_t i = 0;;) {
        const wff_node *body = n->left;
        if (name) wff_style_name(out, s, name);
        if (n->type_node) {
            fputs(" : ", out);
            wff_style_type(out, n->type_node, s, scope);
        }
        block[i].name = name;
        block[i].parent = scope;
        scope = &block[i++];
        name = name && body->kind == n->kind ? wff_display_binder(body, s) : NULL;
        if (!name) {
            fputs(s->dot, out);
            wff_print_styled(out, body, WFF_PREC_SEQUENT + 1, 0, s, scope);
            return;
        }
        fputs(s->name_gap, out);
        n = body;
        if (i == sizeof block / sizeof *block) {
            wff_style_binders(out, n, s, scope, name);
            return;
        }
    }
}
/* The operators and right operands of a chain such as a + b + c: the len
   nodes from top down its left operands, innermost first. Halving the
   chain keeps the stack shallow however long the chain is. */
static inline void wff_style_chain(FILE *out, const wff_node *top, size_t len, int follow,
                                   const wff_style *s, const wff_print_scope *scope) {
    int prec = wff_precedence(top->kind);
    while (len > 1) {
        const wff_node *mid = top, *above = top;
        size_t half = len / 2;
        for (size_t i = 0; i < half; ++i) {
            above = mid;
            mid = mid->left;
        }
        wff_style_chain(out, mid, len - half, wff_precedence(above->kind), s, scope);
        len = half;
    }
    fprintf(out, " %s ", wff_style_op(s, top->kind));
    wff_print_styled(out, top->right, prec + !wff_right_assoc(top->kind), follow, s, scope);
}
/* Print n where an operand of precedence min is expected, under the
   binders of scope. follow is the precedence of the operator that comes
   right after n, or 0 when none does: the body of a binder takes every
   operator to its right and the operand of a negation those that bind at
   least as tightly, so these need parentheses only before such an
   operator. */
static inline void wff_print_styled(FILE *out, const wff_node *n, int min, int follow,
                                    const wff_style *s, const wff_print_scope *scope) {
    const wff_node *a;
    int prec = wff_print_precedence(n), parens = prec < min, constant;
    if (wff_is_binder(n->kind))
        parens = follow > 0;
    else if (n->kind == WFF_NOT || n->kind == WFF_NEG)
        parens = parens && follow >= prec;
    if (parens) {
        fputc('(', out);
        follow = 0;
    }
    switch (n->kind) {
    case WFF_NAME:
        constant = s->top ? wff_print_constant(n) : -1;
        if (constant >= 0)
            fputs(constant ? s->top : s->bottom, out);
        else
            wff_style_name(out, s, n);
        if (n->type_node) {
            /* A declaration, as wfftptp.h reads them: there is no syntax for it. */
            fputs(" : ", out);
            wff_style_type(out, n->type_node, s, scope);
        }
        break;
    case WFF_INDEX:
        if ((a = wff_display_index(n, scope)))
            wff_style_name(out, s, a);
        else if (n->text)
            fprintf(out, "%s%.*s", s->index, (int)n->len, n->text);
        else
            fprintf(out, "%s%zu", s->index, n->index);
        break;
    case WFF_CALL:
        wff_print_styled(out, n->left, WFF_PREC_ATOM, WFF_PREC_ATOM, s, scope);
        fputs(s->lcall, out);
        wff_style_list(out, n->right, s, scope);
        fputc(')', out);
        break;
    case WFF_FORALL:
    case WFF_EXISTS:
    case WFF_EPSILON:
    case WFF_LAMBDA:
        fprintf(out, "%s%s", wff_style_op(s, n->kind), s->binder_gap);
        wff_style_binders(out, n, s, scope, wff_display_binder(n, s));
        break;
    case WFF_NOT:
    case WFF_NEG:
        fprintf(out, "%s%s", wff_style_op(s, n->kind), n->kind == WFF_NOT ? s->not_gap : s->neg_gap);
        wff_print_styled(out, n->left, prec, follow, s, scope);
        break;
    case WFF_CONTEXT:
        fputs(s->lbrace, out);
        wff_style_list(out, n->left, s, scope);
        fputs(s->rbrace, out);
        break;
    case WFF_SEQUENT:
        if (n->left->left) {
            wff_style_side(out, n->left, s, scope);
            fputc(' ', out);
        }
        fputs(wff_style_op(s, WFF_SEQUENT), out);
        if (n->right->left) {
            fputc(' ', out);
            wff_style_side(out, n->right, s, scope);
        }
        break;
    case WFF_SUBST:
        wff_print_styled(out, n->left, WFF_PREC_SUBST, WFF_PREC_ATOM, s, scope);
        fputc('[', out);
        wff_style_list(out, n->right, s, scope);
        fputc(']', out);
        break;
    case WFF_BINDING:
        wff_print_styled(out, n->left, 0, 0, s, scope);
        fprintf(out, " %s ", wff_style_op(s, WFF_ASSIGN));
        wff_print_styled(out, n->right, WFF_PREC_SEQUENT + 1, 0, s, scope);
        break;
    default:
        if (wff_precedence(n->kind)) {
            /* The leftmost operand of the chain, then the rest. */
            size_t len = 1;
            for (a = n; wff_precedence(a->left->kind) >= wff_precedence(a->kind) + wff_right_assoc(a->kind);
                 a = a->left)
                ++len;
            prec = wff_precedence(a->kind);
            wff_print_styled(out, a->left, prec + wff_right_assoc(a->kind), prec, s, scope);
            wff_style_chain(out, n, len, follow, s, scope);
        }
    }
    if (parens) fputc(')', out);
}

/* A name as wff_parse reads it: between backticks unless it is plain. */
static inline void wff_text_name(FILE *out, const char *s, size_t len) {
    size_t run = 0, ticks = 1;
    int pad = len && (*s == '`' || s[len - 1] == '`' || (*s == ' ' && s[len - 1] == ' '));
    if (wff_bare_name(s, len)) {
        fwrite(s, 1, len, out);
        return;
    }
    for (size_t i = 0; i < len; ++i) {
        run = s[i] == '`' ? run + 1 : 0;
        if (run >= ticks) ticks = run + 1;
    }
    fprintf(out, "%.*s%s", (int)ticks, "````````````````", pad ? " " : "");
    fwrite(s, 1, len, out);
    fprintf(out, "%s%.*s", pad ? " " : "", (int)ticks, "````````````````");
}
/* Names in LaTeX and Typst. */
static inline void wff_tex_escape(FILE *out, const char *s, size_t len) {
    /* Greek letters are written as commands so that pdfLaTeX has them too. */
    static const char *const greek[][2] = {
        {"α", "alpha"},  {"β", "beta"},    {"γ", "gamma"},  {"δ", "delta"},  {"ζ", "zeta"},
        {"η", "eta"},    {"θ", "theta"},   {"ι", "iota"},   {"κ", "kappa"},  {"μ", "mu"},
        {"ν", "nu"},     {"ξ", "xi"},      {"π", "pi"},     {"ρ", "rho"},    {"σ", "sigma"},
        {"τ", "tau"},    {"υ", "upsilon"}, {"φ", "phi"},    {"ϕ", "varphi"}, {"χ", "chi"},
        {"ψ", "psi"},    {"ω", "omega"},   {"Γ", "Gamma"},  {"Δ", "Delta"},  {"Θ", "Theta"},
        {"Λ", "Lambda"}, {"Ξ", "Xi"},      {"Π", "Pi"},     {"Σ", "Sigma"},  {"Φ", "Phi"},
        {"Ψ", "Psi"},    {"Ω", "Omega"}};
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        size_t g = sizeof greek / sizeof *greek;
        if ((c == 0xCE || c == 0xCF) && i + 1 < len)
            for (g = 0; g < sizeof greek / sizeof *greek && memcmp(s + i, greek[g][0], 2); ++g) {
            }
        if (g < sizeof greek / sizeof *greek) {
            fprintf(out, "\\%s{}", greek[g][1]);
            ++i;
        } else if (c == '\\')
            fputs("\\textbackslash{}", out);
        else if (c == '^')
            fputs("\\textasciicircum{}", out);
        else if (c == '~')
            fputs("\\textasciitilde{}", out);
        else {
            if (c && strchr("%$#_&{}", c)) fputc('\\', out);
            fputc(c, out);
        }
    }
}
static inline void wff_quoted(FILE *out, const char *s, size_t len) {
    fputc('"', out);
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\') fputc('\\', out);
        if (c == '\n')
            fputs("\\n", out);
        else if (c == '\r')
            fputs("\\r", out);
        else if (c == '\t')
            fputs("\\t", out);
        else
            fputc(c, out);
    }
    fputc('"', out);
}
/* What math writes without a font: a name made of digits as it is, and
   a letter followed by digits as that letter with a subscript. */
static inline int wff_math_subscript(FILE *out, const char *s, size_t len, const char *open,
                                     const char *close) {
    size_t i = 1;
    if (!len || !(wff_letter((unsigned char)s[0]) || wff_digit((unsigned char)s[0]))) return 0;
    while (i < len && wff_digit((unsigned char)s[i]))
        ++i;
    if (i < len) return 0;
    if (wff_digit((unsigned char)s[0])) return fwrite(s, 1, len, out), 1;
    fputc(s[0], out);
    if (len > 1) fprintf(out, "%s%.*s%s", open, (int)(len - 1), s + 1, close);
    return 1;
}
static inline void wff_typst_name(FILE *out, const char *s, size_t len) {
    if (!wff_math_subscript(out, s, len, "_(", ")")) wff_quoted(out, s, len);
}
static inline void wff_latex_name(FILE *out, const char *s, size_t len) {
    if (wff_math_subscript(out, s, len, "_{", "}")) return;
    if (len == 2 && ((unsigned char)*s == 0xCE || (unsigned char)*s == 0xCF)) {
        wff_tex_escape(out, s, len);
        return;
    }
    fputs("\\mathrm{", out);
    wff_tex_escape(out, s, len);
    fputc('}', out);
}

/* The styles. */
#define WFF_STYLE_TEXT                                                                            \
    .arrow = "->", .name_gap = " ", .dot = ". ", .neg_gap = "", .index = "#", .lbrace = "{",      \
    .rbrace = "}", .lcall = "(", .comma = ", ", .name = wff_text_name, .brace_sides = 1
static const wff_style wff_style_unicode = {WFF_STYLE_TEXT, .binder_gap = "", .not_gap = ""};
static const wff_style wff_style_debruijn = {
    WFF_STYLE_TEXT, .binder_gap = "", .not_gap = "", .anonymous = 1};
static const wff_style wff_style_ascii = {
    WFF_STYLE_TEXT,
    .op = {[WFF_IFF] = "<->",     [WFF_IMPL] = "->",       [WFF_OR] = "or",
           [WFF_XOR] = "xor",     [WFF_AND] = "and",       [WFF_NOT] = "not",
           [WFF_NE] = "!=",       [WFF_LE] = "<=",         [WFF_GE] = ">=",
           [WFF_SUB] = "-",       [WFF_NEG] = "-",         [WFF_MUL] = "*",
           [WFF_DIV] = "/",       [WFF_FORALL] = "forall", [WFF_EXISTS] = "exists",
           [WFF_EPSILON] = "eps", [WFF_LAMBDA] = "lambda", [WFF_SEQUENT] = "|-",
           [WFF_ASSIGN] = ":="},
    .binder_gap = " ",
    .not_gap = " "};
static const wff_style wff_style_latex = {
    .op = {[WFF_IFF] = "\\leftrightarrow", [WFF_IMPL] = "\\to",       [WFF_OR] = "\\lor",
           [WFF_XOR] = "\\oplus",          [WFF_AND] = "\\land",      [WFF_NOT] = "\\neg",
           [WFF_FORALL] = "\\forall",      [WFF_EXISTS] = "\\exists", [WFF_EPSILON] = "\\varepsilon",
           [WFF_LAMBDA] = "\\lambda",      [WFF_SEQUENT] = "\\vdash", [WFF_SUB] = "-",
           [WFF_NEG] = "-",                [WFF_MUL] = "\\times",     [WFF_DIV] = "\\div",
           [WFF_MOD] = "\\bmod",           [WFF_LE] = "\\le",         [WFF_GE] = "\\ge",
           [WFF_NE] = "\\ne",              [WFF_ASSIGN] = "\\mathrel{:=}"},
    .arrow = "\\to", .binder_gap = " ", .name_gap = "\\,", .dot = ".\\; ", .not_gap = " ",
    .neg_gap = " ", .index = "\\#", .lbrace = "\\{", .rbrace = "\\}", .lcall = "(",
    .comma = ", ", .top = "\\top{}", .bottom = "\\bot{}", .name = wff_latex_name};
static const wff_style wff_style_typst = {
    .op = {[WFF_IFF] = "arrow.l.r",   [WFF_IMPL] = "arrow.r",   [WFF_OR] = "or",
           [WFF_XOR] = "xor",         [WFF_AND] = "and",        [WFF_NOT] = "not",
           [WFF_FORALL] = "forall",   [WFF_EXISTS] = "exists",  [WFF_EPSILON] = "epsilon",
           [WFF_LAMBDA] = "lambda",   [WFF_SEQUENT] = "tack.r", [WFF_SUB] = "-",
           [WFF_NEG] = "-",           [WFF_MUL] = "times",      [WFF_DIV] = "div",
           [WFF_MOD] = "op(\"mod\")", [WFF_LE] = "<=",          [WFF_GE] = ">=",
           [WFF_NE] = "!=",           [WFF_ASSIGN] = ":="},
    .arrow = "arrow.r", .binder_gap = " ", .name_gap = " thin ", .dot = ". thick ",
    .not_gap = " ", .neg_gap = " ", .index = "\"#\"", .lbrace = "\"{\"", .rbrace = "\"}\"",
    .lcall = "(", .comma = ", ", .top = "⊤", .bottom = "⊥", .name = wff_typst_name};
#undef WFF_STYLE_TEXT

/* Entry points. wff_print writes the canonical Unicode operators,
   wff_print_ascii plain ASCII, wff_print_debruijn indices instead of
   variable names; all three write text that wff_parse reads back to the
   same tree. */
static inline void wff_print(FILE *out, const wff_node *n) {
    wff_print_styled(out, n, 0, 0, &wff_style_unicode, NULL);
}
static inline void wff_print_ascii(FILE *out, const wff_node *n) {
    wff_print_styled(out, n, 0, 0, &wff_style_ascii, NULL);
}
static inline void wff_print_debruijn(FILE *out, const wff_node *n) {
    wff_print_styled(out, n, 0, 0, &wff_style_debruijn, NULL);
}
static inline void wff_print_latex(FILE *out, const wff_node *n) {
    wff_print_styled(out, n, 0, 0, &wff_style_latex, NULL);
}
static inline void wff_print_typst(FILE *out, const wff_node *n) {
    wff_print_styled(out, n, 0, 0, &wff_style_typst, NULL);
}
static inline void wff_print_type(FILE *out, const wff_node *n) {
    wff_style_type(out, n, &wff_style_unicode, NULL);
}
/* As an operand of precedence min, for example of an argument (0), of a
   side of a sequent (WFF_PREC_SEQUENT + 1) or of a call (WFF_PREC_ATOM),
   and under the binders of scope. */
static inline void wff_print_scoped(FILE *out, const wff_node *n, int min, int ascii,
                                    const wff_print_scope *scope) {
    wff_print_styled(out, n, min, min ? WFF_PREC_ATOM : 0,
                     ascii ? &wff_style_ascii : &wff_style_unicode, scope);
}
static inline void wff_print_list(FILE *out, const wff_node *n, int ascii,
                                  const wff_print_scope *scope) {
    wff_style_list(out, n, ascii ? &wff_style_ascii : &wff_style_unicode, scope);
}

#endif
