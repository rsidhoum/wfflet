/*
MIT License

Copyright (c) 2026 Wfflet contributors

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
#include <string.h>

/* Public types */
typedef enum {
    WFF_END, WFF_BAD, WFF_NAME, WFF_INDEX, WFF_CALL, WFF_SUBST, WFF_BINDING,
    WFF_IFF, WFF_IMPL, WFF_OR, WFF_XOR, WFF_AND, WFF_NOT, WFF_EQ,
    WFF_FORALL, WFF_EXISTS, WFF_EPSILON, WFF_LAMBDA, WFF_SEQUENT,
    WFF_LPAR, WFF_RPAR, WFF_DOT, WFF_COMMA, WFF_COLON,
    WFF_LBRACKET, WFF_RBRACKET, WFF_ASSIGN,
    WFF_NUMBER, WFF_NE, WFF_LT, WFF_LE, WFF_GT, WFF_GE,
    WFF_ADD, WFF_SUB, WFF_MUL, WFF_DIV, WFF_MOD, WFF_NEG, WFF_KIND_COUNT
} wff_kind;

/* text/len: names, canonical decimal numbers/indices and optional binder names
   (borrowed input slices).
   left/right: binary operands; unary and binder bodies are in left.
   CALL.left is the function head, CALL.right the argument list.
   SUBST.left is the expression, SUBST.right the list of BINDING nodes
   (left target, right replacement). SEQUENT.left/right are formula lists.
   Lists use next. start/end are half-open source byte offsets.
   type_node is an optional type AST. Grouping and binder dots are syntax only. */
typedef struct wff_node {
    wff_kind kind;
    const char *text;
    size_t len, start, end;
    struct wff_node *left, *right, *next, *type_node;
} wff_node;

typedef enum { WFF_OK, WFF_ERR_TOKEN, WFF_ERR_EXPECTED, WFF_ERR_ARENA } wff_error_kind;
typedef struct {
    wff_error_kind kind;
    size_t offset;
    wff_kind found, expected; /* WFF_BAD: no specific expected token */
} wff_error;

/* Operator table: precedence (0 = not infix), right-associative flag, aliases.
   First alias is canonical. Text aliases match whole identifiers.
   Prefix logic, unary minus, substitution and application have reserved levels. */
enum { WFF_PREC_PREFIX = 6, WFF_PREC_NEG = 10, WFF_PREC_SUBST = 11, WFF_PREC_ATOM = 12 };
typedef struct {
    int prec, right;
    const char *const *aliases;
} wff_operator;
static const wff_operator wff_operators[WFF_KIND_COUNT] = {
    [WFF_IFF] = {1, 0, (const char *const[]){"↔", "<==>", "<=>", "<->", "⇔", "≡", "⟷", "⟺", "iff", "equiv", "equivalent", "equivalence", NULL}},
    [WFF_IMPL] = {2, 1, (const char *const[]){"→", "==>", "=>", "->", "⇒", "⊃", "⟶", "⟹", "implies", "impl", "imp", NULL}},
    [WFF_OR] = {3, 0, (const char *const[]){"∨", "\\/", "||", "|", "or", NULL}},
    [WFF_XOR] = {4, 0, (const char *const[]){"⊕", "⊻", "^", "xor", NULL}},
    [WFF_AND] = {5, 0, (const char *const[]){"∧", "/\\", "&&", "&", "and", NULL}},
    [WFF_EQ] = {7, 0, (const char *const[]){"=", "==", "＝", "eq", "equal", "equals", NULL}},
    [WFF_NE] = {7, 0, (const char *const[]){"≠", "!=", "/=", "<>", NULL}},
    [WFF_LT] = {7, 0, (const char *const[]){"<", NULL}},
    [WFF_LE] = {7, 0, (const char *const[]){"≤", "<=", NULL}},
    [WFF_GT] = {7, 0, (const char *const[]){">", NULL}},
    [WFF_GE] = {7, 0, (const char *const[]){"≥", ">=", NULL}},
    [WFF_ADD] = {8, 0, (const char *const[]){"+", NULL}},
    [WFF_SUB] = {8, 0, (const char *const[]){"−", "-", NULL}},
    [WFF_MUL] = {9, 0, (const char *const[]){"×", "*", NULL}},
    [WFF_DIV] = {9, 0, (const char *const[]){"÷", "/", NULL}},
    [WFF_MOD] = {9, 0, (const char *const[]){"mod", "%", NULL}},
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
    [WFF_ASSIGN] = {0, 0, (const char *const[]){":=", "↦", NULL}},
};

