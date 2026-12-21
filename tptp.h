/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Wfflet contributors
 */
#ifndef TPTP_H
#define TPTP_H
#include <stddef.h>
#include <string.h>

/* Allocation-free syntax reader for annotated CNF, FOF, TFF and THF
   formulas, TSTP source/useful-info terms, and include directives.
   It deliberately uses a shared permissive expression grammar, not a
   dialect-specific grammar/type checker. No file I/O or include expansion.
   The original input and node arena must outlive the returned record. */
typedef struct { const char *text; size_t len; } tptp_slice;
typedef enum {
    TPTP_END, TPTP_BAD, TPTP_NAME, TPTP_VARIABLE, TPTP_QUOTED, TPTP_DISTINCT,
    TPTP_NUMBER, TPTP_OPERATOR, TPTP_CALL, TPTP_LIST,
    TPTP_IFF, TPTP_XOR, TPTP_IMPL, TPTP_REV_IMPL, TPTP_OR, TPTP_NOR,
    TPTP_AND, TPTP_NAND, TPTP_NOT, TPTP_EQ, TPTP_NE,
    TPTP_FORALL, TPTP_EXISTS, TPTP_LAMBDA, TPTP_PI, TPTP_SIGMA,
    TPTP_CHOICE, TPTP_DESCRIPTION, TPTP_APPLY, TPTP_ARROW, TPTP_PRODUCT,
    TPTP_SUM, TPTP_SUBTYPE, TPTP_COLON, TPTP_ASSIGN, TPTP_SEQUENT, TPTP_MINUS,
    TPTP_LPAR, TPTP_RPAR, TPTP_LBRACKET, TPTP_RBRACKET, TPTP_COMMA, TPTP_DOT,
    TPTP_KIND_COUNT
} tptp_kind;

/* Borrowed lexeme for leaves, including quotation marks and escapes.
   CALL.left = head, CALL.right = argument list; LIST.left = elements.
   Binders: left = declaration list (variable or COLON), right = body.
   Unary NOT uses left; infix nodes use left/right. Lists use next.
   start/end are half-open offsets relative to the input of tptp_read. */
typedef struct tptp_node {
    tptp_kind kind;
    tptp_slice lexeme;
    size_t start, end;
    struct tptp_node *left, *right, *next;
} tptp_node;

typedef enum { TPTP_CNF, TPTP_FOF, TPTP_TFF, TPTP_THF, TPTP_INCLUDE } tptp_language;
typedef struct {
    tptp_language language;
    tptp_slice name, role, file;
    tptp_node *formula, *source, *information, *selection, *role_detail;
    size_t start, end;
} tptp_record;
typedef enum { TPTP_OK, TPTP_ERR_TOKEN, TPTP_ERR_EXPECTED, TPTP_ERR_ARENA,
               TPTP_ERR_DIALECT, TPTP_ERR_DEPTH } tptp_error_kind;
typedef struct { tptp_error_kind kind; size_t offset; tptp_kind found, expected; } tptp_error;
static inline const char *tptp_error_message(tptp_error_kind kind) {
    switch (kind) {
    case TPTP_OK: return "ok";
    case TPTP_ERR_TOKEN: return "unexpected or invalid token";
    case TPTP_ERR_EXPECTED: return "missing expected token";
    case TPTP_ERR_ARENA: return "insufficient arena";
    case TPTP_ERR_DIALECT: return "unsupported dialect";
    case TPTP_ERR_DEPTH: return "nesting limit exceeded";
    }
    return "unknown error";
}

typedef struct { const char *text; tptp_kind kind; int precedence, right; } tptp_op;
/* Longest match wins. Precedence here is for the shared expression parser,
   not an assertion that TPTP permits unparenthesized mixed connectives. */
