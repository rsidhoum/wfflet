/* SPDX-License-Identifier: MIT
 * Wffinfer 0.1.0 -- experimental, header-only C99 rule interpreter.
 * Requires wfflet.h with binary WFF_COMMA / WFF_SEQUENT and WFF_EMPTY.
 * All public functions are static inline. No global mutable state.
 *
 * Grammar:
 *   import "path";
 *   axiom name [lambda x[:type] ...]. { sequent; } --- sequent;
 *   lemma name [lambda x[:type] ...]. { sequent; } --- sequent := { call; }
 *   call = name | name(arg, ...);  '_' leaves a parameter implicit.
 * Context parameters (type ctx) splice into a sequent's formula lists.
 * See the API notes at the end of this header.
 */
#ifndef WFFINFER_H
#define WFFINFER_H
#include "wfflet.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <limits.h>
#include <ctype.h>

#define WFI_VERSION "0.1.0"
#ifndef WFI_MAX_DEPTH
#define WFI_MAX_DEPTH 256u
#endif
#ifndef WFI_MAX_WORK
#define WFI_MAX_WORK 200000u
#endif
#ifndef WFI_MAX_IMPORT_DEPTH
#define WFI_MAX_IMPORT_DEPTH 32u
#endif

typedef enum { WFI_OK, WFI_EOF, WFI_INCOMPLETE, WFI_ERROR } wfi_result;
typedef enum { WFI_IMPORT, WFI_AXIOM, WFI_LEMMA, WFI_APPLY } wfi_kind;
typedef struct { size_t offset; const char *message; } wfi_error;
typedef struct { const char *text; size_t len; } wfi_slice;
/* Caller-owned allocation chain. Clear after the instruction is executed. */
typedef union wfi_block wfi_block;
union wfi_block { struct { wfi_block *prev; } h; long double ld; void *ptr; };
typedef struct { wfi_block *top; int failed; } wfi_arena;
static inline void wfi_arena_init(wfi_arena *a) { a->top=NULL; a->failed=0; }
static inline void wfi_arena_rewind(wfi_arena *a, wfi_block *mark) {
    while (a->top!=mark) { wfi_block *p=a->top; a->top=p->h.prev; free(p); }
    a->failed=0;
}
static inline void wfi_arena_clear(wfi_arena *a) { wfi_arena_rewind(a,NULL); }
static inline void *wfi_alloc(wfi_arena *a,size_t n,size_t size) {
    wfi_block *b;
    if (size && n>(SIZE_MAX-sizeof(wfi_block))/size) {a->failed=1;return NULL;}
    b=(wfi_block*)calloc(1,sizeof(wfi_block)+n*size);
    if(!b){a->failed=1;return NULL;} b->h.prev=a->top;a->top=b;return b+1;
}
static inline char *wfi_copy(wfi_arena *a,const char *s,size_t n) {
    char *p;if(n==SIZE_MAX){a->failed=1;return NULL;}
    p=(char*)wfi_alloc(a,n+1,1);if(p&&n)memcpy(p,s,n);return p;
}
static inline int wfi_slice_eq(wfi_slice s,const char *x) {return s.len==strlen(x)&&!memcmp(s.text,x,s.len);}
static inline int wfi_space(char c) {return c && strchr(" \r\n\t\f\v",c)!=NULL;}
static inline const char *wfi_skip(const char *p,const char *e){while(p<e&&wfi_space(*p))++p;return p;}
static inline wfi_slice wfi_trim(const char *p,const char *e){p=wfi_skip(p,e);while(e>p&&wfi_space(e[-1]))--e;return (wfi_slice){p,(size_t)(e-p)};}
static inline int wfi_name_char(char c,int first){unsigned char u=(unsigned char)c;return (u>='a'&&u<='z')||(u>='A'&&u<='Z')||u=='_'||(!first&&u>='0'&&u<='9');}
static inline const char *wfi_name_end(const char *p,const char *e){if(p==e||!wfi_name_char(*p,1))return p;++p;while(p<e&&wfi_name_char(*p,0))++p;return p;}
static inline int wfi_reserved(wfi_slice s){return wfi_slice_eq(s,"import")||wfi_slice_eq(s,"axiom")||wfi_slice_eq(s,"lemma");}
static inline wfi_result wfi_fail(wfi_error *err,size_t off,const char *msg,wfi_result c){if(err)*err=(wfi_error){off,msg};return c;}

typedef struct wfi_parsed_list { const wff_node *node; struct wfi_parsed_list *next; } wfi_parsed_list;
typedef struct {
    wfi_kind kind;
    wfi_slice name;                 /* rule name, or import path */
    const wff_node *parameters;     /* nested WFF_LAMBDA nodes, or NULL */
    const wfi_parsed_list *premises;
    const wff_node *conclusion;
    const wff_node *application;
    size_t start,end;
} wfi_instruction;

/* Find a delimiter at top level; parentheses/brackets are checked separately
 * by Wfflet. Return the delimiter or e. A malformed complete expression is
 * rejected when handed to wff_parse. The source may contain multiline rules. */
static inline const char *wfi_delim(const char *p,const char *e,const char *token){
    size_t depth=0,n=strlen(token);
    for(;p<e;++p){
        if(!depth&&(size_t)(e-p)>=n&&!memcmp(p,token,n))return p;
        if(*p=='('||*p=='[')++depth;
        else if((*p==')'||*p==']')&&depth)--depth;
    }return e;
}
static inline const wff_node *wfi_parse_ast(wfi_arena *a,const char *p,const char *e,int seq,const char *base,wfi_error *err){
    wff_error we;wff_node *n,*buf;wfi_slice s=wfi_trim(p,e);
    if(s.len==SIZE_MAX)return NULL;
    buf=(wff_node*)wfi_alloc(a,s.len+1,sizeof *buf);
    if(!buf){wfi_fail(err,(size_t)(p-base),"out of memory",WFI_ERROR);return NULL;}
    n=wff_parse(s.text,s.len,buf,s.len+1,NULL,&we);
    if(!n){wfi_fail(err,(size_t)(s.text-base)+we.offset,"Wfflet parse error",WFI_ERROR);return NULL;}
    if((n->kind==WFF_SEQUENT)!=seq){wfi_fail(err,(size_t)(s.text-base),seq?"expected sequent":"expected expression",WFI_ERROR);return NULL;}
    return n;
}
static inline int wfi_call_ok(const wff_node *n){
    if(n->kind==WFF_CALL)n=n->left;
    return n&&n->kind==WFF_NAME&&wfi_name_end(n->text,n->text+n->len)==n->text+n->len&&!wfi_reserved((wfi_slice){n->text,n->len});
}
/* Parse one instruction. Input and arena must remain alive until exec returns.
 * On failure/incomplete, *end is NULL and the arena is restored. */