/* Public syntax helpers */
static inline const char *wff_spelling(wff_kind k) {
    if (k == WFF_NEG) k = WFF_SUB;
    return (unsigned)k < WFF_KIND_COUNT && wff_operators[k].aliases
        ? wff_operators[k].aliases[0] : NULL;
}
static inline int wff_precedence(wff_kind k) {
    return (unsigned)k < WFF_KIND_COUNT ? wff_operators[k].prec : 0;
}
static inline int wff_right_assoc(wff_kind k) {
    return (unsigned)k < WFF_KIND_COUNT && wff_operators[k].right;
}
static inline int wff_is_binder(wff_kind k) {
    return k == WFF_FORALL || k == WFF_EXISTS || k == WFF_EPSILON || k == WFF_LAMBDA;
}

/* Parser internals */
typedef struct { wff_kind kind; const char *text; size_t len; int spaced; } wff_token;
typedef struct {
    const char *input, *s, *limit, *slash_stop;
    wff_token t;
    wff_node *nodes;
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
            if (!wff_letter((unsigned char)**a) && n > *matched && n <= len &&
                !memcmp(s, *a, n)) { best = (wff_kind)k; *matched = n; }
        }
    return best;
}
static inline void wff_lex(wff_parser *p) {
    const char *s = p->s, *start;
    wff_kind k = WFF_BAD;
    size_t n;
    p->last = (size_t)(s - p->input);
    while (s < p->limit && *s && strchr(" \t\r\n\v\f", *s)) ++s;
    start = s;
    if (s == p->limit) k = WFF_END;
    else if ((k = wff_symbol(s, (size_t)(p->limit-s), &n)) != WFF_BAD) s += n;
    else if (wff_digit((unsigned char)*s) || *s == '#') {
        if (*s == '#') ++s;
        if (s < p->limit && wff_digit((unsigned char)*s)) {
            do { ++s; } while (s < p->limit && wff_digit((unsigned char)*s));
            k = *start == '#' ? WFF_INDEX : WFF_NUMBER;
        }
    } else if (wff_namechar((unsigned char)*s)) {
        do { ++s; } while (s < p->limit && wff_namechar((unsigned char)*s) &&
            ((unsigned char)*s < 128 || wff_symbol(s, (size_t)(p->limit-s), &n) == WFF_BAD));
        k = WFF_NAME;
        for (int i = 0; i < WFF_KIND_COUNT; ++i)
            for (const char *const *a = wff_operators[i].aliases; a && *a; ++a)
                if (wff_letter((unsigned char)**a) && strlen(*a) == (size_t)(s-start) &&
                    !memcmp(start, *a, (size_t)(s-start))) k = (wff_kind)i;
    } else ++s;
    p->t = (wff_token){k, start, (size_t)(s-start), start != p->s};
    p->s = s;
}
static inline int wff_take(wff_parser *p, wff_kind k) {
    if (p->t.kind != k) return 0;
    wff_lex(p); return 1;
}
static inline int wff_error_set(wff_parser *p, wff_error_kind k, wff_kind expected) {
    if (p->error.kind == WFF_OK)
        p->error = (wff_error){k, (size_t)(p->t.text - p->input), p->t.kind, expected};
    return 0;
}
static inline wff_node *wff_fail(wff_parser *p, wff_error_kind k, wff_kind expected) {
    wff_error_set(p, k, expected); return NULL;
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
        n->text = p->t.text; n->len = p->t.len;
        if (n->kind == WFF_INDEX || n->kind == WFF_NUMBER) {
            /* Canonical borrowed decimal slice, without '#' or leading zeros. */
            if (*n->text == '#') { ++n->text; --n->len; }
            while (n->len > 1 && *n->text == '0') { ++n->text; --n->len; }
        }
        wff_lex(p);
    }
    return n;
}
static inline wff_node *wff_expr(wff_parser *p, int min);