static const tptp_op tptp_ops[] = {
    {"<=>",TPTP_IFF,3,0},{"<~>",TPTP_XOR,3,0},{"=>",TPTP_IMPL,4,1},
    {"<=",TPTP_REV_IMPL,4,1},{"|",TPTP_OR,5,0},{"~|",TPTP_NOR,5,0},
    {"&",TPTP_AND,6,0},{"~&",TPTP_NAND,6,0},{"~",TPTP_NOT,0,0},
    {"=",TPTP_EQ,7,0},{"!=",TPTP_NE,7,0},{"!",TPTP_FORALL,0,0},
    {"?",TPTP_EXISTS,0,0},{"^",TPTP_LAMBDA,0,0},{"!>",TPTP_PI,0,0},
    {"?*",TPTP_SIGMA,0,0},{"@+",TPTP_CHOICE,0,0},{"@-",TPTP_DESCRIPTION,0,0},
    {"!!",TPTP_OPERATOR,0,0},{"??",TPTP_OPERATOR,0,0},
    {"@@+",TPTP_OPERATOR,0,0},{"@@-",TPTP_OPERATOR,0,0},{"@=",TPTP_OPERATOR,0,0},
    {"@",TPTP_APPLY,10,0},{">",TPTP_ARROW,8,1},{"*",TPTP_PRODUCT,9,0},
    {"+",TPTP_SUM,9,0},{"<<",TPTP_SUBTYPE,7,0},{":",TPTP_COLON,2,1},{":=",TPTP_ASSIGN,2,1},
    {"-->",TPTP_SEQUENT,1,0},{"-",TPTP_MINUS,0,0},{"(",TPTP_LPAR,0,0},{")",TPTP_RPAR,0,0},
    {"[",TPTP_LBRACKET,0,0},{"]",TPTP_RBRACKET,0,0},{",",TPTP_COMMA,0,0},
    {".",TPTP_DOT,0,0}
};
static inline const char *tptp_spelling(tptp_kind k) {
    for (size_t i=0;i<sizeof tptp_ops/sizeof *tptp_ops;++i)
        if (tptp_ops[i].kind==k && k!=TPTP_OPERATOR) return tptp_ops[i].text;
    return NULL;
}
static inline int tptp_precedence(tptp_kind k) {
    for (size_t i=0;i<sizeof tptp_ops/sizeof *tptp_ops;++i)
        if (tptp_ops[i].kind==k) return tptp_ops[i].precedence;
    return 0;
}
static inline int tptp_right_assoc(tptp_kind k) {
    for (size_t i=0;i<sizeof tptp_ops/sizeof *tptp_ops;++i)
        if (tptp_ops[i].kind==k) return tptp_ops[i].right;
    return 0;
}
static inline int tptp_is_binder(tptp_kind k) {
    return k>=TPTP_FORALL && k<=TPTP_DESCRIPTION;
}
static inline int tptp_is(tptp_slice s,const char *word) {
    return s.len==strlen(word) && !memcmp(s.text,word,s.len);
}
typedef struct { tptp_kind kind; const char *start,*end; } tptp_token;
typedef struct {
    const char *input,*s,*limit;
    tptp_token token;
    tptp_node *arena;
    size_t used,cap,depth,last;
    tptp_error error;
} tptp_parser;