static inline wfi_result wfi_read(const char *input,size_t len,const char **end,wfi_arena *arena,wfi_instruction *out,wfi_error *err){
    const char *p,*e,*q,*r,*stop,*dash;wfi_slice word;wfi_instruction ins={0};
    wfi_parsed_list *first=NULL,**tail=&first;wfi_block *mark=arena->top;wfi_result code=WFI_ERROR;
    if(end)*end=NULL;
    if(err)*err=(wfi_error){0,NULL};
    if(!input){if(!len)return WFI_EOF;return wfi_fail(err,0,"null input",WFI_ERROR);}
    e=input+len;p=wfi_skip(input,e);
    if(p==e){if(end)*end=e;return WFI_EOF;}
    if(memchr(p,0,(size_t)(e-p)))return wfi_fail(err,(size_t)(p-input),"NUL in source",WFI_ERROR);
    ins.start=(size_t)(p-input);q=wfi_name_end(p,e);word=(wfi_slice){p,(size_t)(q-p)};
    if(wfi_slice_eq(word,"import")){
        ins.kind=WFI_IMPORT;p=wfi_skip(q,e);if(p==e)goto more;
        if(*p!='"')goto bad;
        r=++p;while(p<e&&*p!='"'&&*p!='\n'&&*p!='\r')++p;
        if(p==e)goto more;
        if(*p!='"'||p==r)goto bad;
        ins.name=(wfi_slice){r,(size_t)(p-r)};p=wfi_skip(p+1,e);
        if(p==e)goto more;
        if(*p!=';')goto bad;
        ++p;
    }else if(wfi_slice_eq(word,"axiom")||wfi_slice_eq(word,"lemma")){
        ins.kind=wfi_slice_eq(word,"axiom")?WFI_AXIOM:WFI_LEMMA;
        p=wfi_skip(q,e);if(p==e)goto more;r=wfi_name_end(p,e);if(r==p)goto bad;
        ins.name=(wfi_slice){p,(size_t)(r-p)};if(wfi_reserved(ins.name))goto bad;
        p=wfi_skip(r,e);if(p==e)goto more;
        stop=wfi_delim(p,e,".");if(stop==e)goto more;
        if(p!=stop){
            /* Reuse the Wfflet binder parser with a harmless synthetic body.
             * Parameters are a header abstraction, not a formula over sequents. */
            static const char dummy[]=" wfi_header_body";
            const wff_node *b;size_t n=(size_t)(stop+1-p);char *s;
            if(n>SIZE_MAX-sizeof dummy)goto oom;
            s=(char*)wfi_alloc(arena,n+sizeof dummy,1);if(!s)goto oom;
            memcpy(s,p,n);memcpy(s+n,dummy,sizeof dummy);
            ins.parameters=wfi_parse_ast(arena,s,s+n+sizeof dummy-1,0,s,err);
            if(!ins.parameters){if(err)err->offset+=(size_t)(p-input);goto fail;}
            b=ins.parameters;if(b->kind!=WFF_LAMBDA)goto bad;
            while(b&&b->kind==WFF_LAMBDA){if(!b->text)goto bad;b=b->left;}
            if(!b||b->kind!=WFF_NAME||!wfi_slice_eq((wfi_slice){b->text,b->len},"wfi_header_body"))goto bad;
        }
        p=wfi_skip(stop+1,e);
        for(;;){
            if(p==e)goto more;
            if((size_t)(e-p)>=3&&!memcmp(p,"---",3)){p=wfi_skip(p+3,e);break;}
            stop=wfi_delim(p,e,";");dash=wfi_delim(p,e,"---");
            if(stop==e){if(dash!=e){p=dash;goto bad;}goto more;}
            if(dash<stop){p=dash;goto bad;}
            *tail=(wfi_parsed_list*)wfi_alloc(arena,1,sizeof **tail);if(!*tail)goto oom;
            (*tail)->node=wfi_parse_ast(arena,p,stop,1,input,err);if(!(*tail)->node)goto fail;
            tail=&(*tail)->next;p=wfi_skip(stop+1,e);
        }
        ins.premises=first;stop=wfi_delim(p,e,ins.kind==WFI_AXIOM?";":":=");
        if(stop==e)goto more;
        ins.conclusion=wfi_parse_ast(arena,p,stop,1,input,err);if(!ins.conclusion)goto fail;
        p=stop+(ins.kind==WFI_AXIOM?1:2);
    }else{
        ins.kind=WFI_APPLY;stop=wfi_delim(p,e,";");if(stop==e)goto more;
        ins.application=wfi_parse_ast(arena,p,stop,0,input,err);if(!ins.application)goto fail;
        if(!wfi_call_ok(ins.application))goto bad;
        p=stop+1;
    }
    ins.end=(size_t)(p-input);*out=ins;if(end)*end=p;return WFI_OK;
more: code=wfi_fail(err,len,"incomplete instruction",WFI_INCOMPLETE);goto fail;
oom: code=wfi_fail(err,(size_t)(p-input),"out of memory",WFI_ERROR);goto fail;
bad: code=wfi_fail(err,(size_t)(p-input),"invalid instruction syntax",WFI_ERROR);
fail:wfi_arena_rewind(arena,mark);return code;
}

/* Kernel representation: immutable terms, ordinary de Bruijn indices for
 * object binders, rigid parameter identities for schematic rule parameters,
 * and flexible metavariables (mutable cells) for omitted arguments. Lists
 * are cons cells, allowing a distinct sequence metavariable sort (ctx). */
enum { WFI_CONS=WFF_KIND_COUNT, WFI_RIGID, WFI_META, WFI_APP, WFI_BOUND };
typedef struct wfi_term wfi_term;
struct wfi_term {
    int kind;
    const char *name;
    size_t index;
    wfi_term *a,*b,*type,*value;
    unsigned assigned; /* distinguishes an unbound context from an empty list */
};
typedef struct wfi_rule wfi_rule;
typedef struct wfi_goal_node wfi_goal_node;
struct wfi_goal_node {
    wfi_term *sequent;
    wfi_rule *rule;
    wfi_goal_node **children;
    wfi_term **args;
    size_t child_count;
    size_t assumption; /* 1-based local premise index, 0 otherwise */
    unsigned done;
};
struct wfi_rule {
    const char *name;
    wfi_term **parameters,**premises,*conclusion;
    size_t parameter_count,premise_count;
    wfi_goal_node *proof; /* NULL for trusted axiom */
    wfi_rule *next;
};
typedef struct wfi_change {wfi_term *var;struct wfi_change *prev;} wfi_change;
typedef struct wfi_state wfi_state;
typedef wfi_result (*wfi_import_fn)(wfi_state *,wfi_slice,void *,wfi_error *);
struct wfi_state {
    wfi_arena arena;
    wfi_rule *rules,*active;
    wfi_goal_node *root;
    wfi_change *trail;
    size_t work;
    int bad;
    const char *why;
    wfi_import_fn importer;
    void *userdata;
    unsigned import_depth;
};
static inline wfi_state *wfi_new(void){return (wfi_state*)calloc(1,sizeof(wfi_state));}
static inline void wfi_free(wfi_state *s){if(s){wfi_arena_clear(&s->arena);free(s);}}
static inline void wfi_set_importer(wfi_state *s,wfi_import_fn fn,void *userdata){s->importer=fn;s->userdata=userdata;}
static inline void wfi_set_bad(wfi_state *s,const char *why){if(!s->bad){s->bad=1;s->why=why;}}
static inline int wfi_tick(wfi_state *s,unsigned depth){if(s->bad)return 0;if(depth>WFI_MAX_DEPTH||++s->work>WFI_MAX_WORK){wfi_set_bad(s,"term/unification work limit exceeded");return 0;}return 1;}
static inline void *wfi_mem(wfi_state *s,size_t n,size_t size){void *p=wfi_alloc(&s->arena,n,size);if(!p)wfi_set_bad(s,"out of memory");return p;}
static inline const char *wfi_str(wfi_state *s,const char *p,size_t n){char *q=wfi_copy(&s->arena,p,n);if(!q)wfi_set_bad(s,"out of memory");return q;}
static inline wfi_term *wfi_node(wfi_state *s,int k,wfi_term *a,wfi_term *b){wfi_term *n=(wfi_term*)wfi_mem(s,1,sizeof *n);if(n){n->kind=k;n->a=a;n->b=b;}return n;}
static inline wfi_term *wfi_rebuild(wfi_state *s,wfi_term *t,wfi_term *a,wfi_term *b){wfi_term *n;if(t->a==a&&t->b==b)return t;n=wfi_node(s,t->kind,a,b);if(n){n->name=t->name;n->type=t->type;n->index=t->index;}return n;}
static inline wfi_term *wfi_deref(wfi_term *t){while(t&&t->kind==WFI_META&&t->assigned)t=t->value;return t;}
static inline int wfi_named(const wfi_term *t,const char *p){return t&&t->kind==WFF_NAME&&t->name&&!strcmp(t->name,p);}
static inline int wfi_ctx(const wfi_term *t){return t&&wfi_named(t->type,"ctx");}
static inline int wfi_flex_ctx(wfi_term *t){return t&&t->kind==WFI_META&&!t->assigned&&wfi_ctx(t);}
static inline int wfi_same_type(const wfi_term *a,const wfi_term *b){if(a==b)return 1;if(!a||!b)return 0;if(a->kind!=b->kind)return 0;if(a->kind==WFF_NAME)return !strcmp(a->name,b->name);return wfi_same_type(a->a,b->a)&&wfi_same_type(a->b,b->b);}
static inline wfi_term *wfi_type_named(wfi_state *s,const char *name){wfi_term *t=wfi_node(s,WFF_NAME,NULL,NULL);if(t)t->name=name;return t;}
static inline wfi_term *wfi_type_from(wfi_state *s,const wff_node *n,unsigned d){
    wfi_term *t,*a,*b;if(!n||!wfi_tick(s,d))return NULL;
    if(n->kind==WFF_NAME){t=wfi_node(s,WFF_NAME,NULL,NULL);if(t)t->name=wfi_str(s,n->text,n->len);return t;}
    if(n->kind==WFF_IMPL){a=wfi_type_from(s,n->left,d+1);b=wfi_type_from(s,n->right,d+1);return wfi_node(s,WFF_IMPL,a,b);}
    wfi_set_bad(s,"invalid parameter type");return NULL;
}
typedef struct wfi_binding_env {const char *name;size_t len;wfi_term *type;const struct wfi_binding_env *next;} wfi_binding_env;
static inline wfi_term *wfi_convert(wfi_state *,const wff_node *,wfi_rule *,const wfi_binding_env *,unsigned,int);
/* Interpret a comma expression as an ordered context only at a sequent
 * boundary or for a ctx argument. Wfflet itself does not impose this. */
