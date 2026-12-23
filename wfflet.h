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

#ifndef WFFLET_H
#define WFFLET_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* Public types */
typedef enum {
    WFF_END,
    WFF_BAD,
    WFF_NAME,
    WFF_INDEX,
    WFF_CALL,
    WFF_SUBST,
    WFF_BINDING,
    WFF_IFF,
    WFF_IMPL,
    WFF_OR,
    WFF_XOR,
    WFF_AND,
    WFF_NOT,
    WFF_EQ,
    WFF_FORALL,
    WFF_EXISTS,
    WFF_EPSILON,
    WFF_LAMBDA,
    WFF_SEQUENT,
    WFF_LPAR,
    WFF_RPAR,
    WFF_DOT,
    WFF_COMMA,
    WFF_COLON,
    WFF_LBRACKET,
    WFF_RBRACKET,
    WFF_ASSIGN,
    WFF_NUMBER,
    WFF_NE,
    WFF_LT,
    WFF_LE,
    WFF_GT,
    WFF_GE,
    WFF_ADD,
    WFF_SUB,
    WFF_MUL,
    WFF_DIV,
    WFF_MOD,
    WFF_NEG,
    WFF_CONTEXT,
    WFF_LBRACE,
    WFF_RBRACE,
    WFF_LET,
    WFF_IN,
    WFF_KIND_COUNT
} wff_kind;

/* text/len: free names, decimal numbers and optional binder names
   (borrowed input slices). WFF_INDEX uses index, counting from the innermost
   binder at zero. Indices larger than SIZE_MAX retain their decimal slice.
   left/right: binary operands; unary and binder bodies are in left.
   CALL.left is the function head, CALL.right the argument list.
   SUBST.left is the expression, SUBST.right the list of BINDING nodes
   (left target, right replacement). SEQUENT.left/right are ordered CONTEXT nodes.
   CONTEXT.left is its member list (NULL when empty). Lists use next.
   start/end are half-open source byte offsets.
   type_node is an optional type AST. Grouping and binder dots are syntax only. */
typedef struct wff_node {
    wff_kind kind;
    const char *text;
    size_t len, start, end;
    struct wff_node *left, *right, *next, *type_node;
    size_t index;
} wff_node;

static inline int wff_is_binder(wff_kind k) {
    return k == WFF_FORALL || k == WFF_EXISTS || k == WFF_EPSILON || k == WFF_LAMBDA;
}

static inline int wff_same_text(const wff_node *a, const wff_node *b) {
    return a->len == b->len && (!a->len || !memcmp(a->text, b->text, a->len));
}
/* Read a decimal number or index without truncating. */
static inline int wff_decimal(const wff_node *n, size_t *value) {
    if (n->kind == WFF_INDEX && !n->text) {
        *value = n->index;
        return 1;
    }
    size_t v = 0;
    for (size_t i = 0; i < n->len; ++i) {
        unsigned digit = (unsigned)(n->text[i] - '0');
        if (digit > 9 || v > (SIZE_MAX - digit) / 10) return 0;
        v = v * 10 + digit;
    }
    *value = v;
    return n->len != 0;
}
static inline int wff_same_head(const wff_node *a, const wff_node *b) {
    if (a->kind != b->kind) return 0;
    if (wff_is_binder(a->kind)) return 1;
    if (a->kind == WFF_INDEX) {
        size_t i, j;
        int fits_a = wff_decimal(a, &i), fits_b = wff_decimal(b, &j);
        if (fits_a || fits_b) return fits_a && fits_b && i == j;
    }
    return wff_same_text(a, b);
}
/* Structural equality excludes source ranges and binder names.
   A term excludes its siblings. */
static inline int wff_same(const wff_node *a, const wff_node *b) {
    while (a && b) {
        if (!wff_same_head(a, b) || !wff_same(a->type_node, b->type_node) ||
            !wff_same(a->left, b->left) || !wff_same(a->right, b->right))
            return 0;
        a = a->next;
        b = b->next;
    }
    return !a && !b;
}
static inline int wff_same_term(const wff_node *a, const wff_node *b) {
    wff_node x = *a, y = *b;
    x.next = y.next = NULL;
    return wff_same(&x, &y);
}

typedef enum { WFF_OK, WFF_ERR_TOKEN, WFF_ERR_EXPECTED, WFF_ERR_ARENA } wff_error_kind;
typedef struct {
    wff_error_kind kind;
    size_t offset;
    wff_kind found, expected; /* WFF_BAD: no specific expected token */
} wff_error;