static inline int tptp_digit(char c) { return c>='0' && c<='9'; }
static inline int tptp_letter(char c) { return (c>='a'&&c<='z')||(c>='A'&&c<='Z'); }
static inline int tptp_wordchar(char c) { return tptp_letter(c)||tptp_digit(c)||c=='_'; }
static inline int tptp_space(char c) { return c && strchr(" \t\r\n\v\f",c)!=NULL; }
static inline int tptp_match(const char *s,const char *end,const char *word) {
    size_t n=strlen(word);
    return n<=(size_t)(end-s) && !memcmp(s,word,n);
}
static inline void tptp_lex(tptp_parser *p) {
    const char *s=p->s,*start,*end=p->limit;
    tptp_kind k=TPTP_BAD;
    size_t best=0;
    p->last=p->token.end ? (size_t)(p->token.end-p->input) : 0;
    for (;;) {
        while (s<end && tptp_space(*s)) ++s;
        if (s<end && *s=='%') { while (s<end && *s!='\n') ++s; }
        else if (tptp_match(s,end,"/*")) {
            start=s; s+=2;
            while (s<end && !tptp_match(s,end,"*/")) ++s;
            if (s==end) { p->token=(tptp_token){TPTP_BAD,start,s}; p->s=s; return; }
            s+=2;
        } else break;
    }
    start=s;
    if (s==end) k=TPTP_END;
    else if (*s=='\'' || *s=='"') {
        char quote=*s++;
        while (s<end && *s && *s!='\n' && *s!='\r') {
            if (*s==quote) { ++s; k=quote=='\''?TPTP_QUOTED:TPTP_DISTINCT; break; }
            if (*s=='\\' && s+1<end && s[1] && s[1]!='\n' && s[1]!='\r') ++s;
            ++s;
        }
    } else if (tptp_digit(*s) || ((*s=='+'||*s=='-') && s+1<end && tptp_digit(s[1]))) {
        if (*s=='+'||*s=='-') ++s;
        do ++s; while (s<end && tptp_digit(*s));
        if (end-s>1 && *s=='/' && tptp_digit(s[1])) {
            ++s; do ++s; while (s<end && tptp_digit(*s));
        } else {
            if (end-s>1 && *s=='.' && tptp_digit(s[1])) {
                ++s; do ++s; while (s<end && tptp_digit(*s));
            }
            if (s<end && (*s=='e'||*s=='E')) {
                ++s; if (s<end && (*s=='+'||*s=='-')) ++s;
                if (s==end || !tptp_digit(*s)) { p->token=(tptp_token){TPTP_BAD,start,s}; p->s=s; return; }
                do ++s; while (s<end && tptp_digit(*s));
            }
        }
        k=TPTP_NUMBER;
    } else if (tptp_letter(*s)||*s=='_'||*s=='$') {
        k=(*s>='A'&&*s<='Z')||*s=='_' ? TPTP_VARIABLE:TPTP_NAME;
        if (*s=='$') {
            ++s; if (s<end && *s=='$') ++s;
            if (s==end || !tptp_letter(*s)) k=TPTP_BAD;
        }
        while (s<end && tptp_wordchar(*s)) ++s;
    } else {
        for (size_t i=0;i<sizeof tptp_ops/sizeof *tptp_ops;++i) {
            size_t n=strlen(tptp_ops[i].text);
            if (n>best && tptp_match(s,end,tptp_ops[i].text)) { best=n; k=tptp_ops[i].kind; }
        }
        s+=best?best:1;
    }
    p->s=s; p->token=(tptp_token){k,start,s};
}
static inline tptp_slice tptp_slice_token(tptp_token t) {
    return (tptp_slice){t.start,(size_t)(t.end-t.start)};
}
static inline int tptp_error_set(tptp_parser *p,tptp_error_kind e,tptp_kind expected) {
    if (p->error.kind==TPTP_OK)
        p->error=(tptp_error){e,(size_t)(p->token.start-p->input),p->token.kind,expected};
    return 0;
}
static inline int tptp_take(tptp_parser *p,tptp_kind k) {
    if (p->token.kind!=k) return 0;
    tptp_lex(p); return 1;
}
static inline int tptp_expect(tptp_parser *p,tptp_kind k) {
    return tptp_take(p,k)||tptp_error_set(p,TPTP_ERR_EXPECTED,k);
}
static inline tptp_node *tptp_new(tptp_parser *p,tptp_kind k,tptp_token t) {
    if (p->used==p->cap) { tptp_error_set(p,TPTP_ERR_ARENA,TPTP_BAD); return NULL; }
    tptp_node *n=&p->arena[p->used++];
    *n=(tptp_node){.kind=k,.start=(size_t)(t.start-p->input),.end=(size_t)(t.end-p->input)};
    return n;
}
static inline tptp_node *tptp_expr(tptp_parser *p,int min);
static inline int tptp_list(tptp_parser *p,tptp_node **tail,tptp_kind close) {
    if (tptp_take(p,close)) return 1;
    do {
        if (!(*tail=tptp_expr(p,0))) return 0;
        tail=&(*tail)->next;
    } while (tptp_take(p,TPTP_COMMA));
    return tptp_expect(p,close);
}
/* Parse a unitary expression and its explicit applications. */
static inline tptp_node *tptp_prefix(tptp_parser *p) {
    tptp_token t=p->token;
    tptp_kind k=t.kind;
    tptp_node *a,*n;
    if (k==TPTP_LPAR) {
        tptp_lex(p);
        /* Connectives can themselves be THF terms, e.g. (&) @ p @ q. */
        tptp_token op=p->token; tptp_parser look=*p;
        if (tptp_precedence(op.kind)||tptp_is_binder(op.kind)||op.kind==TPTP_NOT) {
            tptp_lex(&look);
            if (look.token.kind==TPTP_RPAR) {
                if (!(a=tptp_new(p,TPTP_OPERATOR,op))) return NULL;
                a->lexeme=tptp_slice_token(op); tptp_lex(p);
                goto group_end;
            }
        }
        if (!(a=tptp_expr(p,0))) return NULL;
group_end:
        a->start=(size_t)(t.start-p->input);
        a->end=(size_t)(p->token.end-p->input);
        if (!tptp_expect(p,TPTP_RPAR)) return NULL;
    } else if (k==TPTP_LBRACKET) {
        if (!(a=tptp_new(p,TPTP_LIST,t))) return NULL;
        tptp_lex(p);
        if (!tptp_list(p,&a->left,TPTP_RBRACKET)) return NULL;
        a->end=p->last;
    } else if (tptp_is_binder(k)) {
        if (!(a=tptp_new(p,k,t))) return NULL;
        tptp_lex(p);
        if (!tptp_expect(p,TPTP_LBRACKET) || !tptp_list(p,&a->left,TPTP_RBRACKET) ||
            !tptp_expect(p,TPTP_COLON)) return NULL;
        if (!a->left) { tptp_error_set(p,TPTP_ERR_EXPECTED,TPTP_VARIABLE); return NULL; }
        for (n=a->left;n;n=n->next)
            if (n->kind!=TPTP_VARIABLE && !(n->kind==TPTP_COLON && n->left->kind==TPTP_VARIABLE)) {
                tptp_error_set(p,TPTP_ERR_EXPECTED,TPTP_VARIABLE); return NULL;
            }
        /* TPTP quantifiers bind a unitary formula, not a greedy dotted body. */
        if (!(a->right=tptp_expr(p,7))) return NULL;
        a->end=a->right->end;
        return a;
    } else if (k==TPTP_NOT) {
        if (!(a=tptp_new(p,k,t))) return NULL;
        tptp_lex(p);
        if (!(a->left=tptp_expr(p,7))) return NULL;
        a->end=a->left->end; return a;
    } else if (k==TPTP_NAME||k==TPTP_VARIABLE||k==TPTP_QUOTED||
               k==TPTP_DISTINCT||k==TPTP_NUMBER||k==TPTP_OPERATOR) {
        if (!(a=tptp_new(p,k,t))) return NULL;
        a->lexeme=tptp_slice_token(t); tptp_lex(p);
    } else { tptp_error_set(p,TPTP_ERR_TOKEN,TPTP_BAD); return NULL; }
    while (p->token.kind==TPTP_LPAR) {
        if (!(n=tptp_new(p,TPTP_CALL,p->token))) return NULL;
        n->left=a; n->start=a->start; tptp_lex(p);
        if (!tptp_list(p,&n->right,TPTP_RPAR)) return NULL;
        n->end=p->last; a=n;
    }
    return a;
}
static inline tptp_node *tptp_expr(tptp_parser *p,int min) {
    tptp_node *a,*n; int prec;
    if (p->depth>=512) { tptp_error_set(p,TPTP_ERR_DEPTH,TPTP_BAD); return NULL; }
    ++p->depth;
    a=tptp_prefix(p);
    while (a && (prec=tptp_precedence(p->token.kind)) && prec>=min) {
        tptp_token t=p->token;
        if (!(n=tptp_new(p,t.kind,t))) { a=NULL; break; }
        tptp_lex(p); n->left=a; n->start=a->start;
        if (!(n->right=tptp_expr(p,prec+!tptp_right_assoc(t.kind)))) { a=NULL; break; }
        n->end=n->right->end; a=n;
    }
    --p->depth; return a;
}
static inline int tptp_label(tptp_parser *p,tptp_slice *out) {
    if (p->token.kind!=TPTP_NAME && p->token.kind!=TPTP_QUOTED && p->token.kind!=TPTP_NUMBER)
        return tptp_error_set(p,TPTP_ERR_EXPECTED,TPTP_NAME);
    *out=tptp_slice_token(p->token); tptp_lex(p); return 1;
}
/* Parse an unannotated formula, term or type expression.
   If end is supplied, return the first unconsumed token; otherwise
   require the entire input. NULL on failure. */