static inline wfi_term *wfi_context_from(wfi_state *s,const wff_node *n,wfi_rule *r,const wfi_binding_env *env,wfi_term *tail,unsigned d){
    wfi_term *a;
    if(!n||n->kind==WFF_EMPTY)return tail;
    if(!wfi_tick(s,d))return NULL;
    if(n->kind==WFF_COMMA){
        tail=wfi_context_from(s,n->right,r,env,tail,d+1);
        return wfi_context_from(s,n->left,r,env,tail,d+1);
    }
    a=wfi_convert(s,n,r,env,d+1,1);
    return wfi_node(s,WFI_CONS,a,tail);
}
static inline wfi_term *wfi_convert(wfi_state *s,const wff_node *n,wfi_rule *r,const wfi_binding_env *env,unsigned d,int list_item){
    wfi_term *a=NULL,*b=NULL,*t=NULL,*ty=NULL;size_t i;const wfi_binding_env *v;
    if(!n||!wfi_tick(s,d))return NULL;
    switch(n->kind){
    case WFF_NAME:
        for(v=env,i=0;v;v=v->next,++i)if(v->name&&v->len==n->len&&!memcmp(v->name,n->text,n->len)){
            t=wfi_node(s,WFI_BOUND,NULL,NULL);if(t){t->index=i;t->type=v->type;}return t;}
        if(r)for(i=0;i<r->parameter_count;++i){t=r->parameters[i];if(strlen(t->name)==n->len&&!memcmp(t->name,n->text,n->len)){
            if(wfi_ctx(t)&&!list_item){wfi_set_bad(s,"context parameter used outside a sequent formula list");return NULL;}return t;}}
        t=wfi_node(s,WFF_NAME,NULL,NULL);if(t)t->name=wfi_str(s,n->text,n->len);return t;
    case WFF_INDEX:
        i=0;for(size_t j=0;j<n->len;++j){unsigned u=(unsigned)(n->text[j]-'0');if(u>9||i>(SIZE_MAX-u)/10){wfi_set_bad(s,"invalid index");return NULL;}i=i*10+u;}
        for(v=env;v&&i;v=v->next,--i){}if(!v){wfi_set_bad(s,"unbound de Bruijn index");return NULL;}
        t=wfi_node(s,WFI_BOUND,NULL,NULL);if(t){t->type=v->type;t->index=0;for(size_t j=0;j<n->len;++j)t->index=t->index*10+(unsigned)(n->text[j]-'0');}return t;
    case WFF_NUMBER:t=wfi_node(s,WFF_NUMBER,NULL,NULL);if(t)t->name=wfi_str(s,n->text,n->len);return t;
    case WFF_CALL:
        a=wfi_convert(s,n->left,r,env,d+1,0);
        for(const wff_node *p=n->right;p&&wfi_tick(s,d+1);p=p->next){b=wfi_convert(s,p,r,env,d+1,0);a=wfi_node(s,WFI_APP,a,b);}return a;
    case WFF_SEQUENT:a=wfi_context_from(s,n->left,r,env,NULL,d+1);b=wfi_context_from(s,n->right,r,env,NULL,d+1);return wfi_node(s,WFF_SEQUENT,a,b);
    case WFF_EMPTY:return wfi_node(s,WFF_EMPTY,NULL,NULL);
    case WFF_LAMBDA:case WFF_FORALL:case WFF_EXISTS:case WFF_EPSILON:{
        wfi_binding_env local;ty=n->type_node?wfi_type_from(s,n->type_node,d+1):NULL;
        if(!ty&&n->kind!=WFF_LAMBDA)ty=wfi_type_named(s,"term");
        if(wfi_named(ty,"ctx")){wfi_set_bad(s,"object binders cannot bind contexts");return NULL;}
        local=(wfi_binding_env){n->text,n->len,ty,env};a=wfi_convert(s,n->left,r,&local,d+1,0);
        t=wfi_node(s,n->kind,a,NULL);if(t)t->type=ty;return t;}
    case WFF_SUBST:wfi_set_bad(s,"explicit Wfflet substitutions inside expressions are not implemented; use lambda application");return NULL;
    case WFF_NOT:case WFF_NEG:a=wfi_convert(s,n->left,r,env,d+1,0);return wfi_node(s,n->kind,a,NULL);
    default:if(!wff_precedence(n->kind)){wfi_set_bad(s,"unsupported Wfflet AST node");return NULL;}a=wfi_convert(s,n->left,r,env,d+1,0);b=wfi_convert(s,n->right,r,env,d+1,0);return wfi_node(s,n->kind,a,b);
    }
}
/* Capture-avoiding beta reduction. Meta assignments are closed with respect
 * to object binders; consequently dereferencing is safe at any depth. */
static inline int wfi_binder(int k){return k>=0&&k<WFF_KIND_COUNT&&wff_is_binder((wff_kind)k);}
static inline wfi_term *wfi_shift(wfi_state *s,wfi_term *t,size_t cut,size_t amount,unsigned d){
    wfi_term *a,*b,*n;t=wfi_deref(t);if(!t||!amount||!wfi_tick(s,d))return t;
    if(t->kind==WFI_BOUND){if(t->index<cut)return t;if(t->index>SIZE_MAX-amount){wfi_set_bad(s,"index overflow");return NULL;}n=wfi_node(s,WFI_BOUND,NULL,NULL);if(n){n->index=t->index+amount;n->type=t->type;}return n;}
    if(t->kind==WFI_META||t->kind==WFI_RIGID)return t;
    a=wfi_shift(s,t->a,cut+(size_t)wfi_binder(t->kind),amount,d+1);b=wfi_shift(s,t->b,cut,amount,d+1);return wfi_rebuild(s,t,a,b);
}
static inline wfi_term *wfi_beta_subst(wfi_state *s,wfi_term *t,wfi_term *value,size_t level,unsigned d){
    wfi_term *a,*b,*n;t=wfi_deref(t);if(!t||!wfi_tick(s,d))return t;
    if(t->kind==WFI_BOUND){if(t->index==level)return wfi_shift(s,value,0,level,d+1);if(t->index<level)return t;n=wfi_node(s,WFI_BOUND,NULL,NULL);if(n){n->index=t->index-1;n->type=t->type;}return n;}
    if(t->kind==WFI_META||t->kind==WFI_RIGID)return t;
    a=wfi_beta_subst(s,t->a,value,level+(size_t)wfi_binder(t->kind),d+1);b=wfi_beta_subst(s,t->b,value,level,d+1);return wfi_rebuild(s,t,a,b);
}
static inline wfi_term *wfi_concat(wfi_state *s,wfi_term *a,wfi_term *b,unsigned d){
    wfi_term *rest;if(!a)return b;if(!wfi_tick(s,d))return NULL;
    if(a->kind!=WFI_CONS){wfi_set_bad(s,"invalid context list");return NULL;}
    if(!b)return a;
    rest=wfi_concat(s,a->b,b,d+1);return wfi_node(s,WFI_CONS,a->a,rest);
}
static inline wfi_term *wfi_norm(wfi_state *s,wfi_term *t,unsigned d){
    wfi_term *a,*b,*n;t=wfi_deref(t);if(!t||!wfi_tick(s,d))return t;
    if(t->kind==WFI_META||t->kind==WFI_RIGID||t->kind==WFI_BOUND)return t;
    if(t->kind==WFI_CONS&&t->a&&wfi_ctx(t->a)&&t->a->kind==WFI_META&&t->a->assigned){a=wfi_norm(s,t->a->value,d+1);b=wfi_norm(s,t->b,d+1);return wfi_concat(s,a,b,d+1);}
    a=wfi_norm(s,t->a,d+1);b=wfi_norm(s,t->b,d+1);
    if(t->kind==WFI_APP&&a&&a->kind==WFF_LAMBDA){n=wfi_beta_subst(s,a->a,b,0,d+1);return wfi_norm(s,n,d+1);}
    return wfi_rebuild(s,t,a,b);
}
static inline int wfi_closed(wfi_state *s,wfi_term *t,size_t level,unsigned d){
    t=wfi_deref(t);if(!t)return 1;if(!wfi_tick(s,d))return 0;
    if(t->kind==WFI_BOUND)return t->index<level;
    if(t->kind==WFI_META||t->kind==WFI_RIGID)return 1;
    return wfi_closed(s,t->a,level+(size_t)wfi_binder(t->kind),d+1)&&wfi_closed(s,t->b,level,d+1);
}
static inline int wfi_occurs(wfi_state *s,wfi_term *v,wfi_term *t,unsigned d){
    t=wfi_deref(t);if(!t)return 0;if(!wfi_tick(s,d))return 1;if(t==v)return 1;
    if(t->kind==WFI_META||t->kind==WFI_RIGID)return 0;
    return wfi_occurs(s,v,t->a,d+1)||wfi_occurs(s,v,t->b,d+1);
}
static inline wfi_term *wfi_known_type(wfi_state *s,wfi_term *t,unsigned d){
    wfi_term *a,*b;t=wfi_deref(t);if(!t||!wfi_tick(s,d))return NULL;
    switch(t->kind){
    case WFI_META:case WFI_RIGID:case WFI_BOUND:return t->type;
    case WFF_LAMBDA:a=t->type;b=wfi_known_type(s,t->a,d+1);return a&&b?wfi_node(s,WFF_IMPL,a,b):NULL;
    case WFI_APP:a=wfi_known_type(s,t->a,d+1);return a&&a->kind==WFF_IMPL?a->b:NULL;
    case WFF_EPSILON:return t->type;
    case WFF_EMPTY:case WFF_COMMA:return wfi_type_named(s,"ctx");
    case WFF_SEQUENT:return wfi_type_named(s,"formula");
    case WFF_NUMBER:case WFF_ADD:case WFF_SUB:case WFF_MUL:case WFF_DIV:case WFF_MOD:case WFF_NEG:return wfi_type_named(s,"term");
    case WFF_FORALL:case WFF_EXISTS:case WFF_NOT:case WFF_AND:case WFF_OR:case WFF_IMPL:case WFF_IFF:case WFF_XOR:case WFF_EQ:case WFF_NE:case WFF_LT:case WFF_LE:case WFF_GT:case WFF_GE:return wfi_type_named(s,"formula");
    default:return NULL;
    }
}
/* Partial sort checker: declared parameters and logical constructs are
 * checked; rigid symbols without a signature are intentionally opaque. */
