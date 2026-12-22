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

#ifndef WFFTPTP_H
#define WFFTPTP_H
#include <stddef.h>
#include <string.h>

/* Allocation-free syntax reader for annotated CNF, FOF, TFF and THF
   formulas, TSTP source/useful-info terms, and include directives.
   It deliberately uses a shared permissive expression grammar, not a
   dialect-specific grammar/type checker. No file I/O or include expansion.
   The original input and node arena must outlive the returned record. */
typedef struct {
    const char *text;
    size_t len;
} wff_tptp_slice;
typedef enum {
    WFF_TPTP_END,
    WFF_TPTP_BAD,
    WFF_TPTP_NAME,
    WFF_TPTP_VARIABLE,
    WFF_TPTP_QUOTED,
    WFF_TPTP_DISTINCT,
    WFF_TPTP_NUMBER,
    WFF_TPTP_OPERATOR,
    WFF_TPTP_CALL,
    WFF_TPTP_LIST,
    WFF_TPTP_IFF,
    WFF_TPTP_XOR,
    WFF_TPTP_IMPL,
    WFF_TPTP_REV_IMPL,
    WFF_TPTP_OR,
    WFF_TPTP_NOR,
    WFF_TPTP_AND,
    WFF_TPTP_NAND,
    WFF_TPTP_NOT,
    WFF_TPTP_EQ,
    WFF_TPTP_NE,
    WFF_TPTP_FORALL,
    WFF_TPTP_EXISTS,
    WFF_TPTP_LAMBDA,
    WFF_TPTP_PI,
    WFF_TPTP_SIGMA,
    WFF_TPTP_CHOICE,
    WFF_TPTP_DESCRIPTION,
    WFF_TPTP_APPLY,
    WFF_TPTP_ARROW,
    WFF_TPTP_PRODUCT,
    WFF_TPTP_SUM,
    WFF_TPTP_SUBTYPE,
    WFF_TPTP_COLON,
    WFF_TPTP_ASSIGN,
    WFF_TPTP_SEQUENT,
    WFF_TPTP_MINUS,
    WFF_TPTP_LPAR,
    WFF_TPTP_RPAR,
    WFF_TPTP_LBRACKET,
    WFF_TPTP_RBRACKET,
    WFF_TPTP_COMMA,
    WFF_TPTP_DOT,
    WFF_TPTP_KIND_COUNT
} wff_tptp_kind;

/* Borrowed lexeme for leaves, including quotation marks and escapes.
   CALL.left = head, CALL.right = argument list; LIST.left = elements.
   Binders: left = declaration list (variable or COLON), right = body.
   Unary NOT uses left; infix nodes use left/right. Lists use next.
   start/end are half-open offsets relative to the input of wff_tptp_read. */
typedef struct wff_tptp_node {
    wff_tptp_kind kind;
    wff_tptp_slice lexeme;
    size_t start, end;
    struct wff_tptp_node *left, *right, *next;
} wff_tptp_node;

typedef enum {
    WFF_TPTP_CNF,
    WFF_TPTP_FOF,
    WFF_TPTP_TFF,
    WFF_TPTP_THF,
    WFF_TPTP_INCLUDE
} wff_tptp_language;
typedef struct {
    wff_tptp_language language;
    wff_tptp_slice name, role, file;
    wff_tptp_node *formula, *source, *information, *selection, *role_detail;
    size_t start, end;
} wff_tptp_record;
typedef enum {
    WFF_TPTP_OK,
    WFF_TPTP_ERR_TOKEN,
    WFF_TPTP_ERR_EXPECTED,
    WFF_TPTP_ERR_ARENA,
    WFF_TPTP_ERR_DIALECT,
    WFF_TPTP_ERR_DEPTH,
    WFF_TPTP_EOF
} wff_tptp_error_kind;
typedef struct {
    wff_tptp_error_kind kind;
    size_t offset;
    wff_tptp_kind found, expected;
} wff_tptp_error;
static inline const char *wff_tptp_error_message(wff_tptp_error_kind kind) {
    switch (kind) {
    case WFF_TPTP_OK:
        return "ok";
    case WFF_TPTP_EOF:
        return "end of input";
    case WFF_TPTP_ERR_TOKEN:
        return "unexpected or invalid token";
    case WFF_TPTP_ERR_EXPECTED:
        return "missing expected token";
    case WFF_TPTP_ERR_ARENA:
        return "insufficient arena";
    case WFF_TPTP_ERR_DIALECT:
        return "unsupported dialect";
    case WFF_TPTP_ERR_DEPTH:
        return "nesting limit exceeded";
    }
    return "unknown error";
}