/* Types: name | (type) | type -> type (right-associative).
   A NULL output only consumes tokens, without allocating nodes. */
static inline int wff_read_type(wff_parser *p, wff_node **out) {
    wff_node *a = NULL, *n;
    size_t start = (size_t)(p->t.text - p->input);
    if (p->t.kind == WFF_NAME) {
        if (out) { if (!(a = wff_leaf(p))) return 0; }
        else wff_lex(p);
    } else if (wff_take(p, WFF_LPAR)) {
        if (!wff_read_type(p, out ? &a : NULL) || !wff_expect(p, WFF_RPAR)) return 0;
        if (out) { a->start = start; a->end = p->last; }
    } else return wff_error_set(p, WFF_ERR_EXPECTED, WFF_NAME);
    if (wff_take(p, WFF_IMPL)) {
        if (out) {
            if (!(n = wff_new(p, WFF_IMPL))) return 0;
            n->left = a; n->start = a->start;
            if (!wff_read_type(p, &n->right)) return 0;
            n->end = n->right->end; a = n;
        } else if (!wff_read_type(p, NULL)) return 0;
    }
    if (out) *out = a;
    return 1;
}
/* Read an optional name and optional ": type". NULL means lookahead only. */
static inline int wff_binding(wff_parser *p, wff_node *n) {
    if (p->t.kind == WFF_NAME) {
        if (n) { n->text = p->t.text; n->len = p->t.len; }
        wff_lex(p);
    }
    return !wff_take(p, WFF_COLON) || wff_read_type(p, n ? &n->type_node : NULL);
}
/* Negation and dotless binders share prefix precedence. Dots only affect parsing. */
static inline wff_node *wff_bound(wff_parser *p) {
    wff_node *n = wff_new(p, p->t.kind), *b = n;
    int dotted = 0;
    if (!n) return NULL;
    wff_lex(p);
    if (n->kind != WFF_NOT) {
        if (!wff_binding(p, b)) return NULL;
        if (b->text && n->kind != WFF_EPSILON) {
            wff_parser look = *p;
            while (look.t.kind == WFF_NAME && wff_binding(&look, NULL)) {}
            dotted = look.t.kind == WFF_DOT;
            /* Without a dot, only explicitly typed additional names
               are unambiguous: forall x:int y:float P(x,y). */
            while (p->t.kind == WFF_NAME) {
                if (!dotted) {
                    look = *p; wff_lex(&look);
                    if (look.t.kind != WFF_COLON) break;
                }
                if (!(b->left = wff_new(p, n->kind))) return NULL;
                b = b->left;
                if (!wff_binding(p, b)) return NULL;
            }
        }
        dotted = wff_take(p, WFF_DOT);
        if (n->kind == WFF_LAMBDA && !dotted) return wff_fail(p, WFF_ERR_EXPECTED, WFF_DOT);
        /* A dotless anonymous binder needs a parenthesized body or another
           binder; an identifier always starts a named binder. */
        if (!b->text && !dotted && p->t.kind != WFF_LPAR &&
            p->t.kind != WFF_FORALL && p->t.kind != WFF_EXISTS &&
            p->t.kind != WFF_EPSILON) return wff_fail(p, WFF_ERR_EXPECTED, WFF_DOT);
    }
    if (!(b->left = wff_expr(p, dotted ? 0 : WFF_PREC_PREFIX))) return NULL;
    for (wff_node *a = n; ; a = a->left) {
        a->end = b->left->end;
        if (a == b) break;
    }
    return n;
}
static inline int wff_atom_start(wff_kind k) {
    return k == WFF_NAME || k == WFF_INDEX || k == WFF_NUMBER ||
           k == WFF_LPAR || k == WFF_EPSILON || k == WFF_LAMBDA;
}
/* All calls have the same representation, including computed heads. */
static inline wff_node *wff_call(wff_parser *p, wff_node *head) {
    wff_node *n;
    if (head->kind == WFF_CALL) return head;
    if (!(n = wff_new(p, WFF_CALL))) return NULL;
    n->left = head; n->start = head->start; return n;
}
static inline wff_node **wff_arg_tail(wff_node *n) {
    wff_node **arg = &n->right;
    while (*arg) arg = &(*arg)->next;
    return arg;
}
/* Shared comma-separated list parser. Caller handles empty lists. */
static inline int wff_list(wff_parser *p, wff_node **tail) {
    do {
        if (!(*tail = wff_expr(p, 0))) return 0;
        tail = &(*tail)->next;
    } while (wff_take(p, WFF_COMMA));
    return 1;
}
static inline wff_node *wff_atom(wff_parser *p, int spaced_call) {
    wff_token t = p->t;
    wff_node *n;
    if (t.kind == WFF_EPSILON || t.kind == WFF_LAMBDA) return wff_bound(p);
    if (!wff_atom_start(t.kind)) return wff_fail(p, WFF_ERR_TOKEN, WFF_BAD);
    if (wff_take(p, WFF_LPAR)) {
        if (!(n = wff_expr(p, 0)) || !wff_expect(p, WFF_RPAR)) return NULL;
        n->start = (size_t)(t.text - p->input); n->end = p->last;
    } else if (!(n = wff_leaf(p))) return NULL;
    while (p->t.kind == WFF_LPAR && (spaced_call || !p->t.spaced)) {
        wff_lex(p); spaced_call = 0;
        /* Empty application is the head itself: c() and c are identical. */
        if (!wff_take(p, WFF_RPAR)) {
            if (!(n = wff_call(p, n)) || !wff_list(p, wff_arg_tail(n)) ||
                !wff_expect(p, WFF_RPAR)) return NULL;
        }
        n->end = p->last;
    }
    return n;
}
/* Locate a top-level delimiter; only ASCII '/' separates a substitution. */
static inline const char *wff_delimiter(wff_parser p, wff_kind want, int stop_comma) {
    size_t depth = 0;
    for (; p.t.kind != WFF_END; wff_lex(&p)) {
        wff_kind k = p.t.kind;
        if (!depth && k == want && (k != WFF_DIV || p.t.len == 1)) return p.t.text;
        if (!depth && stop_comma && k == WFF_COMMA) break;
        if (k == WFF_LPAR || k == WFF_LBRACKET) ++depth;
        else if (k == WFF_RPAR || k == WFF_RBRACKET) {
            if (!depth) break;
            --depth;
        } else if (k == WFF_BAD) break;
    }
    return NULL;
}
static inline wff_node *wff_postfix(wff_parser *p, wff_node *n) {
    while (p->t.kind == WFF_LBRACKET) {
        wff_node *s, **entry, *b, *first;
        wff_lex(p);
        /* Empty substitution has no entries and needs no node. */
        if (wff_take(p, WFF_RBRACKET)) { n->end = p->last; continue; }
        if (!(s = wff_new(p, WFF_SUBST))) return NULL;
        s->left = n; s->start = n->start; n = s; entry = &s->right;
        do {
            const char *assign = wff_delimiter(*p, WFF_ASSIGN, 1);
            const char *slash = assign ? NULL : wff_delimiter(*p, WFF_DIV, 1);
            const char *stop = p->slash_stop;
            if (!(b = wff_new(p, WFF_BINDING))) return NULL;
            /* Stop at this exact slash, not divisions inside parentheses. */
            if (slash) p->slash_stop = slash;
            if (!assign && !slash &&
                (p->t.kind == WFF_NAME || p->t.kind == WFF_INDEX)) {
                wff_parser look = *p;
                wff_lex(&look);
                first = look.t.kind == WFF_IMPL ? wff_leaf(p) : wff_expr(p, 0);
            } else first = wff_expr(p, 0);
            p->slash_stop = stop;
            if (!first) return NULL;
            if (wff_take(p, WFF_ASSIGN) || wff_take(p, WFF_IMPL)) {
                b->left = first;
                if (!(b->right = wff_expr(p, 0))) return NULL;
            } else if (slash && p->t.text == slash && wff_take(p, WFF_DIV)) {
                b->right = first;
                if (!(b->left = wff_expr(p, 0))) return NULL;
            } else return wff_fail(p, WFF_ERR_EXPECTED, WFF_ASSIGN);
            if (b->left->kind != WFF_NAME && b->left->kind != WFF_INDEX) {
                wff_error_set(p, WFF_ERR_EXPECTED, WFF_NAME);
                p->error.offset = b->left->start; p->error.found = b->left->kind;
                return NULL;
            }
            b->end = p->last; *entry = b; entry = &b->next;
        } while (wff_take(p, WFF_COMMA));
        if (!wff_expect(p, WFF_RBRACKET)) return NULL;
        s->end = p->last;
    }
    return n;
}
static inline wff_node *wff_prefix(wff_parser *p) {
    wff_kind k = p->t.kind;
    wff_node *n;
    if (k == WFF_NOT || k == WFF_FORALL || k == WFF_EXISTS) return wff_bound(p);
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
    wff_node *a = wff_prefix(p), *n;
    int prec;
    while (a && p->t.text != p->slash_stop && (prec = wff_precedence(p->t.kind)) && prec >= min) {
        wff_kind k = p->t.kind;
        if (!(n = wff_new(p, k))) return NULL;
        wff_lex(p);
        n->left = a; n->start = a->start;
        if (!(n->right = wff_expr(p, prec + !wff_right_assoc(k)))) return NULL;
        n->end = n->right->end; a = n;
    }
    return a;
}
static inline int wff_expr_start(wff_kind k) {
    return wff_atom_start(k) || k == WFF_SUB || k == WFF_NOT || k == WFF_FORALL || k == WFF_EXISTS;
}
static inline wff_node *wff_root(wff_parser *p, int prefix) {
    wff_node *a = NULL, *n, **tail = &a;
    if (p->t.kind != WFF_SEQUENT) {
        if (!(a = wff_expr(p, 0))) return NULL;
        if (p->t.kind == WFF_COMMA && wff_delimiter(*p, WFF_SEQUENT, 0)) {
            wff_parser start = *p;
            wff_lex(p);
            if (!wff_list(p, &a->next) || p->t.kind != WFF_SEQUENT) {
                if (prefix && p->error.kind != WFF_ERR_ARENA) {
                    *p = start; a->next = NULL; return a;
                }
                return wff_fail(p, WFF_ERR_EXPECTED, WFF_SEQUENT);
            }
        }
        if (p->t.kind != WFF_SEQUENT) return a;
    }
    if (!(n = wff_new(p, WFF_SEQUENT))) return NULL;
    n->left = a;
    if (a) n->start = a->start;
    wff_lex(p); tail = &n->right;
    if (wff_expr_start(p->t.kind) && !wff_list(p, tail)) return NULL;
    n->end = p->last; return n;
}

/* Public parser: parse exactly len bytes (no terminating NUL required).
   If end is supplied, parse a prefix and return the first unconsumed token,
   or input+len when exhausted; on failure *end is NULL. Without end,
   require all input. Optional error receives the first diagnostic or WFF_OK.
   cap counts nodes. Keep the input and arena alive while the AST is used. */
static inline wff_node *wff_parse(const char *input, size_t len,
                                 wff_node *arena, size_t cap,
                                 const char **end, wff_error *error) {
    wff_parser p = {.input = input, .s = input, .limit = input + len,
                    .nodes = arena, .cap = cap};
    wff_node *root;
    wff_lex(&p);
    root = wff_root(&p, end != NULL);
    if (root && !end && p.t.kind != WFF_END) root = wff_fail(&p, WFF_ERR_EXPECTED, WFF_END);
    if (end) *end = root ? p.t.text : NULL;
    if (error) *error = p.error;
    return root;
}

#endif