static inline int wfi_check_seq_at(wfi_state *,wfi_term *,unsigned);
static inline int wfi_check_sort(wfi_state *s,wfi_term *t,wfi_term *expected,unsigned d){
    wfi_term *k,*a,*f,*term;t=wfi_deref(t);if(!t||!wfi_tick(s,d))return 0;
    if(wfi_ctx(t)||wfi_named(expected,"ctx")||t->kind==WFF_EMPTY||t->kind==WFF_COMMA)return 0;
    k=wfi_known_type(s,t,d+1);if(s->bad||(expected&&k&&!wfi_same_type(expected,k)))return 0;
    switch(t->kind){
    case WFF_SEQUENT:return wfi_check_seq_at(s,t,d+1);
    case WFI_APP:a=wfi_known_type(s,t->a,d+1);if(a&&a->kind!=WFF_IMPL)return 0;return wfi_check_sort(s,t->a,a,d+1)&&wfi_check_sort(s,t->b,a?a->a:NULL,d+1);
    case WFF_LAMBDA:if(expected&&expected->kind!=WFF_IMPL)return 0;if(expected&&t->type&&!wfi_same_type(t->type,expected->a))return 0;return wfi_check_sort(s,t->a,expected?expected->b:NULL,d+1);
    case WFF_FORALL:case WFF_EXISTS:case WFF_EPSILON:case WFF_NOT:f=wfi_type_named(s,"formula");return wfi_check_sort(s,t->a,f,d+1);
    case WFF_AND:case WFF_OR:case WFF_IMPL:case WFF_IFF:case WFF_XOR:f=wfi_type_named(s,"formula");return wfi_check_sort(s,t->a,f,d+1)&&wfi_check_sort(s,t->b,f,d+1);
    case WFF_EQ:case WFF_NE: a=wfi_known_type(s,t->a,d+1);return wfi_check_sort(s,t->a,a,d+1)&&wfi_check_sort(s,t->b,a,d+1);
    case WFF_ADD:case WFF_SUB:case WFF_MUL:case WFF_DIV:case WFF_MOD:case WFF_LT:case WFF_LE:case WFF_GT:case WFF_GE:term=wfi_type_named(s,"term");return wfi_check_sort(s,t->a,term,d+1)&&wfi_check_sort(s,t->b,term,d+1);
    case WFF_NEG:term=wfi_type_named(s,"term");return wfi_check_sort(s,t->a,term,d+1);
    default:return 1;
    }
}
static inline int wfi_check_seq_at(wfi_state *s,wfi_term *seq,unsigned d){
    wfi_term *f=wfi_type_named(s,"formula");if(!seq||seq->kind!=WFF_SEQUENT||!wfi_tick(s,d))return 0;
    for(int i=0;i<2;++i)for(wfi_term *p=i?seq->b:seq->a;p;p=p->b){if(!wfi_tick(s,d+1)||p->kind!=WFI_CONS||!p->a)return 0;if(!wfi_ctx(p->a)&&!wfi_check_sort(s,p->a,f,d+1))return 0;}
    return !s->bad;
}
static inline int wfi_check_seq(wfi_state *s,wfi_term *seq){return wfi_check_seq_at(s,seq,0);}
static inline void wfi_untrail(wfi_state *s,wfi_change *mark){while(s->trail!=mark){s->trail->var->assigned=0;s->trail->var->value=NULL;s->trail=s->trail->prev;}}
static inline int wfi_bind_meta(wfi_state *s,wfi_term *v,wfi_term *t,unsigned d){
    wfi_change *c;t=wfi_deref(t);if(v==t)return 1;if(!wfi_tick(s,d)||v->kind!=WFI_META||v->assigned)return 0;
    if(wfi_occurs(s,v,t,d+1)||!wfi_closed(s,t,0,d+1))return 0;
    if(wfi_ctx(v)){
        wfi_term *f=wfi_type_named(s,"formula");for(wfi_term *p=t;p;p=p->b){if(!wfi_tick(s,d+1)||p->kind!=WFI_CONS||!p->a)return 0;if(!wfi_ctx(p->a)&&!wfi_check_sort(s,p->a,f,d+1))return 0;}
    }else if(!wfi_check_sort(s,t,v->type,d+1))return 0;
    if(s->bad)return 0;
    c=(wfi_change*)wfi_mem(s,1,sizeof *c);if(!c)return 0;c->prev=s->trail;c->var=v;s->trail=c;v->assigned=1;v->value=t;return 1;
}
static inline int wfi_equal_raw(wfi_state *s,wfi_term *a,wfi_term *b,unsigned d){
    a=wfi_deref(a);b=wfi_deref(b);if(a==b)return 1;if(!a||!b||!wfi_tick(s,d)||a->kind!=b->kind)return 0;
    switch(a->kind){case WFI_RIGID:case WFI_META:return 0;case WFI_BOUND:return a->index==b->index;case WFF_NAME:case WFF_NUMBER:return !strcmp(a->name,b->name);default:break;}
    if(wfi_binder(a->kind)&&!wfi_same_type(a->type,b->type))return 0;
    return wfi_equal_raw(s,a->a,b->a,d+1)&&wfi_equal_raw(s,a->b,b->b,d+1);
}
static inline int wfi_equal(wfi_state *s,wfi_term *a,wfi_term *b){a=wfi_norm(s,a,0);b=wfi_norm(s,b,0);return !s->bad&&wfi_equal_raw(s,a,b,0);}
static inline int wfi_unify(wfi_state *,wfi_term *,wfi_term *,unsigned);
static inline wfi_term *wfi_prefix(wfi_state *s,wfi_term *p,size_t n,unsigned d){wfi_term *b;if(!n)return NULL;if(!p||!wfi_tick(s,d)||p->kind!=WFI_CONS){wfi_set_bad(s,"invalid context prefix");return NULL;}b=wfi_prefix(s,p->b,n-1,d+1);return wfi_node(s,WFI_CONS,p->a,b);}
static inline int wfi_unify_list(wfi_state *s,wfi_term *a,wfi_term *b,unsigned d){
    wfi_term *p,*part;size_t n=0;if(!wfi_tick(s,d))return 0;
    a=wfi_norm(s,a,d+1);b=wfi_norm(s,b,d+1);if(s->bad)return 0;if(wfi_equal_raw(s,a,b,d+1))return 1;
    if(a&&a->kind!=WFI_CONS)return 0;
    if(b&&b->kind!=WFI_CONS)return 0;
    if(a&&wfi_flex_ctx(a->a)){
        /* Deterministic shortest prefix first. Every unsuccessful branch is
         * transactional, including all metavariable bindings. */
        for(p=b;;p=p->b,++n){
            wfi_change *trail=s->trail;wfi_block *mark=s->arena.top;
            part=wfi_prefix(s,b,n,d+1);
            if(!s->bad&&wfi_bind_meta(s,a->a,part,d+1)&&wfi_unify_list(s,a->b,p,d+1))return 1;
            wfi_untrail(s,trail);wfi_arena_rewind(&s->arena,mark);
            if(s->bad||!p)break;
        }return 0;
    }
    if(b&&wfi_flex_ctx(b->a))return wfi_unify_list(s,b,a,d+1);
    if(!a||!b)return 0;
    if(wfi_ctx(a->a)||wfi_ctx(b->a)){if(a->a!=b->a)return 0;}
    else if(!wfi_unify(s,a->a,b->a,d+1))return 0;
    return wfi_unify_list(s,a->b,b->b,d+1);
}
/* Restricted higher-order matching: ?f applied to distinct bound variables
 * may be instantiated with a lambda abstraction over exactly those variables.
 * Other non-pattern applications require explicit arguments. */
