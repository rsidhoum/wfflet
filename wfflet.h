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

/* The parser is recursive. This bounds the nesting of expressions and of
   types; each level takes about half a kilobyte of stack. */
#ifndef WFF_MAX_DEPTH
#define WFF_MAX_DEPTH 1000
#endif

/* Tokens and nodes share one enumeration. A tree holds no kind before
   WFF_NAME. */
typedef enum {
    WFF_END,
    WFF_BAD,
    WFF_LPAR,
    WFF_RPAR,
    WFF_LBRACKET,
    WFF_RBRACKET,
    WFF_LBRACE,
    WFF_RBRACE,
    WFF_DOT,
    WFF_COMMA,
    WFF_COLON,
    WFF_ASSIGN,
    WFF_LET,
    WFF_IN,
    /* leaves */
    WFF_NAME,
    WFF_INDEX,
    /* structure */
    WFF_CALL,
    WFF_SUBST,
    WFF_BINDING,
    WFF_SEQUENT,
    WFF_CONTEXT,
    /* connectives */
    WFF_NOT,
    WFF_AND,
    WFF_XOR,
    WFF_OR,
    WFF_IMPL,
    WFF_IFF,
    /* relations */
    WFF_EQ,
    WFF_NE,
    WFF_LT,
    WFF_LE,
    WFF_GT,
    WFF_GE,
    /* arithmetic */
    WFF_ADD,
    WFF_SUB,
    WFF_MUL,
    WFF_DIV,
    WFF_MOD,
    WFF_NEG,
    /* binders */
    WFF_FORALL,
    WFF_EXISTS,
    WFF_EPSILON,
    WFF_LAMBDA,
    WFF_KIND_COUNT
} wff_kind;

/* A node of the tree.
   NAME: text/len is the name, which is not empty. A number is a name
   like any other: 12 is the name 12.
   INDEX: index counts the binders outwards, the innermost being zero. An
   index too large for size_t keeps its digits in text instead.
   Binders (FORALL, EXISTS, EPSILON, LAMBDA): left is the body, text/len
   an optional name to print the variable with, type_node an optional type.
   NOT, NEG: left is the operand. Other operators: left and right.
   CALL: left is the head, right the list of arguments.
   SUBST: left is the expression, right the list of BINDING nodes, each
   with its target in left and the replacement in right.
   SEQUENT: left and right are CONTEXT nodes.
   CONTEXT: left is the list of members, NULL when there are none.
   Lists are linked through next; any other child has next == NULL.
   A type is a NAME, or an IMPL of two types.
   text points into the input, and start/end are byte offsets into it.
   Parentheses and binder dots leave no trace. */
typedef struct wff_node {
    wff_kind kind;
    const char *text;
    size_t len, start, end;
    struct wff_node *left, *right, *next, *type_node;
    size_t index;
} wff_node;

static inline int wff_is_binder(wff_kind k) { return k >= WFF_FORALL && k <= WFF_LAMBDA; }

static inline int wff_same_text(const wff_node *a, const wff_node *b) {
    return a->len == b->len && (!a->len || !memcmp(a->text, b->text, a->len));
}
/* The value of an INDEX, or of a name made of digits. Returns 0 when it
   is not one or does not fit in size_t. */
static inline int wff_decimal(const wff_node *n, size_t *value) {
    size_t v = 0;
    if (n->kind == WFF_INDEX && !n->text) {
        *value = n->index;
        return 1;
    }
    for (size_t i = 0; i < n->len; ++i) {
        unsigned digit = (unsigned)(n->text[i] - '0');
        if (digit > 9 || v > (SIZE_MAX - digit) / 10) return 0;
        v = v * 10 + digit;
    }
    *value = v;
    return n->len != 0;
}
/* Whether two nodes are the same apart from their children. */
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
/* Structural equality. Source ranges and the names of binders do not
   count. wff_same compares two lists, wff_same_term two nodes without
   their next. Neither recurses along a list or down a chain of left
   operands, so long conjunctions cost no stack. */
static inline int wff_same(const wff_node *a, const wff_node *b);
static inline int wff_same_term(const wff_node *a, const wff_node *b) {
    for (; a && b; a = a->left, b = b->left) {
        if (!wff_same_head(a, b) || !wff_same(a->type_node, b->type_node) ||
            !wff_same(a->right, b->right))
            return 0;
        if (a->kind == WFF_CONTEXT) return wff_same(a->left, b->left);
    }
    return !a && !b;
}
static inline int wff_same(const wff_node *a, const wff_node *b) {
    for (; a && b; a = a->next, b = b->next)
        if (!wff_same_term(a, b)) return 0;
    return !a && !b;
}