/* Operator table: precedence (0 = not infix), right-associative flag, aliases.
   First alias is canonical. Text aliases match whole identifiers.
   Prefix logic, unary minus, substitution and application have reserved levels. */
enum {
    WFF_PREC_SEQUENT = 1,
    WFF_PREC_PREFIX = 8,
    WFF_PREC_NEG = 12,
    WFF_PREC_SUBST = 13,
    WFF_PREC_ATOM = 14
};
typedef struct {
    int prec, right;
    const char *const *aliases;
} wff_operator;
static const wff_operator wff_operators[WFF_KIND_COUNT] = {
    [WFF_IFF] = {3, 0,
                 (const char *const[]){"↔", "<==>", "<=>", "<->", "⇔", "≡", "⟷", "⟺", "iff",
                                       "equiv", "equivalent", "equivalence", NULL}},
    [WFF_IMPL] = {4, 1,
                  (const char *const[]){"→", "==>", "=>", "->", "⇒", "⊃", "⟶", "⟹", "implies",
                                        "impl", "imp", NULL}},
    [WFF_OR] = {5, 0, (const char *const[]){"∨", "\\/", "||", "|", "or", NULL}},
    [WFF_XOR] = {6, 0, (const char *const[]){"⊕", "⊻", "^", "xor", NULL}},
    [WFF_AND] = {7, 0, (const char *const[]){"∧", "/\\", "&&", "&", "and", NULL}},
    [WFF_EQ] = {9, 0, (const char *const[]){"=", "==", "＝", "eq", "equal", "equals", NULL}},
    [WFF_NE] = {9, 0, (const char *const[]){"≠", "!=", "/=", "<>", NULL}},
    [WFF_LT] = {9, 0, (const char *const[]){"<", NULL}},
    [WFF_LE] = {9, 0, (const char *const[]){"≤", "<=", NULL}},
    [WFF_GT] = {9, 0, (const char *const[]){">", NULL}},
    [WFF_GE] = {9, 0, (const char *const[]){"≥", ">=", NULL}},
    [WFF_ADD] = {10, 0, (const char *const[]){"+", NULL}},
    [WFF_SUB] = {10, 0, (const char *const[]){"−", "-", NULL}},
    [WFF_MUL] = {11, 0, (const char *const[]){"×", "*", NULL}},
    [WFF_DIV] = {11, 0, (const char *const[]){"÷", "/", NULL}},
    [WFF_MOD] = {11, 0, (const char *const[]){"mod", NULL}},
    [WFF_NOT] = {0, 0, (const char *const[]){"¬", "!", "~", "∼", "not", "neg", NULL}},
    [WFF_FORALL] = {0, 0, (const char *const[]){"∀", "forall", "all", NULL}},
    [WFF_EXISTS] = {0, 0, (const char *const[]){"∃", "exists", "some", "ex", NULL}},
    [WFF_EPSILON] = {0, 0, (const char *const[]){"ε", "ϵ", "epsilon", "eps", NULL}},
    [WFF_LAMBDA] = {0, 0, (const char *const[]){"λ", "lambda", "\\", NULL}},
    [WFF_SEQUENT] = {0, 0, (const char *const[]){"⊢", "|-", NULL}},
    [WFF_LPAR] = {0, 0, (const char *const[]){"(", NULL}},
    [WFF_RPAR] = {0, 0, (const char *const[]){")", NULL}},
    [WFF_DOT] = {0, 0, (const char *const[]){".", NULL}},
    [WFF_COMMA] = {0, 0, (const char *const[]){",", NULL}},
    [WFF_COLON] = {0, 0, (const char *const[]){":", NULL}},
    [WFF_LBRACKET] = {0, 0, (const char *const[]){"[", NULL}},
    [WFF_RBRACKET] = {0, 0, (const char *const[]){"]", NULL}},
    [WFF_LBRACE] = {0, 0, (const char *const[]){"{", NULL}},
    [WFF_RBRACE] = {0, 0, (const char *const[]){"}", NULL}},
    [WFF_ASSIGN] = {0, 0, (const char *const[]){"↦", ":=", "<-", NULL}},
    [WFF_LET] = {0, 0, (const char *const[]){"let", NULL}},
    [WFF_IN] = {0, 0, (const char *const[]){"in", NULL}},
};

