#ifndef WFFLET_SUBST_H
#define WFFLET_SUBST_H

#include "../wfflet.h"
#include <stdint.h>

/* Example-only implementation shared by subst.c and lambda.c.
   Parsing creates substitution nodes without evaluating them. */
/* Capture-avoiding substitution. All storage is supplied by the caller.
   New nodes borrow original text or use the supplied text arena for fresh names
   and shifted indices. The input and output node arenas must not overlap. */
typedef enum { WFF_EVAL_OK, WFF_EVAL_NOSPACE, WFF_EVAL_INVALID } wff_eval_status;
typedef struct {
    const wff_node *source;
    wff_node *arena;
    size_t cap, used;
    char *text;
    size_t text_cap, text_used, serial;
    wff_eval_status status;
} wff_eval;
typedef struct wff_rename {
    const wff_node *old, *new;
    const struct wff_rename *parent;
} wff_rename;

static inline int wff_same_text(const wff_node *a, const wff_node *b) {
    return a->text && b->text && a->len == b->len && !memcmp(a->text, b->text, a->len);
}
static inline int wff_index_value(const wff_node *n, size_t *value) {
    size_t i = 0, v = 0;
    if (!n->text || !n->len) return 0;
    if (n->text[0] == '#') ++i;
    if (i == n->len) return 0;
    for (; i < n->len; ++i) {
        unsigned d = (unsigned)(n->text[i] - '0');
        if (d > 9 || v > (SIZE_MAX - d) / 10) return 0;
        v = 10 * v + d;
    }
    *value = v; return 1;
}
static inline wff_node *wff_eval_fail(wff_eval *e, wff_eval_status status) {
    if (e->status == WFF_EVAL_OK) e->status = status;
    return NULL;
}
static inline wff_node *wff_eval_shell(wff_eval *e, const wff_node *n) {
    wff_node *r;
    if (e->used == e->cap) return wff_eval_fail(e, WFF_EVAL_NOSPACE);
    r = &e->arena[e->used++]; *r = *n;
    r->left = r->right = r->next = r->type_node = NULL;
    return r;
}
static inline wff_node *wff_eval_type(wff_eval *e, const wff_node *n) {
    wff_node *r = wff_eval_shell(e, n);
    if (!r) return NULL;
    if (n->left && !(r->left = wff_eval_type(e, n->left))) return NULL;
    if (n->right && !(r->right = wff_eval_type(e, n->right))) return NULL;
    return r;
}
static inline int wff_eval_text(wff_eval *e, wff_node *n, const char *s, size_t len) {
    if (len >= e->text_cap - e->text_used) {
        wff_eval_fail(e, WFF_EVAL_NOSPACE); return 0;
    }
    n->text = e->text + e->text_used; n->len = len;
    memcpy(e->text + e->text_used, s, len);
    e->text[e->text_used + len] = '\0'; e->text_used += len + 1;
    return 1;
}
static inline int wff_has_name(const wff_node *n, const wff_node *name) {
    return n && (wff_same_text(n, name) || wff_has_name(n->left, name) ||
        wff_has_name(n->right, name) || wff_has_name(n->next, name));
}
static inline int wff_free_name(const wff_node *n, const wff_node *name) {
    if (!n) return 0;
    if (wff_is_binder(n->kind) && wff_same_text(n, name)) return wff_free_name(n->next, name);
    return (n->kind == WFF_NAME && wff_same_text(n, name)) ||
        wff_free_name(n->left, name) || wff_free_name(n->right, name) ||
        wff_free_name(n->next, name);
}
static inline int wff_fresh_name(wff_eval *e, wff_node *n) {
    char buf[64];
    wff_node name = {.kind = WFF_NAME, .text = buf};
    do {
        name.len = (size_t)snprintf(buf, sizeof buf, "_w%zu", e->serial++);
    } while (wff_has_name(e->source, &name));
    return wff_eval_text(e, n, buf, name.len);
}
static inline int wff_same_target(const wff_node *a, const wff_node *b) {
    size_t x, y;
    if (a->kind != b->kind) return 0;
    if (a->kind == WFF_NAME) return wff_same_text(a, b);
    return a->kind == WFF_INDEX && wff_index_value(a, &x) && wff_index_value(b, &y) && x == y;
}
static inline wff_node *wff_eval_walk(wff_eval *e, const wff_node *n, const wff_node *rules,
                                    const wff_rename *env, size_t depth, size_t shift);