typedef enum {
    WFF_OK,
    WFF_ERR_TOKEN,    /* this token cannot start an expression */
    WFF_ERR_EXPECTED, /* another token was expected */
    WFF_ERR_ARENA,    /* out of nodes */
    WFF_ERR_DEPTH     /* nested deeper than WFF_MAX_DEPTH */
} wff_error_kind;
typedef struct {
    wff_error_kind kind;
    size_t offset;            /* where the token that stopped the parser starts */
    wff_kind found, expected; /* WFF_BAD: no specific expected token */
    size_t len;               /* length of that token */
} wff_error;

/* Every spelling the lexer accepts. The first symbol of a kind is its
   canonical spelling, the one wff_print writes. A word only matches a
   whole identifier, so these words are reserved. */
typedef struct {
    char text[12];
    unsigned char len, kind;
} wff_alias;
#define WFF_A(kind, text) {text, sizeof(text) - 1, kind}
static const wff_alias wff_symbols[] = {
    WFF_A(WFF_IFF, "↔"),     WFF_A(WFF_IFF, "<==>"),  WFF_A(WFF_IFF, "<=>"),
    WFF_A(WFF_IFF, "<->"),   WFF_A(WFF_IFF, "⇔"),     WFF_A(WFF_IFF, "≡"),
    WFF_A(WFF_IFF, "⟷"),     WFF_A(WFF_IFF, "⟺"),
    WFF_A(WFF_IMPL, "→"),    WFF_A(WFF_IMPL, "==>"),  WFF_A(WFF_IMPL, "=>"),
    WFF_A(WFF_IMPL, "->"),   WFF_A(WFF_IMPL, "⇒"),    WFF_A(WFF_IMPL, "⊃"),
    WFF_A(WFF_IMPL, "⟶"),    WFF_A(WFF_IMPL, "⟹"),
    WFF_A(WFF_OR, "∨"),      WFF_A(WFF_OR, "\\/"),    WFF_A(WFF_OR, "||"),
    WFF_A(WFF_OR, "|"),
    WFF_A(WFF_XOR, "⊕"),     WFF_A(WFF_XOR, "⊻"),     WFF_A(WFF_XOR, "^"),
    WFF_A(WFF_AND, "∧"),     WFF_A(WFF_AND, "/\\"),   WFF_A(WFF_AND, "&&"),
    WFF_A(WFF_AND, "&"),
    WFF_A(WFF_NOT, "¬"),     WFF_A(WFF_NOT, "!"),     WFF_A(WFF_NOT, "~"),
    WFF_A(WFF_NOT, "∼"),
    WFF_A(WFF_EQ, "="),      WFF_A(WFF_EQ, "=="),     WFF_A(WFF_EQ, "＝"),
    WFF_A(WFF_NE, "≠"),      WFF_A(WFF_NE, "!="),     WFF_A(WFF_NE, "/="),
    WFF_A(WFF_NE, "<>"),
    WFF_A(WFF_LT, "<"),      WFF_A(WFF_LE, "≤"),      WFF_A(WFF_LE, "<="),
    WFF_A(WFF_GT, ">"),      WFF_A(WFF_GE, "≥"),      WFF_A(WFF_GE, ">="),
    WFF_A(WFF_ADD, "+"),     WFF_A(WFF_SUB, "−"),     WFF_A(WFF_SUB, "-"),
    WFF_A(WFF_MUL, "×"),     WFF_A(WFF_MUL, "*"),     WFF_A(WFF_DIV, "÷"),
    WFF_A(WFF_DIV, "/"),
    WFF_A(WFF_FORALL, "∀"),  WFF_A(WFF_EXISTS, "∃"),  WFF_A(WFF_EPSILON, "ε"),
    WFF_A(WFF_EPSILON, "ϵ"), WFF_A(WFF_LAMBDA, "λ"),  WFF_A(WFF_LAMBDA, "\\"),
    WFF_A(WFF_SEQUENT, "⊢"), WFF_A(WFF_SEQUENT, "|-"),
    WFF_A(WFF_ASSIGN, "↦"),  WFF_A(WFF_ASSIGN, ":="), WFF_A(WFF_ASSIGN, "<-"),
    WFF_A(WFF_LPAR, "("),    WFF_A(WFF_RPAR, ")"),    WFF_A(WFF_LBRACKET, "["),
    WFF_A(WFF_RBRACKET, "]"), WFF_A(WFF_LBRACE, "{"), WFF_A(WFF_RBRACE, "}"),
    WFF_A(WFF_DOT, "."),     WFF_A(WFF_COMMA, ","),   WFF_A(WFF_COLON, ":"),
};
static const wff_alias wff_words[] = {
    WFF_A(WFF_IFF, "iff"),         WFF_A(WFF_IFF, "equiv"),      WFF_A(WFF_IFF, "equivalent"),
    WFF_A(WFF_IFF, "equivalence"), WFF_A(WFF_IMPL, "implies"),   WFF_A(WFF_IMPL, "impl"),
    WFF_A(WFF_IMPL, "imp"),        WFF_A(WFF_OR, "or"),          WFF_A(WFF_XOR, "xor"),
    WFF_A(WFF_AND, "and"),         WFF_A(WFF_NOT, "not"),        WFF_A(WFF_NOT, "neg"),
    WFF_A(WFF_EQ, "eq"),           WFF_A(WFF_EQ, "equal"),       WFF_A(WFF_EQ, "equals"),
    WFF_A(WFF_MOD, "mod"),         WFF_A(WFF_FORALL, "forall"),  WFF_A(WFF_FORALL, "all"),
    WFF_A(WFF_EXISTS, "exists"),   WFF_A(WFF_EXISTS, "some"),    WFF_A(WFF_EXISTS, "ex"),
    WFF_A(WFF_EPSILON, "epsilon"), WFF_A(WFF_EPSILON, "eps"),    WFF_A(WFF_LAMBDA, "lambda"),
    WFF_A(WFF_LET, "let"),         WFF_A(WFF_IN, "in"),
};
#undef WFF_A