/* Public syntax helpers */
static inline const char *wff_spelling(wff_kind k) {

    if (k == WFF_NEG) k = WFF_SUB;
    return (unsigned)k < WFF_KIND_COUNT && wff_operators[k].aliases ? wff_operators[k].aliases[0]
                                                                    : NULL;
}
static inline const char *wff_ascii_spelling(wff_kind k) {
    static const char *const spellings[WFF_KIND_COUNT] = {
        [WFF_IFF] = "<->",     [WFF_IMPL] = "->",       [WFF_OR] = "or",
        [WFF_XOR] = "xor",     [WFF_AND] = "and",       [WFF_NOT] = "not",
        [WFF_NE] = "!=",       [WFF_LE] = "<=",         [WFF_GE] = ">=",
        [WFF_SUB] = "-",       [WFF_NEG] = "-",         [WFF_MUL] = "*",
        [WFF_DIV] = "/",       [WFF_FORALL] = "forall", [WFF_EXISTS] = "exists",
        [WFF_EPSILON] = "eps", [WFF_LAMBDA] = "lambda", [WFF_SEQUENT] = "|-",
        [WFF_ASSIGN] = ":="};
    return (unsigned)k < WFF_KIND_COUNT && spellings[k] ? spellings[k] : wff_spelling(k);
}
static inline int wff_precedence(wff_kind k) {
    return (unsigned)k < WFF_KIND_COUNT ? wff_operators[k].prec : 0;
}
static inline int wff_right_assoc(wff_kind k) {
    return (unsigned)k < WFF_KIND_COUNT && wff_operators[k].right;
}
/* Parser internals */
typedef struct {
    wff_kind kind;
    const char *text;
    size_t len;
    int spaced;
} wff_token;
typedef struct {
    const char *input, *s, *limit, *slash_stop;
    wff_token t;
    wff_node *nodes;
    wff_node *scope;
    size_t cap, n, last;
    wff_error error;
} wff_parser;