static inline wfi_term *wfi_abstract(wfi_state *s,wfi_term *t,wfi_term **args,size_t count,size_t level,unsigned d){
    wfi_term *a,*b,*n;t=wfi_deref(t);if(!t||!wfi_tick(s,d))return t;
    if(t->kind==WFI_BOUND){if(t->index<level)return t;for(size_t i=0;i<count;++i)if(t->index-level==args[i]->index){n=wfi_node(s,WFI_BOUND,NULL,NULL);if(n){n->type=t->type;n->index=level+count-1-i;}return n;}return NULL;}
    if(t->kind==WFI_RIGID||t->kind==WFI_META)return t;
    a=wfi_abstract(s,t->a,args,count,level+(size_t)wfi_binder(t->kind),d+1);if(t->a&&!a)return NULL;
    b=wfi_abstract(s,t->b,args,count,level,d+1);if(t->b&&!b)return NULL;return wfi_rebuild(s,t,a,b);
}
static inline int wfi_pattern(wfi_state *s,wfi_term *lhs,wfi_term *rhs,unsigned d){
    wfi_term *args[WFI_MAX_DEPTH],*p=lhs,*h,*body,*n,*ty;size_t count=0;
    if(!wfi_tick(s,d))return 0;
    while(p&&p->kind==WFI_APP){if(count==WFI_MAX_DEPTH||!p->b||p->b->kind!=WFI_BOUND)return 0;args[count++]=p->b;p=p->a;}
    h=wfi_deref(p);if(!count||!h||h->kind!=WFI_META||h->assigned||wfi_ctx(h))return 0;
    for(size_t i=0;i<count/2;++i){p=args[i];args[i]=args[count-1-i];args[count-1-i]=p;}
    for(size_t i=0;i<count;++i)for(size_t j=0;j<i;++j)if(args[i]->index==args[j]->index)return 0;
    body=wfi_abstract(s,rhs,args,count,0,d+1);if(!body)return 0;
    ty=h->type;for(size_t i=0;i<count;++i){if(!ty||ty->kind!=WFF_IMPL)return 0;if(args[i]->type&&!wfi_same_type(args[i]->type,ty->a))return 0;ty=ty->b;}
    for(size_t i=count;i>0;--i){n=wfi_node(s,WFF_LAMBDA,body,NULL);if(!n)return 0;n->type=args[i-1]->type;body=n;}
    return wfi_bind_meta(s,h,body,d+1);
}
static inline int wfi_unify(wfi_state *s,wfi_term *a,wfi_term *b,unsigned d){
    if(!wfi_tick(s,d))return 0;
    a=wfi_norm(s,a,d+1);b=wfi_norm(s,b,d+1);if(s->bad)return 0;
    if(wfi_equal_raw(s,a,b,d+1))return 1;
    if(!a||!b)return 0;
    if(a->kind==WFI_META&&!wfi_ctx(a))return wfi_bind_meta(s,a,b,d+1);
    if(b->kind==WFI_META&&!wfi_ctx(b))return wfi_bind_meta(s,b,a,d+1);
    if(a->kind==WFF_SEQUENT&&b->kind==WFF_SEQUENT)return wfi_unify_list(s,a->a,b->a,d+1)&&wfi_unify_list(s,a->b,b->b,d+1);
    /* Try structural application matching first, then a pattern abstraction. */
    if(a->kind==WFI_APP||b->kind==WFI_APP){
        wfi_block *mark=s->arena.top;wfi_change *trail=s->trail;
        if(a->kind==WFI_APP&&b->kind==WFI_APP&&wfi_unify(s,a->a,b->a,d+1)&&wfi_unify(s,a->b,b->b,d+1))return 1;
        wfi_untrail(s,trail);wfi_arena_rewind(&s->arena,mark);if(s->bad)return 0;
        if(wfi_pattern(s,a,b,d+1))return 1;
        wfi_untrail(s,trail);wfi_arena_rewind(&s->arena,mark);if(s->bad)return 0;
        return wfi_pattern(s,b,a,d+1);
    }
    if(a->kind==WFI_RIGID||b->kind==WFI_RIGID||a->kind==WFI_BOUND||b->kind==WFI_BOUND)return 0;
    if(a->kind!=b->kind||a->kind==WFF_NAME||a->kind==WFF_NUMBER)return 0;
    if(wfi_binder(a->kind)&&!wfi_same_type(a->type,b->type))return 0;
    return wfi_unify(s,a->a,b->a,d+1)&&wfi_unify(s,a->b,b->b,d+1);
}
static inline wfi_rule *wfi_lookup(wfi_state *s,wfi_slice name){for(wfi_rule *r=s->rules;r;r=r->next)if(wfi_slice_eq(name,r->name))return r;return NULL;}
static inline wfi_rule *wfi_make_rule(wfi_state *s,const wfi_instruction *ins){
    const wff_node *p;const wfi_parsed_list *q;size_t i;wfi_rule *r=(wfi_rule*)wfi_mem(s,1,sizeof *r);if(!r)return NULL;
    if(ins->name.len>=6&&!memcmp(ins->name.text,"__wfi_",6)){wfi_set_bad(s,"reserved rule-name prefix __wfi_");return NULL;}
    r->name=wfi_str(s,ins->name.text,ins->name.len);
    for(p=ins->parameters;p&&p->kind==WFF_LAMBDA;p=p->left)++r->parameter_count;
    for(q=ins->premises;q;q=q->next)++r->premise_count;
    if(r->parameter_count>WFI_MAX_DEPTH||r->premise_count>WFI_MAX_DEPTH){wfi_set_bad(s,"too many parameters or premises");return NULL;}
    r->parameters=(wfi_term**)wfi_mem(s,r->parameter_count,sizeof *r->parameters);r->premises=(wfi_term**)wfi_mem(s,r->premise_count,sizeof *r->premises);if(s->bad)return NULL;
    for(p=ins->parameters,i=0;p&&p->kind==WFF_LAMBDA;p=p->left,++i){
        wfi_term *t=wfi_node(s,WFI_RIGID,NULL,NULL);if(!t)return NULL;t->type=wfi_type_from(s,p->type_node,0);t->name=wfi_str(s,p->text,p->len);if(s->bad)return NULL;
        if(!strcmp(t->name,"_")){wfi_set_bad(s,"'_' is reserved for omitted arguments");return NULL;}
        for(size_t j=0;j<i;++j)if(!strcmp(t->name,r->parameters[j]->name)){wfi_set_bad(s,"duplicate parameter");return NULL;}
        r->parameters[i]=t;
    }
    for(q=ins->premises,i=0;q;q=q->next,++i){r->premises[i]=wfi_convert(s,q->node,r,NULL,0,0);if(!wfi_check_seq(s,r->premises[i])){wfi_set_bad(s,"invalid premise sort");return NULL;}}
    r->conclusion=wfi_convert(s,ins->conclusion,r,NULL,0,0);if(!wfi_check_seq(s,r->conclusion)){wfi_set_bad(s,"invalid conclusion sort");return NULL;}
    return r;
}
static inline wfi_term *wfi_instantiate(wfi_state *s,wfi_term *t,const wfi_rule *r,wfi_term **args,unsigned d){
    wfi_term *a,*b;if(!t||!wfi_tick(s,d))return t;
    if(t->kind==WFI_RIGID){for(size_t i=0;i<r->parameter_count;++i)if(t==r->parameters[i])return args[i];return t;}
    a=wfi_instantiate(s,t->a,r,args,d+1);b=wfi_instantiate(s,t->b,r,args,d+1);return wfi_rebuild(s,t,a,b);
}
static inline wfi_goal_node *wfi_goal_new(wfi_state *s,wfi_term *t){wfi_goal_node *g=(wfi_goal_node*)wfi_mem(s,1,sizeof *g);if(g)g->sequent=t;return g;}
static inline wfi_goal_node *wfi_find_goal(wfi_state *s,wfi_goal_node *g,unsigned d){
    wfi_goal_node *p;if(!g||!wfi_tick(s,d))return NULL;if(!g->done)return g;
    for(size_t i=0;i<g->child_count;++i){p=wfi_find_goal(s,g->children[i],d+1);if(p||s->bad)return p;}return NULL;
}
static inline int wfi_resolved(wfi_state *s,wfi_term *t,unsigned d){
    t=wfi_deref(t);if(!t)return 1;if(!wfi_tick(s,d))return 0;if(t->kind==WFI_META)return 0;if(t->kind==WFI_RIGID)return 1;
    return wfi_resolved(s,t->a,d+1)&&wfi_resolved(s,t->b,d+1);
}
typedef struct wfi_closure {wfi_goal_node *goal;size_t premise;struct wfi_closure *next;} wfi_closure;
static inline void wfi_scan(wfi_state *s,wfi_goal_node *g,wfi_rule *r,wfi_closure **clos,size_t *open,int *resolved,unsigned d){
    if(!g||!wfi_tick(s,d))return;
    if(!g->done){
        for(size_t i=0;i<r->premise_count;++i){if(wfi_equal(s,g->sequent,r->premises[i])){wfi_closure *c=(wfi_closure*)wfi_mem(s,1,sizeof *c);if(c){c->goal=g;c->premise=i+1;c->next=*clos;*clos=c;}return;}if(s->bad)return;}
        ++*open;return;
    }
    if(g->rule)for(size_t i=0;i<g->rule->parameter_count;++i)if(!wfi_resolved(s,g->args[i],d+1))*resolved=0;
    for(size_t i=0;i<g->child_count;++i)wfi_scan(s,g->children[i],r,clos,open,resolved,d+1);
}
/* Verify a completed derivation using only explicit instances, equality and
 * declared premises. This pass never assigns a metavariable. */
