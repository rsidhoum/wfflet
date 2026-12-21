/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Wfflet contributors
 */
#ifndef WFFPROOF_H
#define WFFPROOF_H

#include "wfflet.h"

/* EPIC/Wfflet proof syntax. No allocation, I/O or verification.
   A record contains borrowed slices; formula and argument ASTs may be
   parsed separately into caller-owned Wfflet arenas. */
typedef struct { const char *text; size_t len; } wffproof_slice;
typedef enum { WFFPROOF_LET, WFFPROOF_STEP } wffproof_kind;
typedef struct {
    wffproof_kind kind;
    size_t id, start, end;
    wffproof_slice name, formula, rule, args, annotation;
} wffproof_record;
typedef struct { size_t offset; const char *message; } wffproof_error;

static inline int wffproof_space(char c) {
    return c && strchr(" \t\r\n\v\f", c) != NULL;
}
static inline wffproof_slice wffproof_trim(const char *a, const char *b) {
    while (a < b && wffproof_space(*a)) ++a;
    while (b > a && wffproof_space(b[-1])) --b;
    return (wffproof_slice){a, (size_t)(b-a)};
}
static inline int wffproof_is(wffproof_slice s, const char *word) {
    return s.len == strlen(word) && !memcmp(s.text, word, s.len);
}
/* Optional in-place preprocessing for comments within a statement.
   '%' introduces a comment in proof files (spell modulo "mod").
   Newlines and offsets are retained. The input must be mutable. */
static inline void wffproof_strip_comments(char *input, size_t len) {
    int comment = 0;
    for (size_t i = 0; i < len; ++i) {
        if (input[i] == '\n') comment = 0;
        else if (input[i] == '%' || comment) { comment = 1; input[i] = ' '; }
    }
}
static inline int wffproof_fail(wffproof_error *e, size_t off, const char *msg) {
    if (e) *e = (wffproof_error){off, msg};
    return -1;
}
/* Read one semicolon-terminated record, including multiline expressions.
   Return 1 on success, 0 at EOF/comments only, -1 on malformed syntax.
   *end points after the semicolon (or at EOF); NULL on failure.
   Leading % comments are skipped. Strip comments inside records first. */
static inline int wffproof_read(const char *input, size_t len, wffproof_record *out,
                                const char **end, wffproof_error *error) {
    const char *s = input, *limit = input+len, *stop, *p, *q;
    wffproof_record r = {0};
    wffproof_slice head;
    if (end) *end = NULL;
    if (error) *error = (wffproof_error){0, NULL};
    for (;;) {
        while (s < limit && wffproof_space(*s)) ++s;
        if (s == limit || *s != '%') break;
        while (s < limit && *s != '\n') ++s;
    }
    if (s == limit) { if (end) *end = s; return 0; }
    r.start = (size_t)(s-input);
    stop = memchr(s, ';', (size_t)(limit-s));
    if (!stop) return wffproof_fail(error, len, "expected ';'");
    if (memchr(s, 0, (size_t)(stop-s)))
        return wffproof_fail(error, r.start, "unexpected NUL");
    if (stop-s >= 4 && !memcmp(s,"let",3) && wffproof_space(s[3])) {
        p = memchr(s+3, '=', (size_t)(stop-s-3));
        if (!p) return wffproof_fail(error, r.start, "expected '='");
        r.kind = WFFPROOF_LET;
        r.name = wffproof_trim(s+3,p);
        r.formula = wffproof_trim(p+1,stop);
        if (!r.name.len || !r.formula.len)
            return wffproof_fail(error, r.start, "expected name and expression");
    } else {
        p = memchr(s, ':', (size_t)(stop-s));
        if (!p) return wffproof_fail(error, r.start, "expected step number and ':'");
        head = wffproof_trim(s,p);
        for (size_t i=0; i<head.len; ++i) {
            unsigned d = (unsigned)(head.text[i]-'0');
            if (d>9 || r.id>((size_t)-1-d)/10)
                return wffproof_fail(error, (size_t)(head.text-input)+i, "invalid step number");
            r.id = r.id*10+d;
        }
        if (!r.id) return wffproof_fail(error, r.start, "expected positive step number");
        q = memchr(p+1, '@', (size_t)(stop-p-1));
        if (!q) return wffproof_fail(error, (size_t)(p-input), "expected '@'");
        r.kind = WFFPROOF_STEP;
        r.formula = wffproof_trim(p+1,q);
        r.annotation = wffproof_trim(q+1,stop);
        p = memchr(r.annotation.text, '(', r.annotation.len);
        if (!p || !r.annotation.len || r.annotation.text[r.annotation.len-1]!=')')
            return wffproof_fail(error, (size_t)(q-input), "expected rule(arguments)");
        r.rule = wffproof_trim(r.annotation.text,p);
        const char *last=r.annotation.text+r.annotation.len-1;
        size_t depth=1;
        for (const char *v=p+1; v<last; ++v) {
            if (*v=='(') ++depth;
            else if (*v==')' && !--depth)
                return wffproof_fail(error,(size_t)(v-input),"unexpected ')' in annotation");
        }
        if (depth!=1) return wffproof_fail(error,(size_t)(last-input),"unbalanced annotation");
        r.args = wffproof_trim(p+1,last);
        if (!r.formula.len || !r.rule.len)
            return wffproof_fail(error, r.start, "expected formula and rule name");
        for (size_t i=0; i<r.rule.len; ++i) {
            unsigned char c=(unsigned char)r.rule.text[i];
            if (!(wff_letter(c) || c=='_' || (i && wff_digit(c))))
                return wffproof_fail(error,(size_t)(r.rule.text-input)+i,"invalid rule name");
        }
    }
    r.end = (size_t)(stop+1-input);
    *out = r;
    if (end) *end = stop+1;
    return 1;
}
/* Parse a record's formula or definition name. No sequents in a proof step. */
static inline wff_node *wffproof_expr(wffproof_slice s, wff_node *arena, size_t cap,
                                     wff_error *error) {
    wff_node *n = wff_parse(s.text,s.len,arena,cap,NULL,error);
    if (n && n->kind == WFF_SEQUENT) {
        if (error) *error = (wff_error){WFF_ERR_TOKEN,n->start,WFF_SEQUENT,WFF_BAD};
        return NULL;
    }
    return n;
}
/* Parse rule arguments as a linked list; source offsets are relative to args.
   Empty arguments return NULL with WFF_OK. Input labels are opaque slices:
   callers need not parse them as Wfflet expressions. */
static inline wff_node *wffproof_arguments(wffproof_slice s,wff_node *arena,size_t cap,
                                          wff_error *error) {
    wff_parser p = {.input=s.text,.s=s.text,.limit=s.text+s.len,.nodes=arena,.cap=cap};
    wff_node *root = NULL;
    wff_lex(&p);
    if (p.t.kind != WFF_END && (!wff_list(&p,&root) || !wff_expect(&p,WFF_END))) root=NULL;
    if (error) *error = p.error;
    return root;
}

#endif
