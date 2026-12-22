#ifndef WFFLET_CLI_TYPECHECK_H
#define WFFLET_CLI_TYPECHECK_H

#include "wffprint.h"
#include <stdint.h>
#include <stdlib.h>

/* Type inference, adapted from Wfflet's MIT-licensed typecheck example. */
/* Simply typed unification: sorts, variables, and function types. */
typedef struct ty {
    struct ty *parent, *next, *domain, *codomain;
    const char *tag; /* concrete sort, explicit 'a, or NULL for a fresh variable */
    size_t len;
    char generated[64];
    wff_node view;
} ty;

typedef struct symbol {
    struct symbol *next;
    const wff_node *name;
    ty *type;
} symbol;

typedef struct scope {
    const struct scope *parent;
    const wff_node *binder;
    ty *type;
} scope;

typedef struct {
    wff_node *arena;
    ty **bound, *types, *formula, *context, *bad_a, *bad_b;
    symbol *symbols;
    const char *error;
    const wff_node *where;
    size_t names;
} checker;

static int equal(const char *a, size_t al, const char *b, size_t bl) {
    return a && b && al == bl && !memcmp(a, b, al);
}
static ty *fail(checker *c, const char *message, const wff_node *where) {
    if (!c->error) {
        c->error = message;
        c->where = where;
    }
    return NULL;
}
static ty *fresh(checker *c, const char *tag, size_t len) {
    ty *t = calloc(1, sizeof *t);
    if (!t) return fail(c, "out of memory", NULL);
    t->tag = tag;
    t->len = len;
    t->parent = t;
    t->next = c->types;
    c->types = t;
    return t;
}
static ty *find_type(checker *c, const char *tag, size_t len) {
    ty *t;
    for (t = c->types; t; t = t->next)
        if (equal(t->tag, t->len, tag, len)) return t;
    return NULL;
}
static ty *arrow(checker *c, ty *a, ty *b) {
    ty *t;
    if (!a || !b || !(t = fresh(c, NULL, 0))) return NULL;
    t->domain = a;
    t->codomain = b;
    return t;
}
static ty *annotation(checker *c, const wff_node *n) {
    ty *t, *a, *b;
    if (!n) return fresh(c, NULL, 0);
    if (n->kind == WFF_IMPL) {
        a = annotation(c, n->left);
        b = annotation(c, n->right);
        return arrow(c, a, b);
    }
    t = find_type(c, n->text, n->len);
    return t ? t : fresh(c, n->text, n->len);
}
static ty *representative(ty *t) {
    while (t->parent != t) {
        t->parent = t->parent->parent;
        t = t->parent;
    }
    return t;
}
static int variable(ty *t) { return !t->domain && (!t->tag || t->tag[0] == '\''); }
static int occurs(ty *v, ty *t) {
    t = representative(t);
    return v == t || (t->domain && (occurs(v, t->domain) || occurs(v, t->codomain)));
}
static int unify(checker *c, ty *a, ty *b) {
    if (!a || !b) return 0;
    a = representative(a);
    b = representative(b);
    if (a == b) return 1;
    if (variable(a) && variable(b)) {
        if (!a->tag && b->tag)
            a->parent = b;
        else
            b->parent = a;
        return 1;
    }
    if (variable(a) || variable(b)) {
        if (!variable(a)) {
            ty *tmp = a;
            a = b;
            b = tmp;
        }
        if (occurs(a, b)) {
            fail(c, "infinite type (occurs check)", NULL);
            c->bad_a = a;
            c->bad_b = b;
            return 0;
        }
        a->parent = b;
        return 1;
    }
    if (a->domain && b->domain)
        return unify(c, a->domain, b->domain) && unify(c, a->codomain, b->codomain);
    if (!a->domain && !b->domain && equal(a->tag, a->len, b->tag, b->len)) return 1;
    fail(c, "incompatible types", NULL);
    c->bad_a = a;
    c->bad_b = b;
    return 0;
}

