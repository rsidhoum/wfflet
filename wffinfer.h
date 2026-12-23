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

#ifndef WFF_INFER_H
#define WFF_INFER_H

#include "wfflet.h"

/* Inference script syntax. Brackets below mean optional, and braces mean
   repetition in this description. They are not literal block delimiters.

   import "path";
   axiom name [lambda parameter ...]. { sequent; } --- sequent;
   lemma name [lambda parameter ...]. { sequent; } --- sequent;
   name [(argument, ...)];

   A parameter is a name with an optional Wfflet type annotation.
   Applications after a lemma are separate instructions. The reader does
   not resolve imports, check rules, assign types, or track open goals. */
typedef enum { WFF_INFER_IMPORT, WFF_INFER_AXIOM, WFF_INFER_LEMMA, WFF_INFER_APPLY } wff_infer_kind;

typedef struct {
    wff_infer_kind kind;
    const char *name; /* Borrowed rule name or import path */
    size_t name_len, start, end;
    wff_node *parameters; /* List of names with optional type_node */
    wff_node *premises;   /* Sequents in declaration order, scoped by parameters */
    wff_node *conclusion;
    wff_node *arguments; /* List of Wfflet expressions */
} wff_infer_record;

typedef enum {
    WFF_INFER_OK,
    WFF_INFER_EOF,
    WFF_INFER_ERR_SYNTAX,
    WFF_INFER_ERR_RECORD_CAPACITY
} wff_infer_error_kind;
typedef struct {
    wff_infer_error_kind kind;
    size_t offset;
    const char *message;
    wff_error syntax;
} wff_infer_error;

static inline int wff_infer_at(const wff_parser *p, const char *text) {
    size_t len = strlen(text);
    return len <= (size_t)(p->limit - p->t.text) && !memcmp(p->t.text, text, len);
}

static inline int wff_infer_word(const wff_parser *p, const char *word) {
    return p->t.kind == WFF_NAME && p->t.len == strlen(word) && wff_infer_at(p, word);
}

static inline int wff_infer_take(wff_parser *p, const char *text) {
    if (!wff_infer_at(p, text)) return 0;
    p->s = p->t.text + strlen(text);
    wff_lex(p);
    return 1;
}

static inline int wff_infer_name(wff_parser *p, wff_infer_record *record) {
    if (p->t.kind != WFF_NAME || wff_infer_word(p, "import") || wff_infer_word(p, "axiom") ||
        wff_infer_word(p, "lemma"))
        return 0;
    record->name = p->t.text;
    record->name_len = p->t.len;
    wff_lex(p);
    return 1;
}

static inline const char *wff_infer_import(wff_parser *p, wff_infer_record *record) {
    const char *start, *end;
    if (!wff_infer_at(p, "\"")) return "expected quoted import path";
    start = end = p->t.text + 1;
    while (end < p->limit && *end && *end != '"' && *end != '\r' && *end != '\n')
        ++end;
    if (end == start || end == p->limit || *end != '"')
        return "expected nonempty quoted import path";
    record->name = start;
    record->name_len = (size_t)(end - start);
    p->s = end + 1;
    wff_lex(p);
    return wff_infer_take(p, ";") ? NULL : "expected ';' after import";
}

static inline wff_node *wff_infer_sequent(wff_parser *p) {
    wff_node *n = wff_sequence(p, 1);
    return n && n->kind == WFF_SEQUENT ? n : NULL;
}

static inline const char *wff_infer_rule_body(wff_parser *p, wff_infer_record *record) {
    wff_node **tail = &record->premises;
    while (!wff_infer_take(p, "---")) {
        if (!(*tail = wff_infer_sequent(p))) return "expected sequent premise or '---'";
        if (!wff_infer_take(p, ";")) return "expected ';' after premise";
        tail = &(*tail)->next;
    }
    if (!(record->conclusion = wff_infer_sequent(p))) return "expected sequent conclusion";
    return wff_infer_take(p, ";") ? NULL : "expected ';' after rule conclusion";
}