static inline tptp_node *tptp_parse(const char *input,size_t len,tptp_node *arena,size_t cap,
                                    const char **end,tptp_error *error) {
    tptp_parser p={.input=input,.s=input,.limit=input+len,.arena=arena,.cap=cap};
    tptp_lex(&p);
    tptp_node *n=tptp_expr(&p,0);
    if (n && !end && p.token.kind!=TPTP_END) { tptp_error_set(&p,TPTP_ERR_EXPECTED,TPTP_END); n=NULL; }
    if (end) *end=n?p.token.start:NULL;
    if (error) *error=p.error;
    return n;
}
/* Parse one annotated record. 1 = success, 0 = EOF, -1 = error;
   if end is supplied it advances past the terminating dot (NULL on error).
   Reuse the arena after consuming the record, or retain it to keep the AST.
   len+1 nodes is a conservative capacity. Source/selection trees and
   formula occupy the same arena. The input need not be NUL-terminated. */
static inline int tptp_read(const char *input,size_t len,tptp_node *arena,size_t cap,
                            tptp_record *out,const char **end,tptp_error *error) {
    tptp_parser p={.input=input,.s=input,.limit=input+len,.arena=arena,.cap=cap};
    tptp_record r={0}; tptp_slice dialect;
    if (end) *end=NULL;
    tptp_lex(&p);
    if (p.token.kind==TPTP_END) { if (end) *end=p.s; if (error) *error=p.error; return 0; }
    r.start=(size_t)(p.token.start-input);
    if (!tptp_label(&p,&dialect)) goto fail;
    if (tptp_is(dialect,"cnf")) r.language=TPTP_CNF;
    else if (tptp_is(dialect,"fof")) r.language=TPTP_FOF;
    else if (tptp_is(dialect,"tff")) r.language=TPTP_TFF;
    else if (tptp_is(dialect,"thf")) r.language=TPTP_THF;
    else if (tptp_is(dialect,"include")) r.language=TPTP_INCLUDE;
    else { tptp_error_set(&p,TPTP_ERR_DIALECT,TPTP_NAME); p.error.offset=r.start; goto fail; }
    if (!tptp_expect(&p,TPTP_LPAR)) goto fail;
    if (r.language==TPTP_INCLUDE) {
        if (p.token.kind!=TPTP_QUOTED) { tptp_error_set(&p,TPTP_ERR_EXPECTED,TPTP_QUOTED); goto fail; }
        r.file=tptp_slice_token(p.token); tptp_lex(&p);
        if (tptp_take(&p,TPTP_COMMA)) {
            if (!(r.selection=tptp_expr(&p,0))) goto fail;
            if (r.selection->kind!=TPTP_LIST) { tptp_error_set(&p,TPTP_ERR_EXPECTED,TPTP_LBRACKET); goto fail; }
        }
    } else {
        if (!tptp_label(&p,&r.name)||!tptp_expect(&p,TPTP_COMMA)) goto fail;
        if (p.token.kind!=TPTP_NAME) { tptp_error_set(&p,TPTP_ERR_EXPECTED,TPTP_NAME); goto fail; }
        r.role=tptp_slice_token(p.token); tptp_lex(&p);
        if (tptp_take(&p,TPTP_MINUS) && !(r.role_detail=tptp_expr(&p,0))) goto fail;
        if (!tptp_expect(&p,TPTP_COMMA)||!(r.formula=tptp_expr(&p,0))) goto fail;
        if (tptp_take(&p,TPTP_COMMA)) {
            if (!(r.source=tptp_expr(&p,0))) goto fail;
            if (tptp_take(&p,TPTP_COMMA)&&!(r.information=tptp_expr(&p,0))) goto fail;
        }
    }
    if (!tptp_expect(&p,TPTP_RPAR)) goto fail;
    if (p.token.kind!=TPTP_DOT) { tptp_error_set(&p,TPTP_ERR_EXPECTED,TPTP_DOT); goto fail; }
    r.end=(size_t)(p.token.end-input);
    *out=r;
    if (end) *end=input+r.end;
    if (error) *error=p.error;
    return 1;
fail:
    if (error) *error=p.error;
    return -1;
}

#endif