static const scope *lookup(const scope *e, const wff_node *n) {
    while (e && !equal(e->binder->text, e->binder->len, n->text, n->len))
        e = e->parent;
    return e;
}
static const scope *lookup_index(const scope *e, const wff_node *n) {
    size_t index;
    if (!wff_decimal(n, &index)) return NULL;
    while (e && index) {
        e = e->parent;
        --index;
    }
    return e;
}
/* Check duplicate targets without depending on the substitution evaluator. */
static int same_target(const wff_node *a, const wff_node *b, const scope *e) {
    const scope *v;
    if (a->kind != b->kind) return 0;
    if (a->kind == WFF_NAME) return equal(a->text, a->len, b->text, b->len);
    return a->kind == WFF_INDEX && (v = lookup_index(e, a)) && v == lookup_index(e, b);
}
static ty *symbol_type(checker *c, const wff_node *n) {
    symbol **p = &c->symbols, *s;
    for (; *p; p = &(*p)->next) {
        s = *p;
        if (equal(s->name->text, s->name->len, n->text, n->len)) return s->type;
    }
    if (!(s = calloc(1, sizeof *s))) return fail(c, "out of memory", n);
    *p = s;
    s->name = n;
    return s->type = fresh(c, NULL, 0);
}

static ty *infer(checker *c, const wff_node *n, const scope *e);
/* Context nodes check their own members. Other nodes are formulas. */
static int infer_context(checker *c, const wff_node *n, const scope *e) {
    ty *t = infer(c, n, e);
    return t && (n->kind == WFF_CONTEXT || unify(c, t, c->formula));
}

static ty *infer(checker *c, const wff_node *n, const scope *e) {
    const scope *v;
    const wff_node *a;
    ty *t, *u, *result;
    if (!n) return fail(c, "missing operand", NULL);
    switch (n->kind) {
    case WFF_NUMBER:
    case WFF_NEG:
    case WFF_ADD:
    case WFF_SUB:
    case WFF_MUL:
    case WFF_DIV:
    case WFF_MOD:
    case WFF_LT:
    case WFF_LE:
    case WFF_GT:
    case WFF_GE:
        if (!(t = fresh(c, NULL, 0))) return NULL;
        if (n->kind != WFF_NUMBER && !unify(c, infer(c, n->left, e), t)) return NULL;
        if (n->kind != WFF_NUMBER && n->kind != WFF_NEG && !unify(c, infer(c, n->right, e), t))
            return NULL;
        return n->kind == WFF_LT || n->kind == WFF_LE || n->kind == WFF_GT || n->kind == WFF_GE
                   ? c->formula
                   : t;
    case WFF_INDEX:
        v = lookup_index(e, n);
        return v ? v->type : fail(c, "unbound De Bruijn index", n);
    case WFF_NAME:
        v = lookup(e, n);
        return v ? v->type : symbol_type(c, n);
    case WFF_CALL:
        if (!(t = infer(c, n->left, e))) return NULL;
        for (a = n->right; a; a = a->next) {
            if (!(u = infer(c, a, e)) || !(result = fresh(c, NULL, 0)) ||
                !unify(c, t, arrow(c, u, result)))
                return NULL;
            t = result;
        }
        return t;
    case WFF_FORALL:
    case WFF_EXISTS:
    case WFF_EPSILON:
    case WFF_LAMBDA: {
        scope b = {e, n, annotation(c, n->type_node)};
        if (!b.type) return NULL;
        c->bound[n - c->arena] = b.type;
        if (n->kind == WFF_LAMBDA) return arrow(c, b.type, infer(c, n->left, &b));
        if (!unify(c, infer(c, n->left, &b), c->formula)) return NULL;
        return n->kind == WFF_EPSILON ? b.type : c->formula;
    }
    case WFF_CONTEXT:
        for (a = n->left; a; a = a->next)
            if (!infer_context(c, a, e)) return NULL;
        return c->context;
    case WFF_SEQUENT:
        return infer(c, n->left, e) && infer(c, n->right, e) ? c->formula : NULL;
    case WFF_SUBST:
        if (!(t = infer(c, n->left, e))) return NULL;
        for (a = n->right; a; a = a->next) {
            const wff_node *prev;
            for (prev = n->right; prev != a; prev = prev->next)
                if (same_target(prev->left, a->left, e))
                    return fail(c, "duplicate substitution target", a->left);
            if (!(u = infer(c, a->left, e)) || !(result = infer(c, a->right, e)) ||
                !unify(c, u, result))
                return NULL;
        }
        return t;
    case WFF_NOT:
        return unify(c, infer(c, n->left, e), c->formula) ? c->formula : NULL;
    case WFF_EQ:
    case WFF_NE:
        if (!(t = infer(c, n->left, e)) || !(u = infer(c, n->right, e))) return NULL;
        return unify(c, t, u) ? c->formula : NULL;
    case WFF_AND:
    case WFF_OR:
    case WFF_XOR:
    case WFF_IMPL:
    case WFF_IFF:
        if (!unify(c, infer(c, n->left, e), c->formula) ||
            !unify(c, infer(c, n->right, e), c->formula))
            return NULL;
        return c->formula;
    default:
        return fail(c, "unsupported expression", n);
    }
}