static inline const char *wff_infer_rule(wff_parser *p, wff_infer_record *record) {
    wff_node **tail = &record->parameters;
    if (!wff_infer_name(p, record)) return "expected rule name";
    if (wff_take(p, WFF_LAMBDA)) {
        do {
            if (p->t.kind != WFF_NAME) return "expected parameter name";
            if (!(*tail = wff_new(p, WFF_NAME)) || !wff_binding(p, *tail))
                return "invalid parameter";
            (*tail)->end = p->last;
            tail = &(*tail)->next;
        } while (p->t.kind == WFF_NAME);
    }
    if (!wff_expect(p, WFF_DOT)) return "expected '.' after rule header";
    wff_node *scope = p->scope;
    for (wff_node *param = record->parameters; param; param = param->next) {
        param->right = p->scope;
        p->scope = param;
    }
    const char *message = wff_infer_rule_body(p, record);
    p->scope = scope;
    for (wff_node *param = record->parameters; param; param = param->next)
        param->right = NULL;
    return message;
}

/* Consume one record from a parser positioned at its first token. */
static inline wff_infer_error wff_infer_instruction(wff_parser *p, wff_infer_record *out) {
    wff_infer_record record = {0};
    const char *message = NULL;
    record.start = (size_t)(p->t.text - p->input);
    if (wff_infer_word(p, "import")) {
        record.kind = WFF_INFER_IMPORT;
        wff_lex(p);
        message = wff_infer_import(p, &record);
    } else if (wff_infer_word(p, "axiom") || wff_infer_word(p, "lemma")) {
        record.kind = wff_infer_word(p, "axiom") ? WFF_INFER_AXIOM : WFF_INFER_LEMMA;
        wff_lex(p);
        message = wff_infer_rule(p, &record);
    } else {
        record.kind = WFF_INFER_APPLY;
        if (!wff_infer_name(p, &record))
            message = "expected instruction or rule name";
        else if (wff_take(p, WFF_LPAR) && !wff_take(p, WFF_RPAR) &&
                 (!wff_list(p, &record.arguments) || !wff_expect(p, WFF_RPAR)))
            message = "invalid rule arguments";
        else if (!wff_infer_take(p, ";"))
            message = "expected ';' after rule application";
    }
    if (message) {
        size_t offset = p->error.kind == WFF_OK ? (size_t)(p->t.text - p->input) : p->error.offset;
        return (wff_infer_error){WFF_INFER_ERR_SYNTAX, offset, message, p->error};
    }
    record.end = p->last;
    *out = record;
    return (wff_infer_error){.kind = WFF_INFER_OK};
}

/* Read one instruction. On success end points just after the instruction.
   At EOF it points to input+len, and on error it is NULL. All offsets are
   relative to input. Keep input and arena alive while the record is in use. */
static inline wff_infer_error wff_infer_read_instruction(const char *input, size_t len,
                                                         wff_node *arena, size_t cap,
                                                         wff_infer_record *out, const char **end) {
    wff_parser p = {.input = input, .s = input, .limit = input + len, .nodes = arena, .cap = cap};
    wff_lex(&p);
    if (p.t.kind == WFF_END) {
        if (end) *end = p.limit;
        return (wff_infer_error){.kind = WFF_INFER_EOF};
    }
    wff_infer_error error = wff_infer_instruction(&p, out);
    if (end) *end = error.kind == WFF_INFER_OK ? input + out->end : NULL;
    return error;
}

/* Parse a complete file already in memory. All AST nodes share the arena,
   and record, node and error offsets are relative to the file. On success
   count receives the number of records, including zero for an empty file.
   On failure count is zero. Keep input, arena and records alive while in use. */
static inline wff_infer_error wff_infer_read_file(const char *input, size_t len, wff_node *arena,
                                                  size_t cap, wff_infer_record *records,
                                                  size_t record_cap, size_t *count) {
    wff_parser p = {.input = input, .s = input, .limit = input + len, .nodes = arena, .cap = cap};
    size_t n = 0;
    *count = 0;
    wff_lex(&p);
    while (p.t.kind != WFF_END) {
        if (n == record_cap)
            return (wff_infer_error){.kind = WFF_INFER_ERR_RECORD_CAPACITY,
                                     .offset = (size_t)(p.t.text - input),
                                     .message = "insufficient record storage"};
        wff_infer_error error = wff_infer_instruction(&p, &records[n]);
        if (error.kind != WFF_INFER_OK) return error;
        ++n;
    }
    *count = n;
    return (wff_infer_error){.kind = WFF_INFER_OK};
}

#endif