typedef struct {
    const char *text;
    wff_tptp_kind kind;
    int precedence, right;
} wff_tptp_op;
/* Longest match wins. Precedence here is for the shared expression parser,
   not an assertion that TPTP permits unparenthesized mixed connectives. */
static const wff_tptp_op wff_tptp_ops[] = {
    {"<=>", WFF_TPTP_IFF, 3, 0},      {"<~>", WFF_TPTP_XOR, 3, 0},
    {"=>", WFF_TPTP_IMPL, 4, 1},      {"<=", WFF_TPTP_REV_IMPL, 4, 1},
    {"|", WFF_TPTP_OR, 5, 0},         {"~|", WFF_TPTP_NOR, 5, 0},
    {"&", WFF_TPTP_AND, 6, 0},        {"~&", WFF_TPTP_NAND, 6, 0},
    {"~", WFF_TPTP_NOT, 0, 0},        {"=", WFF_TPTP_EQ, 7, 0},
    {"!=", WFF_TPTP_NE, 7, 0},        {"!", WFF_TPTP_FORALL, 0, 0},
    {"?", WFF_TPTP_EXISTS, 0, 0},     {"^", WFF_TPTP_LAMBDA, 0, 0},
    {"!>", WFF_TPTP_PI, 0, 0},        {"?*", WFF_TPTP_SIGMA, 0, 0},
    {"@+", WFF_TPTP_CHOICE, 0, 0},    {"@-", WFF_TPTP_DESCRIPTION, 0, 0},
    {"!!", WFF_TPTP_OPERATOR, 0, 0},  {"??", WFF_TPTP_OPERATOR, 0, 0},
    {"@@+", WFF_TPTP_OPERATOR, 0, 0}, {"@@-", WFF_TPTP_OPERATOR, 0, 0},
    {"@=", WFF_TPTP_OPERATOR, 0, 0},  {"@", WFF_TPTP_APPLY, 10, 0},
    {">", WFF_TPTP_ARROW, 8, 1},      {"*", WFF_TPTP_PRODUCT, 9, 0},
    {"+", WFF_TPTP_SUM, 9, 0},        {"<<", WFF_TPTP_SUBTYPE, 7, 0},
    {":", WFF_TPTP_COLON, 2, 1},      {":=", WFF_TPTP_ASSIGN, 2, 1},
    {"-->", WFF_TPTP_SEQUENT, 1, 0},  {"-", WFF_TPTP_MINUS, 0, 0},
    {"(", WFF_TPTP_LPAR, 0, 0},       {")", WFF_TPTP_RPAR, 0, 0},
    {"[", WFF_TPTP_LBRACKET, 0, 0},   {"]", WFF_TPTP_RBRACKET, 0, 0},
    {",", WFF_TPTP_COMMA, 0, 0},      {".", WFF_TPTP_DOT, 0, 0}};
static inline const char *wff_tptp_spelling(wff_tptp_kind k) {
    for (size_t i = 0; i < sizeof wff_tptp_ops / sizeof *wff_tptp_ops; ++i)
        if (wff_tptp_ops[i].kind == k && k != WFF_TPTP_OPERATOR) return wff_tptp_ops[i].text;
    return NULL;
}
static inline int wff_tptp_precedence(wff_tptp_kind k) {
    for (size_t i = 0; i < sizeof wff_tptp_ops / sizeof *wff_tptp_ops; ++i)
        if (wff_tptp_ops[i].kind == k) return wff_tptp_ops[i].precedence;
    return 0;
}
static inline int wff_tptp_right_assoc(wff_tptp_kind k) {
    for (size_t i = 0; i < sizeof wff_tptp_ops / sizeof *wff_tptp_ops; ++i)
        if (wff_tptp_ops[i].kind == k) return wff_tptp_ops[i].right;
    return 0;
}
static inline int wff_tptp_is_binder(wff_tptp_kind k) {
    return k >= WFF_TPTP_FORALL && k <= WFF_TPTP_DESCRIPTION;
}
static inline int wff_tptp_is(wff_tptp_slice s, const char *word) {
    return s.len == strlen(word) && !memcmp(s.text, word, s.len);
}
typedef struct {
    wff_tptp_kind kind;
    const char *start, *end;
} wff_tptp_token;
typedef struct {
    const char *input, *s, *limit;
    wff_tptp_token token;
    wff_tptp_node *arena;
    size_t used, cap, depth, last;
    wff_tptp_error error;
} wff_tptp_parser;