/* The canonical spelling of an operator or a punctuation token, or NULL. */
static inline const char *wff_spelling(wff_kind k) {
    if (k == WFF_NEG) k = WFF_SUB;
    for (size_t i = 0; i < sizeof wff_symbols / sizeof *wff_symbols; ++i)
        if (wff_symbols[i].kind == k) return wff_symbols[i].text;
    for (size_t i = 0; i < sizeof wff_words / sizeof *wff_words; ++i)
        if (wff_words[i].kind == k) return wff_words[i].text;
    return NULL;
}

/* Infix operators bind tighter as their precedence grows; the other kinds
   have none. Only implication associates to the right. Negation, binders
   without a dot, unary minus, substitution and application have fixed
   levels in between. */
enum {
    WFF_PREC_SEQUENT = 1,
    WFF_PREC_PREFIX = 8,
    WFF_PREC_NEG = 12,
    WFF_PREC_SUBST = 13,
    WFF_PREC_ATOM = 14
};
static inline int wff_precedence(wff_kind k) {
    static const unsigned char precedences[WFF_KIND_COUNT] = {
        [WFF_IFF] = 3,  [WFF_IMPL] = 4, [WFF_OR] = 5,   [WFF_XOR] = 6,  [WFF_AND] = 7,  [WFF_EQ] = 9,
        [WFF_NE] = 9,   [WFF_LT] = 9,   [WFF_LE] = 9,   [WFF_GT] = 9,   [WFF_GE] = 9,   [WFF_ADD] = 10,
        [WFF_SUB] = 10, [WFF_MUL] = 11, [WFF_DIV] = 11, [WFF_MOD] = 11};
    return (unsigned)k < WFF_KIND_COUNT ? precedences[k] : 0;
}
static inline int wff_right_assoc(wff_kind k) { return k == WFF_IMPL; }

/* The parser's state. It is public so that a format built on wfflet can
   read its own records with the same lexer and the functions below:
   fill input, s, limit, nodes and cap, zero the rest, and call wff_lex
   once to read the first token. */
typedef struct {
    wff_kind kind;
    const char *text;  /* the token in the input; of a `quoted name`, the name */
    size_t len;
    int spaced;        /* white space comes before it */
    size_t start, end; /* its byte offsets */
} wff_token;
typedef struct {
    const char *input, *s, *limit; /* s: where the next token is read */
    wff_token t;                   /* the current token */
    wff_node *nodes;
    wff_node *scope; /* the binders around the current position, innermost
                        first, linked through right while they are open */
    size_t cap, n;   /* nodes available and used */
    size_t last;     /* where the previous token ends */
    wff_error error; /* the first error */
    int depth;       /* current nesting */
    int entry;       /* reading a t[u / x] entry: see wff_separator */
    size_t separator; /* one past the start of the slash last found to separate */
} wff_parser;