/* Unsolved types are printed as 'a, 'b, ..., 'z, 'a1, ... . */
static ty *display(checker *c, ty *t) {
    t = representative(t);
    if (!t->domain && !t->tag && !t->generated[0]) {
        do {
            size_t i = c->names++;
            if (i < 26)
                snprintf(t->generated, sizeof t->generated, "'%c", (int)('a' + i));
            else
                snprintf(t->generated, sizeof t->generated, "'%c%zu", (int)('a' + i % 26), i / 26);
        } while (find_type(c, t->generated, strlen(t->generated)));
    }
    return t;
}
/* Reuse the shared example type printer for inferred types too. */
static wff_node *type_view(checker *c, ty *t) {
    t = display(c, t);
    if (t->domain) {
        t->view.kind = WFF_IMPL;
        t->view.left = type_view(c, t->domain);
        t->view.right = type_view(c, t->codomain);
    } else {
        t->view.kind = WFF_NAME;
        t->view.text = t->tag ? t->tag : t->generated;
        t->view.len = t->tag ? t->len : strlen(t->generated);
    }
    return &t->view;
}
static void print_inferred_type(checker *c, ty *t) { wff_print_type(stdout, type_view(c, t)); }
static void annotate(checker *c, wff_node *n) {
    for (; n; n = n->next) {
        ty *t = c->bound[n - c->arena];
        if (t) n->type_node = type_view(c, t);
        annotate(c, n->left);
        annotate(c, n->right);
    }
}
static void print_signatures(checker *c) {
    symbol *s;
    for (s = c->symbols; s; s = s->next) {
        fwrite(s->name->text, 1, s->name->len, stdout);
        fputs(" : ", stdout);
        print_inferred_type(c, s->type);
        fputc('\n', stdout);
    }
}
static void cleanup(checker *c) {
    while (c->types) {
        ty *t = c->types;
        c->types = t->next;
        free(t);
    }
    while (c->symbols) {
        symbol *s = c->symbols;
        c->symbols = s->next;
        free(s);
    }
    free(c->bound);
}

static int wfflet_typecheck(size_t len, wff_node *arena, wff_node *root) {
    checker c = {.arena = arena};
    ty *t;
    int status = 1;
    if (len >= SIZE_MAX / sizeof *c.bound || !(c.bound = calloc(len + 1, sizeof *c.bound))) {
        fputs("Out of memory\n", stdout);
        return 1;
    }
    c.formula = fresh(&c, NULL, 0);
    c.context = fresh(&c, NULL, 0);
    t = c.formula && c.context ? infer(&c, root, NULL) : NULL;
    if (!t) {
        fprintf(stdout, "Type error: %s", c.error ? c.error : "unknown error");
        if (c.where && c.where->text) {
            fputs(" at ", stdout);
            fwrite(c.where->text, 1, c.where->len, stdout);
        }
        if (c.bad_a) {
            fputs(": ", stdout);
            print_inferred_type(&c, c.bad_a);
            fputs(" vs ", stdout);
            print_inferred_type(&c, c.bad_b);
        }
        fputc('\n', stdout);
        goto done;
    }
    annotate(&c, root);
    wff_print(stdout, root);
    putchar('\n');
    print_signatures(&c);
    fputs("type : ", stdout);
    print_inferred_type(&c, t);
    fputc('\n', stdout);
    status = 0;
done:
    cleanup(&c);
    return status;
}

#endif
