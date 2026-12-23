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

/* Render a parsed AST to a stream, without a trailing newline.
 * LaTeX and Typst renderers emit math-mode source without dollar delimiters.
 * wff_math_expr and wff_math_inline accept a wrap flag for LaTeX tables.
 * The text printers use binder hints where they preserve the scope of names.
 * wff_print_debruijn emits anonymous binders and explicit indices.
 * Check ferror(out) for an I/O failure. */

/* Canonical printer, adapted from Wfflet's MIT-licensed examples. */
static inline void wff_print_type(FILE *out, const wff_node *n) {
    if (n->kind == WFF_IMPL) {
        if (n->left->kind == WFF_IMPL) fputc('(', out);
        wff_print_type(out, n->left);
        if (n->left->kind == WFF_IMPL) fputc(')', out);
        fputs(" -> ", out);
        wff_print_type(out, n->right);
    } else
        fwrite(n->text, 1, n->len, out);
}
typedef struct wff_print_scope {
    const wff_node *name;
    const struct wff_print_scope *parent;
} wff_print_scope;

static inline int wff_has_free_name(const wff_node *n, const wff_node *name) {
    for (; n; n = n->next)
        if ((n->kind == WFF_NAME && wff_same_text(n, name)) || wff_has_free_name(n->left, name) ||
            wff_has_free_name(n->right, name))
            return 1;
    return 0;
}
static inline const wff_node *wff_display_binder(const wff_node *n, const wff_print_scope *scope) {
    return scope && n->text && !wff_has_free_name(n->left, n) ? n : NULL;
}
static inline const wff_node *wff_display_index(const wff_node *n, const wff_print_scope *scope) {
    const wff_print_scope *binder = scope;
    size_t index;
    if (!wff_decimal(n, &index)) return NULL;
    while (binder && index) {
        binder = binder->parent;
        --index;
    }
    if (!binder || !binder->name) return NULL;
    for (; scope != binder; scope = scope->parent)
        if (scope->name && wff_same_text(scope->name, binder->name)) return NULL;
    return binder->name;
}
static inline void wff_print_index_digits(FILE *out, const wff_node *n) {
    if (n->text)
        fwrite(n->text, 1, n->len, out);
    else
        fprintf(out, "%zu", n->index);
}
static inline int wff_print_precedence(const wff_node *n) {
    int prec = wff_precedence(n->kind);
    if (prec) return prec;
    if (n->kind == WFF_SEQUENT) return WFF_PREC_SEQUENT;
    if (wff_is_binder(n->kind)) return 0;
    if (n->kind == WFF_NOT) return WFF_PREC_PREFIX;
    if (n->kind == WFF_NEG) return WFF_PREC_NEG;
    if (n->kind == WFF_SUBST) return WFF_PREC_SUBST;
    return WFF_PREC_ATOM;
}
static inline void wff_print_scoped(FILE *out, const wff_node *n, int min, int ascii,
                                    const wff_print_scope *scope);