static inline int wff_digit(unsigned char c) { return c >= '0' && c <= '9'; }
static inline int wff_letter(unsigned char c) { return (c | 32) >= 'a' && (c | 32) <= 'z'; }
static inline int wff_space(unsigned char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
/* Any byte of a multi-byte UTF-8 character can be part of a name. */
static inline int wff_namechar(unsigned char c) {
    return wff_letter(c) || wff_digit(c) || c == '_' || c == '\'' || c == '$' || c >= 128;
}
static inline const char *wff_digits(const char *s, const char *limit) {
    while (s < limit && wff_digit((unsigned char)*s))
        ++s;
    return s;
}
/* A name between backticks can hold any text. A run of backticks opens
   it and the next run of the same length closes it; one space inside
   each end is padding, for a name that starts or ends with a backtick.
   Returns the end of the token, or NULL when it is not closed. */
static inline const char *wff_quoted_name(const char *s, const char *limit, const char **text,
                                          size_t *len) {
    const char *body = s, *q, *r;
    size_t run;
    while (body < limit && *body == '`')
        ++body;
    run = (size_t)(body - s);
    for (q = body; q < limit; q = r > q ? r : q + 1) {
        for (r = q; r < limit && *r == '`'; ++r) {
        }
        if ((size_t)(r - q) != run) continue;
        *len = (size_t)(q - body);
        if (*len >= 3 && *body == ' ' && q[-1] == ' ') {
            ++body;
            *len -= 2;
        }
        *text = body;
        return r;
    }
    return NULL;
}
/* The longest symbol at s, or WFF_BAD. Reads at most len bytes. */
static inline wff_kind wff_symbol(const char *s, size_t len, size_t *matched) {
    wff_kind best = WFF_BAD;
    *matched = 0;
    for (size_t i = 0; i < sizeof wff_symbols / sizeof *wff_symbols; ++i) {
        const wff_alias *a = &wff_symbols[i];
        if (a->text[0] == *s && a->len > *matched && a->len <= len && !memcmp(s, a->text, a->len)) {
            best = (wff_kind)a->kind;
            *matched = a->len;
        }
    }
    return best;
}
/* The kind of an identifier: a reserved word, or else a name. */
static inline wff_kind wff_word(const char *s, size_t len) {
    if (len >= 2 && len < sizeof wff_words->text && *s >= 'a' && *s <= 'z')
        for (size_t i = 0; i < sizeof wff_words / sizeof *wff_words; ++i)
            if (wff_words[i].len == len && !memcmp(s, wff_words[i].text, len))
                return (wff_kind)wff_words[i].kind;
    return WFF_NAME;
}
/* Read the token at s into t and return where it ends. */
static inline const char *wff_scan(const char *input, const char *s, const char *limit,
                                   wff_token *t) {
    const char *before = s, *start, *text = NULL, *end;
    wff_kind k = WFF_BAD;
    size_t n, len = 0;
    while (s < limit && wff_space((unsigned char)*s))
        ++s;
    start = s;
    if (s == limit)
        k = WFF_END;
    else if (*s == '#' && limit - s > 1 && wff_digit((unsigned char)s[1])) {
        k = WFF_INDEX;
        s = wff_digits(s + 1, limit);
    } else if (*s == '`' && (end = wff_quoted_name(s, limit, &text, &len))) {
        k = WFF_NAME;
        s = end;
    } else if ((unsigned char)*s < 128 ? wff_namechar((unsigned char)*s)
                                       : wff_symbol(s, (size_t)(limit - s), &n) == WFF_BAD) {
        /* A word: digits are letters like the others, so 12 and 2x are
           names. It ends before a symbol such as λ, also without a space. */
        do {
            ++s;
        } while (s < limit && wff_namechar((unsigned char)*s) &&
                 ((unsigned char)*s < 128 || wff_symbol(s, (size_t)(limit - s), &n) == WFF_BAD));
        k = wff_word(start, (size_t)(s - start));
    } else if ((k = wff_symbol(s, (size_t)(limit - s), &n)) != WFF_BAD)
        s += n;
    else
        ++s;
    t->kind = k;
    t->text = text ? text : start;
    t->len = text ? len : (size_t)(s - start);
    t->spaced = start != before;
    t->start = (size_t)(start - input);
    t->end = (size_t)(s - input);
    return s;
}
/* Whether a name can be written as it is; otherwise it needs backticks. */
static inline int wff_bare_name(const char *text, size_t len) {
    wff_token t;
    return wff_scan(text, text, text + len, &t) == text + len && t.kind == WFF_NAME &&
           t.text == text && t.len == len;
}
/* Move to the next token. */
static inline void wff_lex(wff_parser *p) {
    p->last = (size_t)(p->s - p->input);
    p->s = wff_scan(p->input, p->s, p->limit, &p->t);
}
/* Look ahead: the kind of the token at *s, which moves past it. Start
   with *s = p->s for the token after the current one. */
static inline wff_kind wff_peek(const wff_parser *p, const char **s) {
    wff_token t;
    *s = wff_scan(p->input, *s, p->limit, &t);
    return t.kind;
}
static inline int wff_take(wff_parser *p, wff_kind k) {
    if (p->t.kind != k) return 0;
    wff_lex(p);
    return 1;
}
/* Record the first error, at the current token. Always returns 0. */
static inline int wff_error_set(wff_parser *p, wff_error_kind k, wff_kind expected) {
    if (p->error.kind == WFF_OK) {
        p->error.kind = k;
        p->error.offset = p->t.start;
        p->error.len = p->t.end - p->t.start;
        p->error.found = p->t.kind;
        p->error.expected = expected;
    }
    return 0;
}
static inline wff_node *wff_fail(wff_parser *p, wff_error_kind k, wff_kind expected) {
    wff_error_set(p, k, expected);
    return NULL;
}
static inline int wff_expect(wff_parser *p, wff_kind k) {
    return wff_take(p, k) || wff_error_set(p, WFF_ERR_EXPECTED, k);
}
/* A new node that spans the current token. */
static inline wff_node *wff_new(wff_parser *p, wff_kind k) {
    wff_node *n;
    if (p->n == p->cap) return wff_fail(p, WFF_ERR_ARENA, WFF_BAD);
    n = &p->nodes[p->n++];
    memset(n, 0, sizeof *n);
    n->kind = k;
    n->start = p->t.start;
    n->end = p->t.end;
    return n;
}
/* A node for the current name or index. */
static inline wff_node *wff_leaf(wff_parser *p) {
    wff_node *n = wff_new(p, p->t.kind);
    if (!n) return NULL;
    n->text = p->t.text;
    n->len = p->t.len;
    if (n->kind == WFF_INDEX) {
        /* #007 is #7. */
        do {
            ++n->text;
            --n->len;
        } while (n->len > 1 && *n->text == '0');
        if (wff_decimal(n, &n->index)) {
            n->text = NULL;
            n->len = 0;
        }
    }
    wff_lex(p);
    return n;
}
/* Turn a name into the index of the binder that declares it, if any. */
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

/* A type: name, (type), or type -> type, which nests to the right. */
static inline wff_node *wff_type(wff_parser *p) {
    wff_node *a, *n;
    size_t start = p->t.start;
    if (p->depth >= WFF_MAX_DEPTH) return wff_fail(p, WFF_ERR_DEPTH, WFF_BAD);
    ++p->depth;
    if (p->t.kind == WFF_NAME)
        a = wff_leaf(p);
    else if (!wff_take(p, WFF_LPAR))
        a = wff_fail(p, WFF_ERR_EXPECTED, WFF_NAME);
    else if ((a = wff_type(p)) && wff_expect(p, WFF_RPAR)) {
        a->start = start;
        a->end = p->last;
    } else
        a = NULL;
    if (a && p->t.kind == WFF_IMPL) {
        if ((n = wff_new(p, WFF_IMPL))) {
            wff_lex(p);
            n->left = a;
            n->start = a->start;
            if ((n->right = wff_type(p)))
                n->end = n->right->end;
            else
                n = NULL;
        }
        a = n;
    }
    --p->depth;
    return a;
}
/* The optional name and the optional ": type" of a binder, into n. With
   n == NULL they are only read. */
static inline int wff_binding(wff_parser *p, wff_node *n) {
    wff_node unused;
    if (!n) n = &unused;
    if (p->t.kind == WFF_NAME) {
        n->text = p->t.text;
        n->len = p->t.len;
        wff_lex(p);
    }
    return !wff_take(p, WFF_COLON) || (n->type_node = wff_type(p)) != NULL;
}
/* Look ahead: whether the names and types that follow end with a dot. */
static inline int wff_dotted(const wff_parser *p) {
    const char *s = p->s;
    wff_kind k = p->t.kind;
    while (k == WFF_NAME) {
        size_t open = 0;
        if ((k = wff_peek(p, &s)) != WFF_COLON) continue;
        do {
            while ((k = wff_peek(p, &s)) == WFF_LPAR)
                ++open;
            if (k != WFF_NAME) return 0;
            while ((k = wff_peek(p, &s)) == WFF_RPAR && open)
                --open;
        } while (k == WFF_IMPL);
        if (open) return 0;
    }
    return k == WFF_DOT;
}
/* A binder: forall x y. body makes one node for each name, and each is
   a level of nesting. With a dot the body extends as far as it can;
   without one it is a single operand, as after a negation. */
static inline wff_node *wff_bound(wff_parser *p) {
    wff_node *n = wff_new(p, p->t.kind), *b = n, *scope = p->scope;
    int dotted, depth = p->depth;
    if (!n) return NULL;
    wff_lex(p);
    if (!wff_binding(p, b)) return NULL;
    if (b->text) {
        dotted = wff_dotted(p);
        /* Without a dot, only a name with a type is another variable:
           forall x:int y:float P(x, y). */
        while (p->t.kind == WFF_NAME) {
            if (!dotted) {
                const char *s = p->s;
                if (wff_peek(p, &s) != WFF_COLON) break;
            }
            if (p->depth++ >= WFF_MAX_DEPTH) return wff_fail(p, WFF_ERR_DEPTH, WFF_BAD);
            if (!(b->left = wff_new(p, n->kind))) return NULL;
            b = b->left;
            if (!wff_binding(p, b)) return NULL;
        }
    }
    dotted = wff_take(p, WFF_DOT);
    /* Without a name and without a dot, the body has to be in parentheses
       or be another binder: an identifier there would be the name. */
    if (!b->text && !dotted && p->t.kind != WFF_LPAR && !wff_is_binder(p->t.kind))
        return wff_fail(p, WFF_ERR_EXPECTED, WFF_DOT);
    for (wff_node *a = n; a; a = a->left) {
        a->right = p->scope;
        p->scope = a;
    }
    b->left = wff_expr(p, dotted ? 0 : WFF_PREC_PREFIX);
    p->scope = scope;
    p->depth = depth;
    for (wff_node *a = n;; a = a->left) {
        a->right = NULL;
        if (b->left) a->end = b->left->end;
        if (a == b) break;
    }
    return b->left ? n : NULL;
}
static inline int wff_atom_start(wff_kind k) {
    return k == WFF_NAME || k == WFF_INDEX || k == WFF_LPAR || k == WFF_LBRACE || k == WFF_LET ||
           wff_is_binder(k);
}
static inline int wff_expr_start(wff_kind k) {
    return wff_atom_start(k) || k == WFF_NOT || k == WFF_SUB;
}
/* The CALL node of a head. Applying a call again extends it, so f(a)(b),
   f(a, b) and f a b are the same tree. */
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
/* A comma-separated list with at least one element, appended at tail.
   Returns the new tail. */
static inline wff_node **wff_list(wff_parser *p, wff_node **tail) {
    do {
        if (!(*tail = wff_sequence(p, 0))) return NULL;
        tail = &(*tail)->next;
    } while (wff_take(p, WFF_COMMA));
    return tail;
}
/* let x = value in body is the application of lambda x. body to value. */
static inline wff_node *wff_let(wff_parser *p) {
    wff_node *lambda = wff_new(p, WFF_LAMBDA), *value, *call;
    if (!lambda) return NULL;
    wff_lex(p);
    if (p->t.kind != WFF_NAME) return wff_fail(p, WFF_ERR_EXPECTED, WFF_NAME);
    if (!wff_binding(p, lambda) || !wff_expect(p, WFF_EQ) || !(value = wff_expr(p, 0)) ||
        !wff_expect(p, WFF_IN))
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
/* A name, index, binder, let, {context} or (expression), followed by
   its argument lists. An argument list after a space, as in f (a), is
   only read when spaced_call is set. */
static inline wff_node *wff_atom(wff_parser *p, int spaced_call) {
    wff_node *n, **tail = NULL;
    size_t start = p->t.start;
    int entry = p->entry;
    if (wff_is_binder(p->t.kind)) return wff_bound(p);
    if (p->t.kind == WFF_LET) return wff_let(p);
    if (!wff_atom_start(p->t.kind)) return wff_fail(p, WFF_ERR_TOKEN, WFF_BAD);
    p->entry = 0;
    if (p->t.kind == WFF_LBRACE) {
        if (!(n = wff_new(p, WFF_CONTEXT))) return NULL;
        wff_lex(p);
        if (!wff_take(p, WFF_RBRACE) && (!wff_list(p, &n->left) || !wff_expect(p, WFF_RBRACE)))
            return NULL;
        n->end = p->last;
    } else if (wff_take(p, WFF_LPAR)) {
        if (p->t.kind == WFF_RPAR) {
            if (!(n = wff_new(p, WFF_CONTEXT))) return NULL;
            wff_lex(p);
        } else if (!(n = wff_sequence(p, 1)) || !wff_expect(p, WFF_RPAR))
            return NULL;
        n->start = start;
        n->end = p->last;
    } else if (!(n = wff_term_leaf(p)))
        return NULL;
    while (p->t.kind == WFF_LPAR && (spaced_call || !p->t.spaced)) {
        wff_lex(p);
        spaced_call = 0;
        /* No arguments is no application: c() is c. */
        if (!wff_take(p, WFF_RPAR)) {
            if (!tail) {
                if (!(n = wff_call(p, n))) return NULL;
                tail = wff_arg_tail(n);
            }
            if (!(tail = wff_list(p, tail)) || !wff_expect(p, WFF_RPAR)) return NULL;
        }
        n->end = p->last;
    }
    p->entry = entry;
    return n;
}
/* In t[u / x] the slash that separates u from x is the one followed by
   a name or an index and then by the end of the entry. Any other slash
   is a division, and so is every slash inside parentheses or outside
   such an entry. Every operator around u stops at the slash that
   separates and asks about it, so the answer is kept: what follows a
   slash is read once. */
static inline int wff_target(wff_kind k) { return k == WFF_NAME || k == WFF_INDEX; }
static inline int wff_separator(wff_parser *p) {
    const char *s = p->s;
    wff_kind k;
    if (!p->entry || p->t.kind != WFF_DIV || p->t.len != 1) return 0;
    if (p->separator == p->t.start + 1) return 1;
    if (!wff_target(wff_peek(p, &s))) return 0;
    k = wff_peek(p, &s);
    if (k != WFF_COMMA && k != WFF_RBRACKET) return 0;
    p->separator = p->t.start + 1;
    return 1;
}
/* One entry of a substitution: x := u, x -> u or u / x. Its node is made
   at the := or at the slash, not before: no text makes more nodes than
   it has bytes, plus one. */
static inline wff_node *wff_substitution_binding(wff_parser *p) {
    wff_node *binding = NULL, *name = NULL, *value = NULL;
    size_t start = p->t.start;
    const char *s = p->s;
    wff_kind k = wff_target(p->t.kind) ? wff_peek(p, &s) : WFF_END;
    if (k == WFF_ASSIGN || k == WFF_IMPL) {
        if ((name = wff_term_leaf(p)) && (binding = wff_new(p, WFF_BINDING))) {
            wff_lex(p);
            p->entry = 0;
            value = wff_expr(p, 0);
            p->entry = 1;
        }
    } else if ((value = wff_expr(p, 0))) {
        if (!wff_separator(p)) return wff_fail(p, WFF_ERR_EXPECTED, WFF_ASSIGN);
        if ((binding = wff_new(p, WFF_BINDING))) {
            wff_lex(p);
            name = wff_term_leaf(p);
        }
    }
    if (!binding || !name || !value) return NULL;
    binding->left = name;
    binding->right = value;
    binding->start = start;
    binding->end = p->last;
    return binding;
}
/* The substitutions after an operand: t[x := u, y := v]. t[] is t. Each
   one wraps the previous one, which counts as nesting. */
static inline wff_node *wff_postfix(wff_parser *p, wff_node *n) {
    int entry = p->entry, depth = p->depth;
    while (n && wff_take(p, WFF_LBRACKET)) {
        wff_node *substitution, **binding;
        if (wff_take(p, WFF_RBRACKET)) {
            n->end = p->last;
            continue;
        }
        if (p->depth++ >= WFF_MAX_DEPTH) {
            n = wff_fail(p, WFF_ERR_DEPTH, WFF_BAD);
            break;
        }
        if (!(substitution = wff_new(p, WFF_SUBST))) {
            n = NULL;
            break;
        }
        substitution->left = n;
        substitution->start = n->start;
        binding = &substitution->right;
        p->entry = 1;
        do {
            if (!(*binding = wff_substitution_binding(p))) {
                n = NULL;
                break;
            }
            binding = &(*binding)->next;
        } while (wff_take(p, WFF_COMMA));
        p->entry = entry;
        if (n && wff_expect(p, WFF_RBRACKET)) {
            substitution->end = p->last;
            n = substitution;
        } else
            n = NULL;
    }
    p->depth = depth;
    return n;
}
/* An operand: a negation, a unary minus, or an atom applied to the atoms
   that follow it after a space, as in f a b. */
static inline wff_node *wff_prefix(wff_parser *p) {
    wff_kind k = p->t.kind;
    wff_node *n;
    if (k == WFF_NOT || k == WFF_SUB) {
        if (!(n = wff_new(p, k == WFF_NOT ? WFF_NOT : WFF_NEG))) return NULL;
        wff_lex(p);
        if (!(n->left = wff_expr(p, k == WFF_NOT ? WFF_PREC_PREFIX : WFF_PREC_NEG))) return NULL;
        n->end = n->left->end;
        return n;
    }
    if (!(n = wff_atom(p, 1))) return NULL;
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
/* An expression of the operators that bind at least as tightly as min. */
static inline wff_node *wff_expr(wff_parser *p, int min) {
    wff_node *a, *n;
    int prec;
    if (p->depth >= WFF_MAX_DEPTH) return wff_fail(p, WFF_ERR_DEPTH, WFF_BAD);
    ++p->depth;
    a = wff_prefix(p);
    while (a && (prec = wff_precedence(p->t.kind)) >= min && prec && !wff_separator(p)) {
        wff_kind k = p->t.kind;
        if ((n = wff_new(p, k))) {
            wff_lex(p);
            n->left = a;
            n->start = a->start;
            if ((n->right = wff_expr(p, prec + !wff_right_assoc(k))))
                n->end = n->right->end;
            else
                n = NULL;
        }
        a = n;
    }
    --p->depth;
    return a;
}
/* One side of a sequent: a CONTEXT around the expressions from first on.
   A side written as a context, like {A, B}, is that context. */
static inline wff_node *wff_context(wff_parser *p, wff_node *first, int bare_contexts) {
    wff_node *context, *last = first;
    if (first && first->kind == WFF_CONTEXT && !(bare_contexts && p->t.kind == WFF_COMMA))
        return first;
    if (!(context = wff_new(p, WFF_CONTEXT))) return NULL;
    context->left = first;
    context->end = context->start;
    if (first) {
        context->start = first->start;
        while (bare_contexts && wff_take(p, WFF_COMMA)) {
            if (!(last->next = wff_expr(p, 0))) return NULL;
            last = last->next;
        }
        context->end = last->end;
    }
    return context;
}
/* An expression or a sequent. With bare_contexts the sides of a sequent
   are comma-separated lists, as in A, B |- C; otherwise a comma ends the
   sequent, as it must inside a list of arguments. */
static inline wff_node *wff_sequence(wff_parser *p, int bare_contexts) {
    wff_node *first = NULL, *left, *sequent, *right = NULL;
    if (p->t.kind != WFF_SEQUENT && !(first = wff_expr(p, 0))) return NULL;
    if (p->t.kind != WFF_SEQUENT && !(bare_contexts && p->t.kind == WFF_COMMA)) return first;
    if (!(left = wff_context(p, first, bare_contexts)) || !(sequent = wff_new(p, WFF_SEQUENT)) ||
        !wff_expect(p, WFF_SEQUENT))
        return NULL;
    if (wff_expr_start(p->t.kind) && !(right = wff_expr(p, 0))) return NULL;
    sequent->left = left;
    if (!(sequent->right = wff_context(p, right, bare_contexts))) return NULL;
    if (p->t.kind == WFF_SEQUENT) return wff_fail(p, WFF_ERR_TOKEN, WFF_BAD);
    sequent->start = left->start;
    sequent->end = sequent->right->end;
    return sequent;
}

/* Parse the len bytes at input, which need not end with a NUL, into the
   cap nodes at arena; len + 1 nodes are always enough, for a text that
   does not parse too. *out is the root, or NULL on failure, and the
   result says what went wrong (kind WFF_OK when nothing did).
   Without end, all of the input has to be one expression or sequent. With
   end, the parser stops at the first token that cannot continue it and
   sets *end there (input + len when nothing is left, NULL on failure).
   The tree points into input and arena: keep both while it is in use. */
static inline wff_error wff_parse(const char *input, size_t len, wff_node *arena, size_t cap,
                                  wff_node **out, const char **end) {
    wff_parser p = {.input = input, .s = input, .limit = input + len, .nodes = arena, .cap = cap};
    wff_node *root;
    wff_lex(&p);
    root = wff_sequence(&p, 1);
    if (root && !end && p.t.kind != WFF_END) root = wff_fail(&p, WFF_ERR_EXPECTED, WFF_END);
    if (end) *end = root ? input + p.t.start : NULL;
    *out = root;
    return p.error;
}

#endif