static inline int wff_digit(unsigned char c) { return c >= '0' && c <= '9'; }
static inline int wff_letter(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
static inline int wff_namechar(unsigned char c) {
    return wff_letter(c) || wff_digit(c) || c == '_' || c == '\'' || c >= 128;
}
/* Longest symbolic alias wins; bounded matching never reads outside input. */
static inline wff_kind wff_symbol(const char *s, size_t len, size_t *matched) {
    wff_kind best = WFF_BAD;
    *matched = 0;
    for (int k = 0; k < WFF_KIND_COUNT; ++k)
        for (const char *const *a = wff_operators[k].aliases; a && *a; ++a) {
            size_t n = strlen(*a);
            if (!wff_letter((unsigned char)**a) && n > *matched && n <= len && !memcmp(s, *a, n)) {
                best = (wff_kind)k;
                *matched = n;
            }
        }
    return best;
}
static inline void wff_lex(wff_parser *p) {
    const char *s = p->s, *start;
    wff_kind k = WFF_BAD;
    size_t n;
    p->last = (size_t)(s - p->input);
    while (s < p->limit && *s && strchr(" \t\r\n\v\f", *s))
        ++s;
    start = s;
    if (s == p->limit)
        k = WFF_END;
    else if ((k = wff_symbol(s, (size_t)(p->limit - s), &n)) != WFF_BAD)
        s += n;
    else if (wff_digit((unsigned char)*s) || *s == '#') {
        if (*s == '#') ++s;
        if (s < p->limit && wff_digit((unsigned char)*s)) {
            do {
                ++s;
            } while (s < p->limit && wff_digit((unsigned char)*s));
            k = *start == '#' ? WFF_INDEX : WFF_NUMBER;
        }
    } else if (wff_namechar((unsigned char)*s)) {
        do {
            ++s;
        } while (s < p->limit && wff_namechar((unsigned char)*s) &&
                 ((unsigned char)*s < 128 || wff_symbol(s, (size_t)(p->limit - s), &n) == WFF_BAD));
        k = WFF_NAME;
        for (int i = 0; i < WFF_KIND_COUNT; ++i)
            for (const char *const *a = wff_operators[i].aliases; a && *a; ++a)
                if (wff_letter((unsigned char)**a) && strlen(*a) == (size_t)(s - start) &&
                    !memcmp(start, *a, (size_t)(s - start)))
                    k = (wff_kind)i;
    } else
        ++s;
    p->t = (wff_token){k, start, (size_t)(s - start), start != p->s};
    p->s = s;
}
static inline int wff_take(wff_parser *p, wff_kind k) {
    if (p->t.kind != k) return 0;
    wff_lex(p);
    return 1;
}
static inline int wff_error_set(wff_parser *p, wff_error_kind k, wff_kind expected) {
    if (p->error.kind == WFF_OK)
        p->error = (wff_error){k, (size_t)(p->t.text - p->input), p->t.kind, expected};
    return 0;
}
static inline wff_node *wff_fail(wff_parser *p, wff_error_kind k, wff_kind expected) {
    wff_error_set(p, k, expected);
    return NULL;
}
static inline int wff_expect(wff_parser *p, wff_kind k) {
    return wff_take(p, k) || wff_error_set(p, WFF_ERR_EXPECTED, k);
}
static inline wff_node *wff_new(wff_parser *p, wff_kind k) {
    size_t start = (size_t)(p->t.text - p->input);
    if (p->n == p->cap) return wff_fail(p, WFF_ERR_ARENA, WFF_BAD);
    p->nodes[p->n] = (wff_node){.kind = k, .start = start, .end = start + p->t.len};
    return &p->nodes[p->n++];
}
static inline wff_node *wff_leaf(wff_parser *p) {
    wff_node *n = wff_new(p, p->t.kind);
    if (n) {
        n->text = p->t.text;
        n->len = p->t.len;
        if (n->kind == WFF_INDEX || n->kind == WFF_NUMBER) {
            /* Canonical borrowed decimal slice, without '#' or leading zeros. */
            if (*n->text == '#') {
                ++n->text;
                --n->len;
            }
            while (n->len > 1 && *n->text == '0') {
                ++n->text;
                --n->len;
            }
            if (n->kind == WFF_INDEX && wff_decimal(n, &n->index)) {
                n->text = NULL;
                n->len = 0;
            }
        }
        wff_lex(p);
    }
    return n;
}
/* While reading a body, the enclosing declarations are linked through right. */
static inline wff_node *wff_resolve_name(wff_node *n, const wff_node *scope) {
    if (n && n->kind == WFF_NAME) {
        size_t index = 0;
        for (; scope; scope = scope->right, ++index)
            if (scope->text && wff_same_text(n, scope)) {
                n->kind = WFF_INDEX;
                n->index = index;
                n->text = NULL;
                n->len = 0;
                break;
            }
    }
    return n;
}
static inline wff_node *wff_term_leaf(wff_parser *p) {
    return wff_resolve_name(wff_leaf(p), p->scope);
}
static inline wff_node *wff_expr(wff_parser *p, int min);
static inline wff_node *wff_sequence(wff_parser *p, int bare_contexts);

/* Types: name | (type) | type -> type (right-associative).
   A NULL output only consumes tokens, without allocating nodes. */
static inline int wff_read_type(wff_parser *p, wff_node **out) {
    wff_node *a = NULL, *n;
    size_t start = (size_t)(p->t.text - p->input);
    if (p->t.kind == WFF_NAME) {
        if (out) {
            if (!(a = wff_leaf(p))) return 0;
        } else
            wff_lex(p);
    } else if (wff_take(p, WFF_LPAR)) {
        if (!wff_read_type(p, out ? &a : NULL) || !wff_expect(p, WFF_RPAR)) return 0;
        if (out) {
            a->start = start;
            a->end = p->last;
        }
    } else
        return wff_error_set(p, WFF_ERR_EXPECTED, WFF_NAME);
    if (wff_take(p, WFF_IMPL)) {
        if (out) {
            if (!(n = wff_new(p, WFF_IMPL))) return 0;
            n->left = a;
            n->start = a->start;
            if (!wff_read_type(p, &n->right)) return 0;
            n->end = n->right->end;
            a = n;
        } else if (!wff_read_type(p, NULL))
            return 0;
    }
    if (out) *out = a;
    return 1;
}
/* Read an optional name and optional ": type". NULL means lookahead only. */
static inline int wff_binding(wff_parser *p, wff_node *n) {
    if (p->t.kind == WFF_NAME) {
        if (n) {
            n->text = p->t.text;
            n->len = p->t.len;
        }
        wff_lex(p);
    }
    return !wff_take(p, WFF_COLON) || wff_read_type(p, n ? &n->type_node : NULL);
}
/* Negation and dotless binders share prefix precedence. Dots only affect parsing. */
static inline wff_node *wff_bound(wff_parser *p) {
    wff_node *n = wff_new(p, p->t.kind), *b = n;
    wff_node *scope = p->scope;
    int dotted = 0;
    if (!n) return NULL;
    wff_lex(p);
    if (n->kind != WFF_NOT) {
        if (!wff_binding(p, b)) return NULL;
        if (b->text) {
            wff_parser look = *p;
            while (look.t.kind == WFF_NAME && wff_binding(&look, NULL)) {
            }
            dotted = look.t.kind == WFF_DOT;
            /* Without a dot, only explicitly typed additional names
               are unambiguous: forall x:int y:float P(x,y). */
            while (p->t.kind == WFF_NAME) {
                if (!dotted) {
                    look = *p;
                    wff_lex(&look);
                    if (look.t.kind != WFF_COLON) break;
                }
                if (!(b->left = wff_new(p, n->kind))) return NULL;
                b = b->left;
                if (!wff_binding(p, b)) return NULL;
            }
        }
        dotted = wff_take(p, WFF_DOT);
        /* A dotless anonymous binder needs a parenthesized body or another
           binder; an identifier always starts a named binder. */
        if (!b->text && !dotted && p->t.kind != WFF_LPAR && !wff_is_binder(p->t.kind))
            return wff_fail(p, WFF_ERR_EXPECTED, WFF_DOT);
    }
    if (wff_is_binder(n->kind))
        for (wff_node *a = n; a; a = a->left) {
            a->right = p->scope;
            p->scope = a;
        }
    b->left = wff_expr(p, dotted ? 0 : WFF_PREC_PREFIX);
    p->scope = scope;
    for (wff_node *a = n;; a = a->left) {
        a->right = NULL;
        if (b->left) a->end = b->left->end;
        if (a == b) break;
    }
    return b->left ? n : NULL;
}
static inline int wff_atom_start(wff_kind k) {
    return k == WFF_NAME || k == WFF_INDEX || k == WFF_NUMBER || k == WFF_LPAR || k == WFF_LBRACE ||
           k == WFF_LET || wff_is_binder(k);
}
/* All calls have the same representation, including computed heads. */
static inline wff_node *wff_call(wff_parser *p, wff_node *head) {
    wff_node *n;
    if (head->kind == WFF_CALL) return head;
    if (!(n = wff_new(p, WFF_CALL))) return NULL;
    n->left = head;
    n->start = head->start;
    return n;
}
static inline wff_node **wff_arg_tail(wff_node *n) {
    wff_node **arg = &n->right;
    while (*arg)
        arg = &(*arg)->next;
    return arg;
}
/* Shared comma-separated list parser. Caller handles empty lists. */
static inline wff_node **wff_list(wff_parser *p, wff_node **tail) {
    do {
        if (!(*tail = wff_sequence(p, 0))) return NULL;
        tail = &(*tail)->next;
    } while (wff_take(p, WFF_COMMA));
    return tail;
}
/* let x = value in body is an application of lambda x. body to value. */
static inline wff_node *wff_let(wff_parser *p) {
    wff_node *lambda = wff_new(p, WFF_LAMBDA), *value, *call;
    if (!lambda) return NULL;
    wff_lex(p);
    if (p->t.kind != WFF_NAME) return wff_fail(p, WFF_ERR_EXPECTED, WFF_NAME);
    if (!wff_binding(p, lambda) || !wff_expect(p, WFF_EQ) ||
        !(value = wff_expr(p, 0)) || !wff_expect(p, WFF_IN))
        return NULL;

    lambda->right = p->scope;
    p->scope = lambda;
    lambda->left = wff_expr(p, 0);
    p->scope = lambda->right;
    lambda->right = NULL;
    if (!lambda->left) return NULL;
    lambda->end = lambda->left->end;

    if (!(call = wff_call(p, lambda))) return NULL;
    call->right = value;
    call->end = lambda->end;
    return call;
}
static inline wff_node *wff_atom(wff_parser *p, int spaced_call) {
    wff_token t = p->t;
    wff_node *n, **tail = NULL;
    if (wff_is_binder(t.kind)) return wff_bound(p);
    if (t.kind == WFF_LET) return wff_let(p);
    if (!wff_atom_start(t.kind)) return wff_fail(p, WFF_ERR_TOKEN, WFF_BAD);
    if (t.kind == WFF_LBRACE) {
        if (!(n = wff_new(p, WFF_CONTEXT))) return NULL;
        wff_lex(p);
        if (!wff_take(p, WFF_RBRACE) && (!wff_list(p, &n->left) || !wff_expect(p, WFF_RBRACE)))
            return NULL;
        n->end = p->last;
    } else if (wff_take(p, WFF_LPAR)) {
        if (p->t.kind == WFF_RPAR) {
            if (!(n = wff_new(p, WFF_CONTEXT))) return NULL;
            wff_lex(p);
        } else if (!(n = wff_sequence(p, 1)) || !wff_expect(p, WFF_RPAR)) {
            return NULL;
        }
        n->start = (size_t)(t.text - p->input);
        n->end = p->last;
    } else if (!(n = wff_term_leaf(p)))
        return NULL;
    while (p->t.kind == WFF_LPAR && (spaced_call || !p->t.spaced)) {
        wff_lex(p);
        spaced_call = 0;
        /* Empty application is the head itself: c() and c are identical. */
        if (!wff_take(p, WFF_RPAR)) {
            if (!tail) {
                if (!(n = wff_call(p, n))) return NULL;
                tail = wff_arg_tail(n);
            }
            if (!(tail = wff_list(p, tail)) || !wff_expect(p, WFF_RPAR)) return NULL;
        }
        n->end = p->last;
    }
    return n;
}
/* Locate the last top-level ASCII slash in a substitution entry. */
static inline const char *wff_binding_slash(wff_parser p) {
    const char *slash = NULL;
    size_t depth = 0;
    for (; p.t.kind != WFF_END && p.t.kind != WFF_BAD; wff_lex(&p)) {
        wff_kind k = p.t.kind;
        if (!depth && k == WFF_COMMA) break;
        if (!depth && k == WFF_DIV && p.t.len == 1) slash = p.t.text;
        if (k == WFF_LPAR || k == WFF_LBRACKET || k == WFF_LBRACE)
            ++depth;
        else if (k == WFF_RPAR || k == WFF_RBRACKET || k == WFF_RBRACE) {
            if (!depth) break;
            --depth;
        }
    }
    return slash;
}
static inline int wff_target(wff_kind k) { return k == WFF_NAME || k == WFF_INDEX; }
static inline int wff_substitution_binding(wff_parser *p, wff_node *binding) {
    if (wff_target(p->t.kind)) {
        wff_parser look = *p;
        wff_lex(&look);
        if (look.t.kind == WFF_ASSIGN || look.t.kind == WFF_IMPL) {
            if (!(binding->left = wff_term_leaf(p))) return 0;
            wff_lex(p);
            return (binding->right = wff_expr(p, 0)) != NULL;
        }
    }
    const char *slash = wff_binding_slash(*p), *saved = p->slash_stop;
    if (!slash) return wff_error_set(p, WFF_ERR_EXPECTED, WFF_ASSIGN);
    p->slash_stop = slash;
    binding->right = wff_expr(p, 0);
    p->slash_stop = saved;
    if (!binding->right) return 0;
    if (p->t.text != slash) return wff_error_set(p, WFF_ERR_EXPECTED, WFF_DIV);
    wff_lex(p);
    if (!wff_target(p->t.kind)) return wff_error_set(p, WFF_ERR_EXPECTED, WFF_NAME);
    return (binding->left = wff_term_leaf(p)) != NULL;
}
static inline wff_node *wff_postfix(wff_parser *p, wff_node *n) {
    while (wff_take(p, WFF_LBRACKET)) {
        wff_node *substitution, **entry;
        if (wff_take(p, WFF_RBRACKET)) {
            n->end = p->last;
            continue;
        }
        if (!(substitution = wff_new(p, WFF_SUBST))) return NULL;
        substitution->left = n;
        substitution->start = n->start;
        entry = &substitution->right;
        do {
            if (!(*entry = wff_new(p, WFF_BINDING)) || !wff_substitution_binding(p, *entry))
                return NULL;
            (*entry)->end = p->last;
            entry = &(*entry)->next;
        } while (wff_take(p, WFF_COMMA));
        if (!wff_expect(p, WFF_RBRACKET)) return NULL;
        substitution->end = p->last;
        n = substitution;
    }
    return n;
}
static inline wff_node *wff_prefix(wff_parser *p) {
    wff_kind k = p->t.kind;
    wff_node *n;
    if (k == WFF_NOT) return wff_bound(p);
    if (k == WFF_SUB) {
        if (!(n = wff_new(p, WFF_NEG))) return NULL;
        wff_lex(p);
        if (!(n->left = wff_expr(p, WFF_PREC_NEG))) return NULL;
        n->end = n->left->end;
        return n;
    }
    if (!(n = wff_atom(p, 1))) return NULL;
    /* Juxtaposition is curried application, also for computed heads. */
    if (p->t.spaced && wff_atom_start(p->t.kind)) {
        wff_node **arg;
        if (!(n = wff_call(p, n))) return NULL;
        arg = wff_arg_tail(n);
        do {
            if (!(*arg = wff_atom(p, 0))) return NULL;
            arg = &(*arg)->next;
        } while (p->t.spaced && wff_atom_start(p->t.kind));
        n->end = p->last;
    }
    return wff_postfix(p, n);
}
static inline wff_node *wff_expr(wff_parser *p, int min) {
    wff_node *a = wff_prefix(p);
    int prec;
    while (a && p->t.text != p->slash_stop && (prec = wff_precedence(p->t.kind)) && prec >= min) {
        wff_kind k = p->t.kind;
        wff_node *n = wff_new(p, k);
        if (!n) return NULL;
        wff_lex(p);
        n->left = a;
        n->start = a->start;
        if (!(n->right = wff_expr(p, prec + !wff_right_assoc(k)))) return NULL;
        n->end = n->right->end;
        a = n;
    }
    return a;
}
static inline int wff_sequence_end(wff_kind k) {
    return k == WFF_END || k == WFF_RPAR || k == WFF_RBRACE || k == WFF_RBRACKET || k == WFF_COMMA;
}
static inline wff_node *wff_context(wff_parser *p, wff_node *first, int bare_contexts) {
    if (first && first->kind == WFF_CONTEXT && !(bare_contexts && p->t.kind == WFF_COMMA))
        return first;
    wff_node *context = wff_new(p, WFF_CONTEXT);
    if (!context) return NULL;
    context->left = first;
    context->end = context->start;
    if (first) {
        context->start = first->start;
        wff_node *last = first;
        while (bare_contexts && wff_take(p, WFF_COMMA)) {
            if (!(last->next = wff_expr(p, 0))) return NULL;
            last = last->next;
        }
        context->end = last->end;
    }
    return context;
}
/* Only a full expression or parenthesized expression owns bare context commas. */
static inline wff_node *wff_sequence(wff_parser *p, int bare_contexts) {
    wff_node *first = NULL, *left, *sequent, *right = NULL;
    if (p->t.kind != WFF_SEQUENT && !(first = wff_expr(p, 0))) return NULL;
    if (p->t.kind != WFF_SEQUENT && !(bare_contexts && p->t.kind == WFF_COMMA)) return first;
    if (!(left = wff_context(p, first, bare_contexts)) || !(sequent = wff_new(p, WFF_SEQUENT)) ||
        !wff_expect(p, WFF_SEQUENT))
        return NULL;
    if (!wff_sequence_end(p->t.kind) && !(right = wff_expr(p, 0))) return NULL;
    sequent->left = left;
    if (!(sequent->right = wff_context(p, right, bare_contexts))) return NULL;
    if (p->t.kind == WFF_SEQUENT) return wff_fail(p, WFF_ERR_TOKEN, WFF_BAD);
    sequent->start = left->start;
    sequent->end = sequent->right->end;
    return sequent;
}

/* Public parser: parse exactly len bytes (no terminating NUL required).
   If end is supplied, parse a prefix and return the first unconsumed token,
   or input+len when exhausted; on failure *end is NULL. Without end,
   require all input. The output node is NULL on failure. The returned diagnostic has kind WFF_OK on
   success. cap counts nodes. Keep the input and arena alive while the AST is used. */
static inline wff_error wff_parse(const char *input, size_t len, wff_node *arena, size_t cap,
                                  wff_node **out, const char **end) {
    wff_parser p = {.input = input, .s = input, .limit = input + len, .nodes = arena, .cap = cap};
    wff_node *root;
    wff_lex(&p);
    root = wff_sequence(&p, 1);
    if (root && !end && p.t.kind != WFF_END) root = wff_fail(&p, WFF_ERR_EXPECTED, WFF_END);
    if (end) *end = root ? p.t.text : NULL;
    *out = root;
    return p.error;
}

#endif