static inline int wfi_verify_node(wfi_state *s,const wfi_goal_node *g,const wfi_rule *owner,unsigned d){
    const wfi_rule *r;wfi_term *t,*a;
    if(!g||!g->done||!wfi_tick(s,d))return 0;
    t=wfi_norm(s,g->sequent,d+1);
    if(!wfi_check_seq(s,t)||!wfi_resolved(s,t,d+1))return 0;
    if(g->assumption){
        return !g->rule&&!g->child_count&&g->assumption<=owner->premise_count&&
            wfi_equal(s,t,owner->premises[g->assumption-1]);
    }
    r=g->rule;
    if(!r||r->premise_count!=g->child_count)return 0;
    if(wfi_lookup(s,(wfi_slice){r->name,strlen(r->name)})!=r)return 0;
    for(size_t i=0;i<r->parameter_count;++i){
        a=wfi_norm(s,g->args[i],d+1);
        if(!wfi_resolved(s,a,d+1))return 0;
        if(wfi_ctx(r->parameters[i])){
            wfi_term *f=wfi_type_named(s,"formula");
            for(wfi_term *p=a;p;p=p->b){
                if(!wfi_tick(s,d+1)||p->kind!=WFI_CONS||!p->a)return 0;
                if(!wfi_ctx(p->a)&&!wfi_check_sort(s,p->a,f,d+1))return 0;
            }
        }else if(!wfi_check_sort(s,a,r->parameters[i]->type,d+1))return 0;
    }
    a=wfi_instantiate(s,r->conclusion,r,g->args,d+1);
    if(!wfi_equal(s,t,a))return 0;
    for(size_t i=0;i<r->premise_count;++i){
        a=wfi_instantiate(s,r->premises[i],r,g->args,d+1);
        if(!g->children[i]||!wfi_equal(s,a,g->children[i]->sequent)||
           !wfi_verify_node(s,g->children[i],owner,d+1))return 0;
    }
    return !s->bad;
}
static inline int wfi_finish(wfi_state *s){
    wfi_closure *clos=NULL;size_t open=0;int resolved=1;
    wfi_scan(s,s->root,s->active,&clos,&open,&resolved,0);
    if(!open&&!resolved)wfi_set_bad(s,"proof has unresolved rule parameters; supply explicit arguments");
    if(s->bad)return 0;
    for(wfi_closure *p=clos;p;p=p->next){p->goal->assumption=p->premise;p->goal->done=1;}
    if(!open){
        if(!wfi_verify_node(s,s->root,s->active,0)){
            for(wfi_closure *p=clos;p;p=p->next){p->goal->assumption=0;p->goal->done=0;}
            wfi_set_bad(s,"completed proof failed explicit-instance verification");return 0;
        }
        s->active->proof=s->root;s->active->next=s->rules;s->rules=s->active;s->active=NULL;
    }
    return 1;
}
/* Apply one rule to the first open goal. The caller rolls back allocation
 * and the trail on failure. Only the target node is mutated before commit. */
static inline int wfi_apply_instruction(wfi_state *s,const wfi_instruction *ins){
    const wff_node *n=ins->application,*p=NULL;wfi_rule *r;wfi_goal_node *g;wfi_goal_node old,replacement={0};wfi_term **args,*concl,*v,*a;size_t i;
    if(!s->active){wfi_set_bad(s,"no active lemma");return 0;}
    if(n->kind==WFF_CALL){p=n->right;n=n->left;}
    r=wfi_lookup(s,(wfi_slice){n->text,n->len});if(!r){wfi_set_bad(s,"unknown or unproved rule");return 0;}
    g=wfi_find_goal(s,s->root,0);if(!g){wfi_set_bad(s,"no open goal");return 0;}
    args=(wfi_term**)wfi_mem(s,r->parameter_count,sizeof *args);if(!args)return 0;
    for(i=0;i<r->parameter_count;++i){
        v=wfi_node(s,WFI_META,NULL,NULL);if(!v)return 0;v->type=r->parameters[i]->type;v->name=r->parameters[i]->name;args[i]=v;
        if(p){
            if(!(p->kind==WFF_NAME&&wfi_slice_eq((wfi_slice){p->text,p->len},"_"))){
                if(wfi_ctx(v))a=wfi_context_from(s,p,s->active,NULL,NULL,0);
                else a=wfi_convert(s,p,s->active,NULL,0,0);
                if(s->bad||!wfi_bind_meta(s,v,a,0)){wfi_set_bad(s,"invalid explicit rule argument");return 0;}
            }p=p->next;
        }
    }
    if(p){wfi_set_bad(s,"too many rule arguments");return 0;}
    concl=wfi_instantiate(s,r->conclusion,r,args,0);
    if(s->bad||!wfi_unify(s,concl,g->sequent,0)){wfi_set_bad(s,"rule conclusion does not match the current goal");return 0;}
    /* Check the actual normalized instance and corresponding goals. */
    concl=wfi_norm(s,concl,0);if(!wfi_check_seq(s,concl)||!wfi_equal(s,concl,g->sequent)){wfi_set_bad(s,"invalid rule instance");return 0;}
    replacement.sequent=g->sequent;replacement.rule=r;replacement.args=args;replacement.done=1;replacement.child_count=r->premise_count;
    replacement.children=(wfi_goal_node**)wfi_mem(s,r->premise_count,sizeof *replacement.children);if(!replacement.children)return 0;
    for(i=0;i<r->premise_count;++i){a=wfi_instantiate(s,r->premises[i],r,args,0);a=wfi_norm(s,a,0);if(!wfi_check_seq(s,a)){wfi_set_bad(s,"invalid instantiated premise");return 0;}replacement.children[i]=wfi_goal_new(s,a);if(!replacement.children[i])return 0;}
    old=*g;*g=replacement;if(!wfi_finish(s)){*g=old;return 0;}return 1;
}