/* Match free references only. Replacements are copied without reapplying rules. */
static inline wff_node *wff_eval_ref(wff_eval *e, const wff_node *n, const wff_node *rules,
                                   const wff_rename *env, size_t depth, size_t shift) {
    const wff_node *b;
    wff_node *r;
    size_t i = 0, target;
    if (n->kind == WFF_NAME) {
        for (; env; env = env->parent) {
            if (wff_same_text(n, env->old)) {
                if (!(r = wff_eval_shell(e, n))) return NULL;
                r->text = env->new->text; r->len = env->new->len; return r;
            }
        }
        for (b = rules; b; b = b->next)
            if (wff_same_target(n, b->left))
                return wff_eval_walk(e, b->right, NULL, NULL, 0, depth);
    } else if (rules || shift) {
        if (!wff_index_value(n, &i)) return wff_eval_fail(e, WFF_EVAL_INVALID);
        if (i >= depth)
            for (b = rules; b; b = b->next)
                if (b->left->kind == WFF_INDEX && wff_index_value(b->left, &target) &&
                    target == i - depth)
                    return wff_eval_walk(e, b->right, NULL, NULL, 0, depth);
    }
    if (!(r = wff_eval_shell(e, n))) return NULL;
    if (n->kind == WFF_INDEX && shift && i >= depth) {
        char buf[64];
        size_t len;
        if (i > SIZE_MAX - shift) return wff_eval_fail(e, WFF_EVAL_INVALID);
        len = (size_t)snprintf(buf, sizeof buf, "%s%zu", n->text[0] == '#' ? "#" : "", i + shift);
        if (!wff_eval_text(e, r, buf, len)) return NULL;
    }
    return r;
}
static inline wff_node *wff_eval_subst_node(wff_eval *e, const wff_node *n) {
    const wff_node *a, *b;
    wff_node *base, *rules = NULL, **tail = &rules, *r;
    size_t i;
    if (!n->left || !(base = wff_eval_walk(e, n->left, NULL, NULL, 0, 0))) return NULL;
    for (a = n->right; a; a = a->next) {
        if (a->kind != WFF_BINDING || !a->left || !a->right ||
            (a->left->kind != WFF_NAME &&
             (a->left->kind != WFF_INDEX || !wff_index_value(a->left, &i))))
            return wff_eval_fail(e, WFF_EVAL_INVALID);
        for (b = rules; b; b = b->next)
            if (wff_same_target(a->left, b->left)) return wff_eval_fail(e, WFF_EVAL_INVALID);
        if (!(r = wff_eval_shell(e, a)) ||
            !(r->left = wff_eval_shell(e, a->left)) ||
            !(r->right = wff_eval_walk(e, a->right, NULL, NULL, 0, 0))) return NULL;
        *tail = r; tail = &r->next;
    }
    return rules ? wff_eval_walk(e, base, rules, NULL, 0, 0) : base;
}
static inline wff_node *wff_eval_walk(wff_eval *e, const wff_node *n, const wff_node *rules,
                                    const wff_rename *env, size_t depth, size_t shift) {
    wff_node *r, **tail;
    const wff_node *a;
    if (n->kind == WFF_SUBST) return wff_eval_subst_node(e, n);
    if (n->kind == WFF_NAME || n->kind == WFF_INDEX)
        return wff_eval_ref(e, n, rules, env, depth, shift);
    if (!(r = wff_eval_shell(e, n))) return NULL;
    if (n->type_node && !(r->type_node = wff_eval_type(e, n->type_node))) return NULL;
    if (wff_is_binder(n->kind)) {
        wff_rename bound = {n, r, env};
        for (a = rules; n->text && a; a = a->next) {
            if (wff_free_name(a->right, n)) {
                if (!wff_fresh_name(e, r)) return NULL;
                break;
            }
        }
        r->left = wff_eval_walk(e, n->left, rules, &bound, depth + 1, shift);
        return r->left ? r : NULL;
    }
    if (n->kind == WFF_CALL) {
        if (!(r->left = wff_eval_walk(e, n->left, rules, env, depth, shift))) return NULL;
        tail = &r->right;
        for (a = n->right; a; a = a->next) {
            if (!(*tail = wff_eval_walk(e, a, rules, env, depth, shift))) return NULL;
            tail = &(*tail)->next;
        }
    } else if (n->kind == WFF_SEQUENT) {
        tail = &r->left;
        for (a = n->left; a; a = a->next) {
            if (!(*tail = wff_eval_walk(e, a, rules, env, depth, shift))) return NULL;
            tail = &(*tail)->next;
        }
        tail = &r->right;
        for (a = n->right; a; a = a->next) {
            if (!(*tail = wff_eval_walk(e, a, rules, env, depth, shift))) return NULL;
            tail = &(*tail)->next;
        }
    } else {
        if (n->left && !(r->left = wff_eval_walk(e, n->left, rules, env, depth, shift))) return NULL;
        if (n->right && !(r->right = wff_eval_walk(e, n->right, rules, env, depth, shift))) return NULL;
    }
    return r;
}

/* Evaluate substitutions recursively. The node arena includes intermediates.
   Retry with larger arenas on WFF_EVAL_NOSPACE. Named and numeric targets
   address free names and free indices respectively; no binder is removed. */
static inline wff_node *wff_eval_substitutions(const wff_node *root, wff_node *arena, size_t cap,
            char *text, size_t text_cap, wff_eval_status *status) {
    wff_eval e = {.source = root, .arena = arena, .cap = cap, .text = text, .text_cap = text_cap};
    wff_node *r = root ? wff_eval_walk(&e, root, NULL, NULL, 0, 0) : NULL;
    if (!r && e.status == WFF_EVAL_OK) e.status = WFF_EVAL_INVALID;
    if (status) *status = e.status;
    return r;
}
/* Apply a single substitution without constructing a parsed substitution node. */
static inline wff_node *wff_substitute(const wff_node *expr, const wff_node *target,
            const wff_node *replacement, wff_node *arena, size_t cap,
            char *text, size_t text_cap, wff_eval_status *status) {
    wff_node binding = {.kind = WFF_BINDING, .left = (wff_node *)target, .right = (wff_node *)replacement};
    wff_node subst = {.kind = WFF_SUBST, .left = (wff_node *)expr, .right = &binding};
    return wff_eval_substitutions(&subst, arena, cap, text, text_cap, status);
}

#endif
