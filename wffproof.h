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

#ifndef WFF_PROOF_H
#define WFF_PROOF_H

#include "wfflet.h"

/* Wfflet proof syntax. No allocation, I/O or verification.
   A record contains borrowed slices; formula and argument ASTs may be
   parsed separately into caller-owned Wfflet arenas. */
typedef struct {
    const char *text;
    size_t len;
} wff_proof_slice;
typedef enum { WFF_PROOF_LET, WFF_PROOF_STEP } wff_proof_kind;
typedef struct {
    wff_proof_kind kind;
    size_t id, start, end;
    wff_proof_slice name, formula, rule, args, annotation;
} wff_proof_record;
typedef enum { WFF_PROOF_OK, WFF_PROOF_EOF, WFF_PROOF_ERR_SYNTAX } wff_proof_error_kind;
typedef struct {
    wff_proof_error_kind kind;
    size_t offset;
    const char *message;
} wff_proof_error;

static inline int wff_proof_space(char c) { return c && strchr(" \t\r\n\v\f", c) != NULL; }
static inline wff_proof_slice wff_proof_trim(const char *a, const char *b) {
    while (a < b && wff_proof_space(*a))
        ++a;
    while (b > a && wff_proof_space(b[-1]))
        --b;
    return (wff_proof_slice){a, (size_t)(b - a)};
}
static inline int wff_proof_is(wff_proof_slice s, const char *word) {
    return s.len == strlen(word) && !memcmp(s.text, word, s.len);
}
/* Optional in-place preprocessing for comments within a statement.
   '%' introduces a comment in proof files.
   Newlines and offsets are retained. The input must be mutable. */
static inline void wff_proof_strip_comments(char *input, size_t len) {
    int comment = 0;
    for (size_t i = 0; i < len; ++i) {
        if (input[i] == '\n')
            comment = 0;
        else if (input[i] == '%' || comment) {
            comment = 1;
            input[i] = ' ';
        }
    }
}
static inline wff_proof_error wff_proof_fail(size_t off, const char *msg) {
    return (wff_proof_error){WFF_PROOF_ERR_SYNTAX, off, msg};
}
/* Read one semicolon-terminated record, including multiline expressions.
   The returned kind distinguishes WFF_PROOF_OK, WFF_PROOF_EOF and errors.
   *end points after the semicolon (or at EOF); NULL on failure.
   Leading % comments are skipped. Strip comments inside records first. */
static inline wff_proof_error wff_proof_read(const char *input, size_t len, wff_proof_record *out,
                                             const char **end) {
    const char *s = input, *limit = input + len, *stop, *p, *q;
    wff_proof_record r = {0};
    wff_proof_slice head;
    if (end) *end = NULL;
    for (;;) {
        while (s < limit && wff_proof_space(*s))
            ++s;
        if (s == limit || *s != '%') break;
        while (s < limit && *s != '\n')
            ++s;
    }
    if (s == limit) {
        if (end) *end = s;
        return (wff_proof_error){.kind = WFF_PROOF_EOF};
    }
    r.start = (size_t)(s - input);
    stop = memchr(s, ';', (size_t)(limit - s));
    if (!stop) return wff_proof_fail(len, "expected ';'");
    if (memchr(s, 0, (size_t)(stop - s))) return wff_proof_fail(r.start, "unexpected NUL");
    if (stop - s >= 4 && !memcmp(s, "let", 3) && wff_proof_space(s[3])) {
        p = memchr(s + 3, '=', (size_t)(stop - s - 3));
        if (!p) return wff_proof_fail(r.start, "expected '='");
        r.kind = WFF_PROOF_LET;
        r.name = wff_proof_trim(s + 3, p);
        r.formula = wff_proof_trim(p + 1, stop);
        if (!r.name.len || !r.formula.len)
            return wff_proof_fail(r.start, "expected name and expression");
    } else {
        p = memchr(s, ':', (size_t)(stop - s));
        if (!p) return wff_proof_fail(r.start, "expected step number and ':'");
        head = wff_proof_trim(s, p);
        for (size_t i = 0; i < head.len; ++i) {
            unsigned d = (unsigned)(head.text[i] - '0');
            if (d > 9 || r.id > ((size_t)-1 - d) / 10)
                return wff_proof_fail((size_t)(head.text - input) + i, "invalid step number");
            r.id = r.id * 10 + d;
        }
        if (!r.id) return wff_proof_fail(r.start, "expected positive step number");
        q = memchr(p + 1, '@', (size_t)(stop - p - 1));
        if (!q) return wff_proof_fail((size_t)(p - input), "expected '@'");
        r.kind = WFF_PROOF_STEP;
        r.formula = wff_proof_trim(p + 1, q);
        r.annotation = wff_proof_trim(q + 1, stop);
        p = memchr(r.annotation.text, '(', r.annotation.len);
        if (!p || !r.annotation.len || r.annotation.text[r.annotation.len - 1] != ')')
            return wff_proof_fail((size_t)(q - input), "expected rule(arguments)");
        r.rule = wff_proof_trim(r.annotation.text, p);
        const char *last = r.annotation.text + r.annotation.len - 1;
        size_t depth = 1;
        for (const char *v = p + 1; v < last; ++v) {
            if (*v == '(')
                ++depth;
            else if (*v == ')' && !--depth)
                return wff_proof_fail((size_t)(v - input), "unexpected ')' in annotation");
        }
        if (depth != 1) return wff_proof_fail((size_t)(last - input), "unbalanced annotation");
        r.args = wff_proof_trim(p + 1, last);
        if (!r.formula.len || !r.rule.len)
            return wff_proof_fail(r.start, "expected formula and rule name");
        for (size_t i = 0; i < r.rule.len; ++i) {
            unsigned char c = (unsigned char)r.rule.text[i];
            if (!(wff_letter(c) || c == '_' || (i && wff_digit(c))))
                return wff_proof_fail((size_t)(r.rule.text - input) + i, "invalid rule name");
        }
    }
    r.end = (size_t)(stop + 1 - input);
    *out = r;
    if (end) *end = stop + 1;
    return (wff_proof_error){.kind = WFF_PROOF_OK};
}
/* Parse a record's expression (formula, term, sequent, or definition name).
   The proof checker determines which expressions its calculus permits. */
static inline wff_error wff_proof_expr(wff_proof_slice s, wff_node *arena, size_t cap,
                                       wff_node **out) {
    return wff_parse(s.text, s.len, arena, cap, out, NULL);
}
/* Parse rule arguments as a linked list; source offsets are relative to args.
   Empty arguments set the output to NULL with WFF_OK. Input labels are opaque slices:
   callers need not parse them as Wfflet expressions. */
static inline wff_error wff_proof_arguments(wff_proof_slice s, wff_node *arena, size_t cap,
                                            wff_node **out) {
    wff_parser p = {
        .input = s.text, .s = s.text, .limit = s.text + s.len, .nodes = arena, .cap = cap};
    wff_node *root = NULL;
    wff_lex(&p);
    if (p.t.kind != WFF_END && (!wff_list(&p, &root) || !wff_expect(&p, WFF_END))) root = NULL;
    *out = root;
    return p.error;
}

#endif