static inline wfi_result wfi_run(wfi_state *,const char *,size_t,wfi_error *);
static inline wfi_result wfi_exec(wfi_state *s,const wfi_instruction *ins,wfi_error *error){
    wfi_rule *rules,*active,*r;wfi_goal_node *root;wfi_change *trail;wfi_block *mark;wfi_result ir;const char *why;wfi_error ie={0,NULL};
    if(!s||!ins)return wfi_fail(error,0,"null state or instruction",WFI_ERROR);
    if(error)*error=(wfi_error){0,NULL};
    s->bad=0;s->why=NULL;s->work=0;s->arena.failed=0;
    rules=s->rules;active=s->active;root=s->root;trail=s->trail;mark=s->arena.top;
    if(ins->kind!=WFI_APPLY&&s->active){wfi_set_bad(s,"finish the active lemma before a new declaration");goto fail;}
    switch(ins->kind){
    case WFI_IMPORT:
        if(!s->importer){wfi_set_bad(s,"no import resolver; configure wfi_set_importer or use wfi_run_file");goto fail;}
        if(s->import_depth>=WFI_MAX_IMPORT_DEPTH){wfi_set_bad(s,"import depth exceeded (possible cycle)");goto fail;}
        ++s->import_depth;ir=s->importer(s,ins->name,s->userdata,&ie);--s->import_depth;
        if(ir!=WFI_OK||s->active||s->bad){wfi_set_bad(s,ie.message?ie.message:"failed or incomplete import");goto fail;}break;
    case WFI_AXIOM:case WFI_LEMMA:
        if(wfi_lookup(s,ins->name)){wfi_set_bad(s,"duplicate rule name");goto fail;}
        r=wfi_make_rule(s,ins);if(!r||s->bad)goto fail;
        if(ins->kind==WFI_AXIOM){r->next=s->rules;s->rules=r;}
        else{s->active=r;s->root=wfi_goal_new(s,r->conclusion);if(!s->root||!wfi_finish(s))goto fail;}
        break;
    case WFI_APPLY:if(!wfi_apply_instruction(s,ins))goto fail;break;
    default:wfi_set_bad(s,"invalid instruction kind");goto fail;
    }
    return WFI_OK;
fail:
    why=s->why?s->why:"instruction failed";wfi_untrail(s,trail);wfi_arena_rewind(&s->arena,mark);
    s->rules=rules;s->active=active;s->root=root;s->bad=0;s->why=NULL;return wfi_fail(error,ins->start,why,WFI_ERROR);
}
/* Replay a document or prefix. Completed instructions remain committed on
 * failure. EOF with an open lemma is valid; use wfi_complete for check mode. */
static inline wfi_result wfi_run(wfi_state *s,const char *src,size_t len,wfi_error *error){
    const char *p=src,*end;size_t off=0;wfi_result r;wfi_arena a={0};wfi_instruction ins;
    if(!s||(!src&&len))return wfi_fail(error,0,"null input/state",WFI_ERROR);
    if(!len){if(error)*error=(wfi_error){0,NULL};return WFI_OK;}
    while(off<len){r=wfi_read(p,len-off,&end,&a,&ins,error);if(r==WFI_EOF){wfi_arena_clear(&a);return WFI_OK;}if(r==WFI_OK)r=wfi_exec(s,&ins,error);wfi_arena_clear(&a);if(r!=WFI_OK){if(error)error->offset+=off;return r;}off+=(size_t)(end-p);p=end;}
    return WFI_OK;
}
static inline int wfi_complete(const wfi_state *s){return s&&s->active==NULL;}
static inline size_t wfi_count_goals(const wfi_goal_node *n){size_t count=0;if(!n)return 0;if(!n->done)return 1;for(size_t i=0;i<n->child_count;++i)count+=wfi_count_goals(n->children[i]);return count;}
static inline size_t wfi_goal_count(const wfi_state *s){return s&&s->active?wfi_count_goals(s->root):0;}
static inline const wfi_goal_node *wfi_nth_goal(const wfi_goal_node *n,size_t *i){const wfi_goal_node *p;if(!n)return NULL;if(!n->done){if(!*i)return n;--*i;return NULL;}for(size_t j=0;j<n->child_count;++j){p=wfi_nth_goal(n->children[j],i);if(p)return p;}return NULL;}
static inline const wfi_goal_node *wfi_goal(const wfi_state *s,size_t i){return s&&s->active?wfi_nth_goal(s->root,&i):NULL;}
static inline size_t wfi_rule_count(const wfi_state *s){size_t i=0;if(s)for(const wfi_rule *r=s->rules;r;r=r->next)++i;return i;}
static inline const wfi_rule *wfi_get_rule(const wfi_state *s,size_t i){const wfi_rule *r=s?s->rules:NULL;while(r&&i){r=r->next;--i;}return r;}
static inline const wfi_rule *wfi_find_rule(wfi_state *s,const char *name){return s&&name?wfi_lookup(s,(wfi_slice){name,strlen(name)}):NULL;}

/* Independently replay the explicit derivation of an already checked lemma.
 * Earlier referenced lemmas have themselves passed this check at admission. */
static inline wfi_result wfi_verify_proof(wfi_state *s,const char *name){
    const wfi_rule *r=wfi_find_rule(s,name);wfi_block *mark;int ok;
    if(!r||!r->proof)return WFI_ERROR;
    mark=s->arena.top;s->work=0;s->bad=0;s->why=NULL;
    ok=wfi_verify_node(s,r->proof,r,0);
    wfi_arena_rewind(&s->arena,mark);s->bad=0;s->why=NULL;
    return ok?WFI_OK:WFI_ERROR;
}

/* Plain stdio import resolver. Relative paths are resolved relative to the
 * importing file; callback-based frontends may implement their own resolver.
 * No operating-system-specific APIs are required. */
#ifndef WFI_MAX_FILE_BYTES
#define WFI_MAX_FILE_BYTES (16u*1024u*1024u)
#endif
typedef struct wfi_file_context {const char *path;struct wfi_file_context *prev;} wfi_file_context;
/* The file resolver is scoped to the run_file call. Recursive imports use
 * the path passed down via userdata; no process-global working directory. */
static inline wfi_result wfi_run_file_impl(wfi_state *,const char *,wfi_error *);
static inline wfi_result wfi_file_import(wfi_state *s,wfi_slice path,void *data,wfi_error *err){
    wfi_file_context *c=(wfi_file_context*)data;size_t prefix=0;char *p;wfi_result r;
    if(c&&c->path&&path.len&&path.text[0]!='/'){const char *slash=strrchr(c->path,'/');if(slash)prefix=(size_t)(slash+1-c->path);}
    if(path.len>SIZE_MAX-prefix-1)return wfi_fail(err,0,"import path too long",WFI_ERROR);
    p=(char*)malloc(prefix+path.len+1);if(!p)return wfi_fail(err,0,"out of memory",WFI_ERROR);
    if(prefix)memcpy(p,c->path,prefix);
    memcpy(p+prefix,path.text,path.len);p[prefix+path.len]=0;
    r=wfi_run_file_impl(s,p,err);free(p);return r;
}
static inline wfi_result wfi_run_file_impl(wfi_state *s,const char *path,wfi_error *err){
    FILE *f;char *buf=NULL,*tmp;size_t n=0,cap=0,read;wfi_result r;void *prev=s->userdata;wfi_file_context local={path,NULL};
    f=fopen(path,"rb");if(!f)return wfi_fail(err,0,"cannot open input/import file",WFI_ERROR);
    for(;;){if(n==cap){size_t next=cap?cap*2:4096;if(next>WFI_MAX_FILE_BYTES+1u)next=WFI_MAX_FILE_BYTES+1u;if(next<=cap){r=wfi_fail(err,0,"input file too large",WFI_ERROR);goto done;}tmp=(char*)realloc(buf,next);if(!tmp){r=wfi_fail(err,0,"out of memory",WFI_ERROR);goto done;}buf=tmp;cap=next;}
        read=fread(buf+n,1,cap-n,f);n+=read;if(n>WFI_MAX_FILE_BYTES){r=wfi_fail(err,0,"input file too large",WFI_ERROR);goto done;}if(!read){if(ferror(f)){r=wfi_fail(err,0,"input read error",WFI_ERROR);goto done;}break;}}
    if(s->importer==wfi_file_import)s->userdata=&local;
    r=wfi_run(s,buf,n,err);s->userdata=prev;
done:free(buf);fclose(f);return r;
}
static inline wfi_result wfi_run_file(wfi_state *s,const char *path,wfi_error *err){
    wfi_result r;wfi_import_fn fn;void *data;if(!s||!path)return wfi_fail(err,0,"null state/path",WFI_ERROR);
    fn=s->importer;data=s->userdata;if(!fn){s->importer=wfi_file_import;s->userdata=NULL;}r=wfi_run_file_impl(s,path,err);s->importer=fn;s->userdata=data;return r;
}
/* Rendering is deliberately independent of the Wfflet pretty printer,
 * because unresolved metas and sequence splices aren't Wfflet AST nodes. */