static inline int wff_tptp_digit(char c) { return c >= '0' && c <= '9'; }
static inline int wff_tptp_letter(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
static inline int wff_tptp_wordchar(char c) {
    return wff_tptp_letter(c) || wff_tptp_digit(c) || c == '_';
}
static inline int wff_tptp_space(char c) { return c && strchr(" \t\r\n\v\f", c) != NULL; }
static inline int wff_tptp_match(const char *s, const char *end, const char *word) {
    size_t n = strlen(word);
    return n <= (size_t)(end - s) && !memcmp(s, word, n);
}
static inline void wff_tptp_lex(wff_tptp_parser *p) {
    const char *s = p->s, *start, *end = p->limit;
    wff_tptp_kind k = WFF_TPTP_BAD;
    size_t best = 0;
    p->last = p->token.end ? (size_t)(p->token.end - p->input) : 0;
    for (;;) {
        while (s < end && wff_tptp_space(*s))
            ++s;
        if (s < end && *s == '%') {
            while (s < end && *s != '\n')
                ++s;
        } else if (wff_tptp_match(s, end, "/*")) {
            start = s;
            s += 2;
            while (s < end && !wff_tptp_match(s, end, "*/"))
                ++s;
            if (s == end) {
                p->token = (wff_tptp_token){WFF_TPTP_BAD, start, s};
                p->s = s;
                return;
            }
            s += 2;
        } else
            break;
    }
    start = s;
    if (s == end)
        k = WFF_TPTP_END;
    else if (*s == '\'' || *s == '"') {
        char quote = *s++;
        while (s < end && *s && *s != '\n' && *s != '\r') {
            if (*s == quote) {
                ++s;
                k = quote == '\'' ? WFF_TPTP_QUOTED : WFF_TPTP_DISTINCT;
                break;
            }
            if (*s == '\\' && s + 1 < end && s[1] && s[1] != '\n' && s[1] != '\r') ++s;
            ++s;
        }
    } else if (wff_tptp_digit(*s) ||
               ((*s == '+' || *s == '-') && s + 1 < end && wff_tptp_digit(s[1]))) {
        if (*s == '+' || *s == '-') ++s;
        do
            ++s;
        while (s < end && wff_tptp_digit(*s));
        if (end - s > 1 && *s == '/' && wff_tptp_digit(s[1])) {
            ++s;
            do
                ++s;
            while (s < end && wff_tptp_digit(*s));
        } else {
            if (end - s > 1 && *s == '.' && wff_tptp_digit(s[1])) {
                ++s;
                do
                    ++s;
                while (s < end && wff_tptp_digit(*s));
            }
            if (s < end && (*s == 'e' || *s == 'E')) {
                ++s;
                if (s < end && (*s == '+' || *s == '-')) ++s;
                if (s == end || !wff_tptp_digit(*s)) {
                    p->token = (wff_tptp_token){WFF_TPTP_BAD, start, s};
                    p->s = s;
                    return;
                }
                do
                    ++s;
                while (s < end && wff_tptp_digit(*s));
            }
        }
        k = WFF_TPTP_NUMBER;
    } else if (wff_tptp_letter(*s) || *s == '_' || *s == '$') {
        k = (*s >= 'A' && *s <= 'Z') || *s == '_' ? WFF_TPTP_VARIABLE : WFF_TPTP_NAME;
        if (*s == '$') {
            ++s;
            if (s < end && *s == '$') ++s;
            if (s == end || !wff_tptp_letter(*s)) k = WFF_TPTP_BAD;
        }
        while (s < end && wff_tptp_wordchar(*s))
            ++s;
    } else {
        for (size_t i = 0; i < sizeof wff_tptp_ops / sizeof *wff_tptp_ops; ++i) {
            size_t n = strlen(wff_tptp_ops[i].text);
            if (n > best && wff_tptp_match(s, end, wff_tptp_ops[i].text)) {
                best = n;
                k = wff_tptp_ops[i].kind;
            }
        }
        s += best ? best : 1;
    }
    p->s = s;
    p->token = (wff_tptp_token){k, start, s};
}
static inline wff_tptp_slice wff_tptp_slice_token(wff_tptp_token t) {
    return (wff_tptp_slice){t.start, (size_t)(t.end - t.start)};
}
static inline int wff_tptp_error_set(wff_tptp_parser *p, wff_tptp_error_kind e,
                                     wff_tptp_kind expected) {
    if (p->error.kind == WFF_TPTP_OK)
        p->error =
            (wff_tptp_error){e, (size_t)(p->token.start - p->input), p->token.kind, expected};
    return 0;
}
static inline int wff_tptp_take(wff_tptp_parser *p, wff_tptp_kind k) {
    if (p->token.kind != k) return 0;
    wff_tptp_lex(p);
    return 1;
}
static inline int wff_tptp_expect(wff_tptp_parser *p, wff_tptp_kind k) {
    return wff_tptp_take(p, k) || wff_tptp_error_set(p, WFF_TPTP_ERR_EXPECTED, k);
}
static inline wff_tptp_node *wff_tptp_new(wff_tptp_parser *p, wff_tptp_kind k, wff_tptp_token t) {
    if (p->used == p->cap) {
        wff_tptp_error_set(p, WFF_TPTP_ERR_ARENA, WFF_TPTP_BAD);
        return NULL;
    }
    wff_tptp_node *n = &p->arena[p->used++];
    *n = (wff_tptp_node){
        .kind = k, .start = (size_t)(t.start - p->input), .end = (size_t)(t.end - p->input)};
    return n;
}
static inline wff_tptp_node *wff_tptp_expr(wff_tptp_parser *p, int min);
static inline int wff_tptp_list(wff_tptp_parser *p, wff_tptp_node **tail, wff_tptp_kind close) {
    if (wff_tptp_take(p, close)) return 1;
    do {
        if (!(*tail = wff_tptp_expr(p, 0))) return 0;
        tail = &(*tail)->next;
    } while (wff_tptp_take(p, WFF_TPTP_COMMA));
    return wff_tptp_expect(p, close);
}
/* Parse a unitary expression and its explicit applications. */
static inline wff_tptp_node *wff_tptp_prefix(wff_tptp_parser *p) {
    wff_tptp_token t = p->token;
    wff_tptp_kind k = t.kind;
    wff_tptp_node *a, *n;
    if (k == WFF_TPTP_LPAR) {
        wff_tptp_lex(p);
        /* Connectives can themselves be THF terms, e.g. (&) @ p @ q. */
        wff_tptp_token op = p->token;
        wff_tptp_parser look = *p;
        if (wff_tptp_precedence(op.kind) || wff_tptp_is_binder(op.kind) ||
            op.kind == WFF_TPTP_NOT) {
            wff_tptp_lex(&look);
            if (look.token.kind == WFF_TPTP_RPAR) {
                if (!(a = wff_tptp_new(p, WFF_TPTP_OPERATOR, op))) return NULL;
                a->lexeme = wff_tptp_slice_token(op);
                wff_tptp_lex(p);
                goto group_end;
            }
        }
        if (!(a = wff_tptp_expr(p, 0))) return NULL;
    group_end:
        a->start = (size_t)(t.start - p->input);
        a->end = (size_t)(p->token.end - p->input);
        if (!wff_tptp_expect(p, WFF_TPTP_RPAR)) return NULL;
    } else if (k == WFF_TPTP_LBRACKET) {
        if (!(a = wff_tptp_new(p, WFF_TPTP_LIST, t))) return NULL;
        wff_tptp_lex(p);
        if (!wff_tptp_list(p, &a->left, WFF_TPTP_RBRACKET)) return NULL;
        a->end = p->last;
    } else if (wff_tptp_is_binder(k)) {
        if (!(a = wff_tptp_new(p, k, t))) return NULL;
        wff_tptp_lex(p);
        if (!wff_tptp_expect(p, WFF_TPTP_LBRACKET) ||
            !wff_tptp_list(p, &a->left, WFF_TPTP_RBRACKET) || !wff_tptp_expect(p, WFF_TPTP_COLON))
            return NULL;
        if (!a->left) {
            wff_tptp_error_set(p, WFF_TPTP_ERR_EXPECTED, WFF_TPTP_VARIABLE);
            return NULL;
        }
        for (n = a->left; n; n = n->next)
            if (n->kind != WFF_TPTP_VARIABLE &&
                !(n->kind == WFF_TPTP_COLON && n->left->kind == WFF_TPTP_VARIABLE)) {
                wff_tptp_error_set(p, WFF_TPTP_ERR_EXPECTED, WFF_TPTP_VARIABLE);
                return NULL;
            }
        /* TPTP quantifiers bind a unitary formula, not a greedy dotted body. */
        if (!(a->right = wff_tptp_expr(p, 7))) return NULL;
        a->end = a->right->end;
        return a;
    } else if (k == WFF_TPTP_NOT) {
        if (!(a = wff_tptp_new(p, k, t))) return NULL;
        wff_tptp_lex(p);
        if (!(a->left = wff_tptp_expr(p, 7))) return NULL;
        a->end = a->left->end;
        return a;
    } else if (k == WFF_TPTP_NAME || k == WFF_TPTP_VARIABLE || k == WFF_TPTP_QUOTED ||
               k == WFF_TPTP_DISTINCT || k == WFF_TPTP_NUMBER || k == WFF_TPTP_OPERATOR) {
        if (!(a = wff_tptp_new(p, k, t))) return NULL;
        a->lexeme = wff_tptp_slice_token(t);
        wff_tptp_lex(p);
    } else {
        wff_tptp_error_set(p, WFF_TPTP_ERR_TOKEN, WFF_TPTP_BAD);
        return NULL;
    }
    while (p->token.kind == WFF_TPTP_LPAR) {
        if (!(n = wff_tptp_new(p, WFF_TPTP_CALL, p->token))) return NULL;
        n->left = a;
        n->start = a->start;
        wff_tptp_lex(p);
        if (!wff_tptp_list(p, &n->right, WFF_TPTP_RPAR)) return NULL;
        n->end = p->last;
        a = n;
    }
    return a;
}
static inline wff_tptp_node *wff_tptp_expr(wff_tptp_parser *p, int min) {
    wff_tptp_node *a, *n;
    int prec;
    if (p->depth >= 512) {
        wff_tptp_error_set(p, WFF_TPTP_ERR_DEPTH, WFF_TPTP_BAD);
        return NULL;
    }
    ++p->depth;
    a = wff_tptp_prefix(p);
    while (a && (prec = wff_tptp_precedence(p->token.kind)) && prec >= min) {
        wff_tptp_token t = p->token;
        if (!(n = wff_tptp_new(p, t.kind, t))) {
            a = NULL;
            break;
        }
        wff_tptp_lex(p);
        n->left = a;
        n->start = a->start;
        if (!(n->right = wff_tptp_expr(p, prec + !wff_tptp_right_assoc(t.kind)))) {
            a = NULL;
            break;
        }
        n->end = n->right->end;
        a = n;
    }
    --p->depth;
    return a;
}
static inline int wff_tptp_label(wff_tptp_parser *p, wff_tptp_slice *out) {
    if (p->token.kind != WFF_TPTP_NAME && p->token.kind != WFF_TPTP_QUOTED &&
        p->token.kind != WFF_TPTP_NUMBER)
        return wff_tptp_error_set(p, WFF_TPTP_ERR_EXPECTED, WFF_TPTP_NAME);
    *out = wff_tptp_slice_token(p->token);
    wff_tptp_lex(p);
    return 1;
}
/* Parse an unannotated formula, term or type expression.
   If end is supplied, return the first unconsumed token; otherwise
   require the entire input. The output node is NULL on failure. */
static inline wff_tptp_error wff_tptp_parse(const char *input, size_t len, wff_tptp_node *arena,
                                            size_t cap, wff_tptp_node **out, const char **end) {
    wff_tptp_parser p = {
        .input = input, .s = input, .limit = input + len, .arena = arena, .cap = cap};
    wff_tptp_lex(&p);
    wff_tptp_node *n = wff_tptp_expr(&p, 0);
    if (n && !end && p.token.kind != WFF_TPTP_END) {
        wff_tptp_error_set(&p, WFF_TPTP_ERR_EXPECTED, WFF_TPTP_END);
        n = NULL;
    }
    if (end) *end = n ? p.token.start : NULL;
    *out = n;
    return p.error;
}
/* Parse one annotated record. The returned diagnostic distinguishes success, EOF and errors.
   if end is supplied it advances past the terminating dot (NULL on error).
   Reuse the arena after consuming the record, or retain it to keep the AST.
   len+1 nodes is a conservative capacity. Source/selection trees and
   formula occupy the same arena. The input need not be NUL-terminated. */
static inline wff_tptp_error wff_tptp_read(const char *input, size_t len, wff_tptp_node *arena,
                                           size_t cap, wff_tptp_record *out, const char **end) {
    wff_tptp_parser p = {
        .input = input, .s = input, .limit = input + len, .arena = arena, .cap = cap};
    wff_tptp_record r = {0};
    wff_tptp_slice dialect;
    if (end) *end = NULL;
    wff_tptp_lex(&p);
    if (p.token.kind == WFF_TPTP_END) {
        if (end) *end = p.s;
        return (wff_tptp_error){.kind = WFF_TPTP_EOF};
    }
    r.start = (size_t)(p.token.start - input);
    if (!wff_tptp_label(&p, &dialect)) goto fail;
    if (wff_tptp_is(dialect, "cnf"))
        r.language = WFF_TPTP_CNF;
    else if (wff_tptp_is(dialect, "fof"))
        r.language = WFF_TPTP_FOF;
    else if (wff_tptp_is(dialect, "tff"))
        r.language = WFF_TPTP_TFF;
    else if (wff_tptp_is(dialect, "thf"))
        r.language = WFF_TPTP_THF;
    else if (wff_tptp_is(dialect, "include"))
        r.language = WFF_TPTP_INCLUDE;
    else {
        wff_tptp_error_set(&p, WFF_TPTP_ERR_DIALECT, WFF_TPTP_NAME);
        p.error.offset = r.start;
        goto fail;
    }
    if (!wff_tptp_expect(&p, WFF_TPTP_LPAR)) goto fail;
    if (r.language == WFF_TPTP_INCLUDE) {
        if (p.token.kind != WFF_TPTP_QUOTED) {
            wff_tptp_error_set(&p, WFF_TPTP_ERR_EXPECTED, WFF_TPTP_QUOTED);
            goto fail;
        }
        r.file = wff_tptp_slice_token(p.token);
        wff_tptp_lex(&p);
        if (wff_tptp_take(&p, WFF_TPTP_COMMA)) {
            if (!(r.selection = wff_tptp_expr(&p, 0))) goto fail;
            if (r.selection->kind != WFF_TPTP_LIST) {
                wff_tptp_error_set(&p, WFF_TPTP_ERR_EXPECTED, WFF_TPTP_LBRACKET);
                goto fail;
            }
        }
    } else {
        if (!wff_tptp_label(&p, &r.name) || !wff_tptp_expect(&p, WFF_TPTP_COMMA)) goto fail;
        if (p.token.kind != WFF_TPTP_NAME) {
            wff_tptp_error_set(&p, WFF_TPTP_ERR_EXPECTED, WFF_TPTP_NAME);
            goto fail;
        }
        r.role = wff_tptp_slice_token(p.token);
        wff_tptp_lex(&p);
        if (wff_tptp_take(&p, WFF_TPTP_MINUS) && !(r.role_detail = wff_tptp_expr(&p, 0))) goto fail;
        if (!wff_tptp_expect(&p, WFF_TPTP_COMMA) || !(r.formula = wff_tptp_expr(&p, 0))) goto fail;
        if (wff_tptp_take(&p, WFF_TPTP_COMMA)) {
            if (!(r.source = wff_tptp_expr(&p, 0))) goto fail;
            if (wff_tptp_take(&p, WFF_TPTP_COMMA) && !(r.information = wff_tptp_expr(&p, 0)))
                goto fail;
        }
    }
    if (!wff_tptp_expect(&p, WFF_TPTP_RPAR)) goto fail;
    if (p.token.kind != WFF_TPTP_DOT) {
        wff_tptp_error_set(&p, WFF_TPTP_ERR_EXPECTED, WFF_TPTP_DOT);
        goto fail;
    }
    r.end = (size_t)(p.token.end - input);
    *out = r;
    if (end) *end = input + r.end;
fail:
    return p.error;
}

#endif