static inline void wff_print_list(FILE *out, const wff_node *n, int ascii,
                                  const wff_print_scope *scope) {
    for (; n; n = n->next) {
        wff_print_scoped(out, n, n->kind == WFF_SEQUENT ? WFF_PREC_SEQUENT + 1 : 0, ascii, scope);
        if (n->next) fputs(", ", out);
    }
}
static inline void wff_print_side(FILE *out, const wff_node *context, int ascii,
                                  const wff_print_scope *scope) {
    if (context->left->kind == WFF_CONTEXT)
        wff_print_scoped(out, context, 0, ascii, scope);
    else
        wff_print_list(out, context->left, ascii, scope);
}
static inline void wff_print_binders(FILE *out, const wff_node *n, int ascii,
                                     const wff_print_scope *scope, const wff_node *name) {
    const wff_node *body = n->left;
    wff_print_scope binder = {name, scope};
    const wff_print_scope *inner = scope ? &binder : NULL;
    const wff_node *next_name = name && body->kind == n->kind ? wff_display_binder(body, inner) : NULL;
    if (name) fwrite(name->text, 1, name->len, out);
    if (n->type_node) {
        fputs(" : ", out);
        wff_print_type(out, n->type_node);
    }
    if (next_name) {
        fputc(' ', out);
        wff_print_binders(out, body, ascii, inner, next_name);
    } else {
        fputs(". ", out);
        wff_print_scoped(out, body, WFF_PREC_SEQUENT + 1, ascii, inner);
    }
}
static inline void wff_print_scoped(FILE *out, const wff_node *n, int min, int ascii,
                                    const wff_print_scope *scope) {
    const wff_node *a;
    int k = n->kind, prec = wff_print_precedence(n), parens = prec < min;
    if (parens) fputc('(', out);
    switch (k) {
    case WFF_INDEX: {
        const wff_node *name = wff_display_index(n, scope);
        if (name)
            fwrite(name->text, 1, name->len, out);
        else {
            fputc('#', out);
            wff_print_index_digits(out, n);
        }
        break;
    }
    case WFF_NAME:
    case WFF_NUMBER:
        fwrite(n->text, 1, n->len, out);
        break;
    case WFF_CALL:
        wff_print_scoped(out, n->left, WFF_PREC_ATOM, ascii, scope);
        fputc('(', out);
        wff_print_list(out, n->right, ascii, scope);
        fputc(')', out);
        break;
    case WFF_FORALL:
    case WFF_EXISTS:
    case WFF_EPSILON:
    case WFF_LAMBDA:
        fputs((ascii ? wff_ascii_spelling(n->kind) : wff_spelling(n->kind)), out);
        if (ascii) fputc(' ', out);
        wff_print_binders(out, n, ascii, scope, wff_display_binder(n, scope));
        break;
    case WFF_NOT:
    case WFF_NEG:
        fputs((ascii ? wff_ascii_spelling(n->kind) : wff_spelling(n->kind)), out);
        if (ascii && k == WFF_NOT) fputc(' ', out);
        wff_print_scoped(out, n->left, prec, ascii, scope);
        break;
    case WFF_CONTEXT:
        fputc('{', out);
        wff_print_list(out, n->left, ascii, scope);
        fputc('}', out);
        break;
    case WFF_SEQUENT:
        if (n->left->left) {
            wff_print_side(out, n->left, ascii, scope);
            fputc(' ', out);
        }
        fputs(ascii ? "|-" : "⊢", out);
        if (n->right->left) {
            fputc(' ', out);
            wff_print_side(out, n->right, ascii, scope);
        }
        break;
    case WFF_SUBST:
        wff_print_scoped(out, n->left, WFF_PREC_SUBST, ascii, scope);
        fputc('[', out);
        for (a = n->right; a; a = a->next) {
            wff_print_scoped(out, a->left, 0, ascii, scope);
            fputs(ascii ? " := " : " ↦ ", out);
            wff_print_scoped(out, a->right, WFF_PREC_SEQUENT + 1, ascii, scope);
            if (a->next) fputs(", ", out);
        }
        fputc(']', out);
        break;
    default:
        wff_print_scoped(out, n->left, prec + wff_right_assoc(n->kind), ascii, scope);
        fprintf(out, " %s ", (ascii ? wff_ascii_spelling(n->kind) : wff_spelling(n->kind)));
        wff_print_scoped(out, n->right, prec + !wff_right_assoc(n->kind), ascii, scope);
    }
    if (parens) fputc(')', out);
}
static inline void wff_print_text(FILE *out, const wff_node *n, int min, int ascii) {
    const wff_print_scope root = {0};
    wff_print_scoped(out, n, min, ascii, &root);
}
static inline void wff_print_expr(FILE *out, const wff_node *n, int min) {
    wff_print_text(out, n, min, 0);
}
static inline void wff_print(FILE *out, const wff_node *n) { wff_print_text(out, n, 0, 0); }
static inline void wff_print_ascii(FILE *out, const wff_node *n) { wff_print_text(out, n, 0, 1); }
static inline void wff_print_debruijn(FILE *out, const wff_node *n) {
    wff_print_scoped(out, n, 0, 0, NULL);
}