static inline void wfi_print_type(FILE *f,const wfi_term *t){if(!t)return;if(t->kind==WFF_IMPL){fputc('(',f);wfi_print_type(f,t->a);fputs(" -> ",f);wfi_print_type(f,t->b);fputc(')',f);}else fputs(t->name?t->name:"?",f);}
static inline void wfi_print_term(FILE *,const wfi_term *);
static inline void wfi_print_sequent(FILE *,const wfi_term *);
static inline void wfi_print_context(FILE *f,const wfi_term *p){for(;p;p=p->b){wfi_print_term(f,p->a);if(p->b)fputs(", ",f);}}
static inline void wfi_print_term(FILE *f,const wfi_term *t){
    t=wfi_deref((wfi_term*)t);if(!t){fputs("__wfi_nil",f);return;}
    switch(t->kind){
    case WFI_RIGID:case WFF_NAME:case WFF_NUMBER:fputs(t->name,f);return;
    case WFI_META:fprintf(f,"?%s",t->name?t->name:"_");return;
    case WFI_BOUND:fprintf(f,"#%zu",t->index);return;
    case WFI_APP:fputc('(',f);wfi_print_term(f,t->a);fputs(")(",f);wfi_print_term(f,t->b);fputc(')',f);return;
    case WFF_LAMBDA:case WFF_FORALL:case WFF_EXISTS:case WFF_EPSILON:
        fputc('(',f);fputs(wff_spelling((wff_kind)t->kind),f);if(t->type){fputs(" : ",f);wfi_print_type(f,t->type);}fputs(". ",f);wfi_print_term(f,t->a);fputc(')',f);return;
    case WFF_EMPTY:fputs("()",f);return;
    case WFF_SEQUENT:fputc('(',f);wfi_print_sequent(f,t);fputc(')',f);return;
    case WFF_NOT:case WFF_NEG:fputc('(',f);fputs(wff_spelling((wff_kind)t->kind),f);fputc(' ',f);wfi_print_term(f,t->a);fputc(')',f);return;
    case WFI_CONS:wfi_print_context(f,t);return;
    default:fputc('(',f);wfi_print_term(f,t->a);fprintf(f," %s ",wff_spelling((wff_kind)t->kind));wfi_print_term(f,t->b);fputc(')',f);return;
    }
}
static inline void wfi_print_sequent(FILE *f,const wfi_term *t){
    if(t->a){wfi_print_context(f,t->a);fputc(' ',f);}
    fputs("|-",f);
    if(t->b){fputc(' ',f);wfi_print_context(f,t->b);}
}
static inline wfi_result wfi_print_goal(wfi_state *s,size_t i,FILE *f){
    const wfi_goal_node *g=wfi_goal(s,i);wfi_block *mark;wfi_term *n;int bad;
    if(!g||!f)return WFI_ERROR;
    mark=s->arena.top;s->work=0;s->bad=0;s->why=NULL;n=wfi_norm(s,g->sequent,0);bad=s->bad;
    if(!bad)wfi_print_sequent(f,n);
    wfi_arena_rewind(&s->arena,mark);s->bad=0;s->why=NULL;return bad||ferror(f)?WFI_ERROR:WFI_OK;
}
/* Emit raw sequents and ordinary comma expressions as context arguments.
 * Parentheses protect argument-list commas; an empty context is (). A
 * checker still needs the declared calculus and verified referenced lemmas. */
static inline void wfi_print_context_arg(FILE *f,const wfi_term *p){
    fputc('(',f);wfi_print_context(f,p);fputc(')',f);
}
static inline int wfi_export_node(wfi_state *s,const wfi_goal_node *g,FILE *f,size_t *number,size_t *out,unsigned d){
    size_t ids[WFI_MAX_DEPTH],id;wfi_term *seq,*a;if(!g||!g->done||!wfi_tick(s,d)||g->child_count>WFI_MAX_DEPTH)return 0;
    for(size_t i=0;i<g->child_count;++i)if(!wfi_export_node(s,g->children[i],f,number,&ids[i],d+1))return 0;
    if(*number==SIZE_MAX)return 0;
    id=++*number;seq=wfi_norm(s,g->sequent,d+1);if(s->bad||!seq||!wfi_resolved(s,seq,d+1))return 0;
    fprintf(f,"%zu: ",id);wfi_print_sequent(f,seq);fputs(" @ ",f);
    if(g->assumption){fprintf(f,"__wfi_premise(%zu);\n",g->assumption);}
    else if(g->rule){
        fprintf(f,"%s(",g->rule->name);for(size_t i=0;i<g->child_count;++i)fprintf(f,"%zu,",ids[i]);fputs("__wfi_args(",f);
        for(size_t i=0;i<g->rule->parameter_count;++i){if(i)fputc(',',f);a=wfi_norm(s,g->args[i],d+1);if(!wfi_resolved(s,a,d+1))return 0;if(wfi_ctx(g->args[i]))wfi_print_context_arg(f,a);else wfi_print_term(f,a);}
        fputs("));\n",f);
    }else return 0;
    *out=id;return !ferror(f)&&!s->bad;
}
static inline wfi_result wfi_export_proof(wfi_state *s,const char *lemma_name,FILE *out){
    const wfi_rule *r=wfi_find_rule(s,lemma_name);wfi_block *mark;size_t number=0,last=0;int ok;if(!r||!r->proof||!out||wfi_verify_proof(s,lemma_name)!=WFI_OK)return WFI_ERROR;
    mark=s->arena.top;s->work=0;s->bad=0;s->why=NULL;ok=wfi_export_node(s,r->proof,out,&number,&last,0);wfi_arena_rewind(&s->arena,mark);s->bad=0;s->why=NULL;return ok?WFI_OK:WFI_ERROR;
}

/* API quick start:
 *   wfi_state *s = wfi_new();
 *   wfi_error err;
 *   if (wfi_run_file(s, "example.wff", &err) != WFI_OK) ...;
 *   for (size_t i=0; i<wfi_goal_count(s); ++i) {
 *       wfi_print_goal(s, i, stdout); puts("");
 *   }
 *   if (wfi_complete(s)) wfi_export_proof(s,"example",stdout);
 *   wfi_free(s);
 *
 * Incremental: wfi_arena a = {0}; wfi_read(...,&a,&ins,&err);
 * wfi_exec(s,&ins,&err); wfi_arena_clear(&a); Source slices and ASTs need
 * only survive exec. wfi_run replays completed instructions and accepts an
 * unfinished lemma at EOF; strict file checking also tests wfi_complete.
 * wfi_exec is transactional. The parser/interpreter allocate using standard
 * C malloc/calloc/free; Wfflet ASTs are parsed into caller-owned arenas.
 *
 * Limitations: ordered contexts (not multisets); deterministic, incomplete
 * context splitting; structural unification and restricted higher-order
 * patterns (explicit lambda arguments for general higher-order matching);
 * opaque undeclared object symbols, no full signature/type inference;
 * explicit ctx arguments accept comma trees, (), formulas, or context
 * parameters; no Wfflet explicit substitution AST inside an expression.
 * User-provided axioms define the trusted theory. Export is a postorder
 * Wffproof-syntax trace with raw sequents, premise indices, and explicit
 * rule arguments (context arguments use comma expressions); derived rule
 * references require their verified
 * declarations/proofs. The stock Wffproof checker cannot check this new
 * theory without a corresponding rule registry. Do not equate syntactic
 * certificate parsing with verification by that checker.
 */
#endif /* WFFINFER_H */