static inline int wff_print_constant(const wff_node *n) {
    if (n->kind != WFF_NAME) return -1;
    const char *const names[] = {"⊤", "true", "top", "⊥", "false", "bot"};
    for (size_t i = 0; i < sizeof names / sizeof *names; ++i)
        if (n->len == strlen(names[i]) && !memcmp(n->text, names[i], n->len)) return i < 3;
    return -1;
}

/* Mathematical source printers. They preserve the original AST, including
 * binder names, explicit substitutions and unexpanded proof abbreviations. */
typedef enum { WFF_MATH_LATEX, WFF_MATH_TYPST } wff_math_style;
static inline const char *wff_math_symbol(wff_kind k, wff_math_style style) {
    static const char *const latex[WFF_KIND_COUNT] = {[WFF_IFF] = "\\leftrightarrow",
                                                      [WFF_IMPL] = "\\to",
                                                      [WFF_OR] = "\\lor",
                                                      [WFF_XOR] = "\\oplus",
                                                      [WFF_AND] = "\\land",
                                                      [WFF_NOT] = "\\neg",
                                                      [WFF_EQ] = "=",
                                                      [WFF_FORALL] = "\\forall",
                                                      [WFF_EXISTS] = "\\exists",
                                                      [WFF_EPSILON] = "\\varepsilon",
                                                      [WFF_LAMBDA] = "\\lambda",
                                                      [WFF_SEQUENT] = "\\vdash",
                                                      [WFF_ADD] = "+",
                                                      [WFF_SUB] = "-",
                                                      [WFF_NEG] = "-",
                                                      [WFF_MUL] = "\\times",
                                                      [WFF_DIV] = "\\div",
                                                      [WFF_MOD] = "\\bmod",
                                                      [WFF_LT] = "<",
                                                      [WFF_LE] = "\\le",
                                                      [WFF_GT] = ">",
                                                      [WFF_GE] = "\\ge",
                                                      [WFF_NE] = "\\ne"};
    static const char *const typst[WFF_KIND_COUNT] = {
        [WFF_IFF] = "arrow.l.r", [WFF_IMPL] = "arrow.r",
        [WFF_OR] = "or",         [WFF_XOR] = "xor",
        [WFF_AND] = "and",       [WFF_NOT] = "not",
        [WFF_EQ] = "=",          [WFF_FORALL] = "forall",
        [WFF_EXISTS] = "exists", [WFF_EPSILON] = "epsilon",
        [WFF_LAMBDA] = "lambda", [WFF_SEQUENT] = "tack.r",
        [WFF_ADD] = "+",         [WFF_SUB] = "-",
        [WFF_NEG] = "-",         [WFF_MUL] = "times",
        [WFF_DIV] = "div",       [WFF_MOD] = "op(\"mod\")",
        [WFF_LT] = "<",          [WFF_LE] = "<=",
        [WFF_GT] = ">",          [WFF_GE] = ">=",
        [WFF_NE] = "!="};
    const char *s = (style == WFF_MATH_LATEX ? latex : typst)[k];
    return s ? s : wff_spelling(k);
}
static inline void wff_tex_escape(FILE *out, const char *s, size_t len) {
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        switch (c) {
        case '\\':
            fputs("\\textbackslash{}", out);
            break;
        case '^':
            fputs("\\textasciicircum{}", out);
            break;
        case '~':
            fputs("\\textasciitilde{}", out);
            break;
        case '%':
        case '$':
        case '#':
        case '_':
        case '&':
        case '{':
        case '}':
            fputc('\\', out);
            fputc(c, out);
            break;
        default:
            fputc(c, out);
            break;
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
static inline void wff_math_name(FILE *out, const char *s, size_t len, wff_math_style style) {
    /* Keep a single letter plus numeric suffix in conventional subscript
     * notation, but quote/escape arbitrary multi-character identifiers. */
    if (len && ((s[0] >= 'a' && s[0] <= 'z') || (s[0] >= 'A' && s[0] <= 'Z'))) {
        size_t i = 1;
        while (i < len && s[i] >= '0' && s[i] <= '9')
            ++i;
        if (i == len) {
            fputc(s[0], out);
            if (len > 1) {
                fputs(style == WFF_MATH_LATEX ? "_{" : "_(", out);
                fwrite(s + 1, 1, len - 1, out);
                fputs(style == WFF_MATH_LATEX ? "}" : ")", out);
            }
            return;
        }
    }
    if (style == WFF_MATH_TYPST) {
        wff_quoted(out, s, len);
        return;
    }
    /* Preserve common Greek identifiers even with pdfLaTeX. */
    static const struct {
        const char *unicode, *tex;
    } greek[] = {{"α", "\\alpha"},   {"β", "\\beta"},   {"γ", "\\gamma"},  {"δ", "\\delta"},
                 {"ζ", "\\zeta"},    {"η", "\\eta"},    {"θ", "\\theta"},  {"ι", "\\iota"},
                 {"κ", "\\kappa"},   {"μ", "\\mu"},     {"ν", "\\nu"},     {"ξ", "\\xi"},
                 {"π", "\\pi"},      {"ρ", "\\rho"},    {"σ", "\\sigma"},  {"τ", "\\tau"},
                 {"υ", "\\upsilon"}, {"φ", "\\phi"},    {"ϕ", "\\varphi"}, {"χ", "\\chi"},
                 {"ψ", "\\psi"},     {"ω", "\\omega"},  {"Γ", "\\Gamma"},  {"Δ", "\\Delta"},
                 {"Θ", "\\Theta"},   {"Λ", "\\Lambda"}, {"Ξ", "\\Xi"},     {"Π", "\\Pi"},
                 {"Σ", "\\Sigma"},   {"Φ", "\\Phi"},    {"Ψ", "\\Psi"},    {"Ω", "\\Omega"}};
    for (size_t i = 0; i < sizeof greek / sizeof *greek; i++) {
        if (strlen(greek[i].unicode) == len && !memcmp(s, greek[i].unicode, len)) {
            fputs(greek[i].tex, out);
            fputs("{}", out);
            return;
        }
    }
    fputs("\\mathrm{", out);
    wff_tex_escape(out, s, len);
    fputc('}', out);
}
static inline void wff_math_scoped(FILE *out, const wff_node *n, int min, wff_math_style style,
                                   int wrap, const wff_print_scope *scope);
static inline void wff_math_type(FILE *out, const wff_node *n, wff_math_style style) {
    if (n->kind == WFF_IMPL) {
        if (n->left->kind == WFF_IMPL) fputc('(', out);
        wff_math_type(out, n->left, style);
        if (n->left->kind == WFF_IMPL) fputc(')', out);
        fprintf(out, " %s ", wff_math_symbol(WFF_IMPL, style));
        wff_math_type(out, n->right, style);
    } else
        wff_math_name(out, n->text, n->len, style);
}
static inline void wff_math_binders(FILE *out, const wff_node *n, wff_math_style style, int wrap,
                                    const wff_print_scope *scope, const wff_node *name) {
    const wff_node *body = n->left;
    wff_print_scope binder = {name, scope};
    const wff_node *next_name =
        name && body->kind == n->kind ? wff_display_binder(body, &binder) : NULL;
    if (name) wff_math_name(out, name->text, name->len, style);
    if (n->type_node) {
        fputs(" : ", out);
        wff_math_type(out, n->type_node, style);
    }
    if (next_name) {
        fputs(style == WFF_MATH_LATEX ? "\\," : " ", out);
        wff_math_binders(out, body, style, wrap, &binder, next_name);
    } else {
        fputs(style == WFF_MATH_LATEX ? ".\\; " : ". ", out);
        wff_math_scoped(out, body, WFF_PREC_SEQUENT + 1, style, wrap, &binder);
    }
}
static inline void wff_math_list(FILE *out, const wff_node *n, wff_math_style style, int wrap,
                                 const wff_print_scope *scope) {
    for (; n; n = n->next) {
        wff_math_scoped(out, n, n->kind == WFF_SEQUENT ? WFF_PREC_SEQUENT + 1 : 0, style, wrap, scope);
        if (n->next) fputs(style == WFF_MATH_LATEX && wrap ? ",\\allowbreak{} " : ", ", out);
    }
}
static inline void wff_math_scoped(FILE *out, const wff_node *n, int min, wff_math_style style,
                                   int wrap, const wff_print_scope *scope) {
    int prec = wff_print_precedence(n), parens = prec < min;
    if (parens) fputc('(', out);
    switch (n->kind) {
    case WFF_NAME: {
        int c = wff_print_constant(n);
        if (c >= 0)
            fputs(style == WFF_MATH_LATEX ? (c ? "\\top{}" : "\\bot{}") : (c ? "⊤" : "⊥"), out);
        else
            wff_math_name(out, n->text, n->len, style);
        break;
    }
    case WFF_INDEX: {
        const wff_node *name = wff_display_index(n, scope);
        if (name)
            wff_math_name(out, name->text, name->len, style);
        else {
            fputs(style == WFF_MATH_LATEX ? "\\#" : "\"#\"", out);
            wff_print_index_digits(out, n);
        }
        break;
    }
    case WFF_NUMBER:
        fwrite(n->text, 1, n->len, out);
        break;
    case WFF_CALL:
        wff_math_scoped(out, n->left, WFF_PREC_ATOM, style, wrap, scope);
        fputc('(', out);
        if (style == WFF_MATH_LATEX && wrap) fputs("\\allowbreak{}", out);
        wff_math_list(out, n->right, style, wrap, scope);
        fputc(')', out);
        break;
    case WFF_FORALL:
    case WFF_EXISTS:
    case WFF_EPSILON:
    case WFF_LAMBDA:
        fprintf(out, "%s ", wff_math_symbol(n->kind, style));
        wff_math_binders(out, n, style, wrap, scope, wff_display_binder(n, scope));
        break;
    case WFF_NOT:
    case WFF_NEG:
        fprintf(out, "%s ", wff_math_symbol(n->kind, style));
        wff_math_scoped(out, n->left, prec, style, wrap, scope);
        break;
    case WFF_CONTEXT:
        fputs(style == WFF_MATH_LATEX ? "\\{" : "\"{\"", out);
        wff_math_list(out, n->left, style, wrap, scope);
        fputs(style == WFF_MATH_LATEX ? "\\}" : "\"}\"", out);
        break;
    case WFF_SEQUENT:
        if (n->left->left) {
            wff_math_list(out, n->left->left, style, wrap, scope);
            fputc(' ', out);
        }
        fputs(wff_math_symbol(n->kind, style), out);
        if (n->right->left) {
            fputc(' ', out);
            wff_math_list(out, n->right->left, style, wrap, scope);
        }
        break;
    case WFF_SUBST:
        wff_math_scoped(out, n->left, WFF_PREC_SUBST, style, wrap, scope);
        fputc('[', out);
        for (const wff_node *b = n->right; b; b = b->next) {
            wff_math_scoped(out, b->left, 0, style, wrap, scope);
            fputs(style == WFF_MATH_LATEX ? " \\mathrel{:=} " : " := ", out);
            wff_math_scoped(out, b->right, WFF_PREC_SEQUENT + 1, style, wrap, scope);
            if (b->next) fputs(", ", out);
        }
        fputc(']', out);
        break;
    default:
        wff_math_scoped(out, n->left, prec + wff_right_assoc(n->kind), style, wrap, scope);
        fprintf(out, " %s ", wff_math_symbol(n->kind, style));
        wff_math_scoped(out, n->right, prec + !wff_right_assoc(n->kind), style, wrap, scope);
        break;
    }
    if (parens) fputc(')', out);
}
static inline void wff_math_expr(FILE *out, const wff_node *n, int min, wff_math_style style,
                                 int wrap) {
    const wff_print_scope root = {0};
    wff_math_scoped(out, n, min, style, wrap, &root);
}

static inline void wff_math_inline(FILE *out, const wff_node *n, wff_math_style style, int wrap) {
    fputc('$', out);
    wff_math_expr(out, n, 0, style, wrap);
    fputc('$', out);
}

static inline void wff_print_latex(FILE *out, const wff_node *n) {
    wff_math_expr(out, n, 0, WFF_MATH_LATEX, 0);
}
static inline void wff_print_typst(FILE *out, const wff_node *n) {
    wff_math_expr(out, n, 0, WFF_MATH_TYPST, 0);
}

#endif
