#include "io.h"
#include "subst.h"

/* Full normal-order beta reduction, with limits for potentially divergent terms. */
#ifndef LAMBDA_STEPS
#define LAMBDA_STEPS 10000
#endif
#ifndef LAMBDA_MEMORY
#define LAMBDA_MEMORY (64u * 1024u * 1024u)
#endif

/* Translate bound De Bruijn indices to fresh names, so beta reduction is
   ordinary capture-avoiding named substitution even for mixed notation. */
typedef struct scope {
    const struct scope *parent;
    wff_node original, *binder;
} scope;
typedef struct {
    const char *input;
    char *names;
    size_t serial, used;
    int indexed;
} setup;

static int has_index(const wff_node *n) {
    return n && (n->kind == WFF_INDEX || has_index(n->left) ||
                 has_index(n->right) || has_index(n->next));
}
static int prepare(setup *s, wff_node *n, const scope *e) {
    const scope *v;
    size_t i;
    wff_node *a;
    switch (n->kind) {
    case WFF_INDEX:
        if (!wff_index_value(n, &i)) return 0;
        for (v = e; v && i; v = v->parent) --i;
        if (!v) return 0;
        n->kind = WFF_NAME;
        n->text = v->binder->text; n->len = v->binder->len;
        return 1;
    case WFF_NAME:
        for (v = e; v && !wff_same_text(n, &v->original); v = v->parent) {}
        if (v) { n->text = v->binder->text; n->len = v->binder->len; }
        return 1;
    case WFF_CALL:
        if (!n->right || !prepare(s, n->left, e)) return 0;
        for (a = n->right; a; a = a->next)
            if (!prepare(s, a, e)) return 0;
        return 1;
    case WFF_LAMBDA: {
        scope b = {e, *n, n};
        if (n->type_node) return 0;
        if (s->indexed || !n->text) {
            char name[3 * sizeof(size_t) + 4];
            do {
                snprintf(name, sizeof name, "_l%zu", s->serial++);
            } while (strstr(s->input, name));
            n->len = strlen(name); n->text = s->names + s->used;
            memcpy(s->names + s->used, name, n->len + 1);
            s->used += n->len + 1;
        }
        return prepare(s, n->left, &b);
    }
    default:
        return 0; /* only variables, applications and untyped abstractions */
    }
}

/* Find the leftmost outermost redex, including under lambda abstractions. */
static wff_node *redex(wff_node *n) {
    wff_node *a, *r;
    if (n->kind == WFF_LAMBDA) return redex(n->left);
    if (n->kind != WFF_CALL) return NULL;
    if (n->left->kind == WFF_LAMBDA) return n;
    if ((r = redex(n->left))) return r;
    for (a = n->right; a; a = a->next)
        if ((r = redex(a))) return r;
    return NULL;
}

/* Substitution results borrow their inputs. Keep their arenas until the
   entire term has normalized; the memory budget bounds retained storage. */
typedef struct block {
    struct block *next;
    wff_node nodes[];
} block;

static int beta(wff_node *r, block **blocks, size_t *budget) {
    wff_node *abs = r->left, *arg = r->right;
    wff_node target = {.kind = WFF_NAME, .text = abs->text, .len = abs->len};
    size_t cap = 32, textcap = 128;
    while (cap <= *budget / sizeof(wff_node) && textcap <= *budget) {
        size_t bytes = sizeof(block) + cap * sizeof(wff_node);
        block *b;
        wff_node *result;
        wff_eval_status status;
        if (bytes > *budget || textcap > *budget - bytes) break;
        bytes += textcap;
        if (!(b = malloc(bytes))) break;
        result = wff_substitute(abs->left, &target, arg, b->nodes, cap,
                               (char *)(b->nodes + cap), textcap, &status);
        if (result) {
            b->next = *blocks; *blocks = b; *budget -= bytes;
            if (arg->next) { /* apply the remaining curried arguments */
                r->left = result; r->right = arg->next;
            } else {
                wff_node *next = r->next;
                *r = *result; r->next = next;
            }
            return 1;
        }
        free(b);
        if (status != WFF_EVAL_NOSPACE || cap > SIZE_MAX / 2 || textcap > SIZE_MAX / 2) break;
        cap *= 2; textcap *= 2;
    }
    return 0;
}

static int normalize(const char *input, size_t len, wff_node *arena, wff_node *root) {
    size_t step = 0, budget = LAMBDA_MEMORY, stride = 3 * sizeof(size_t) + 4;
    setup s = {.input = input, .indexed = has_index(root)};
    block *blocks = NULL;
    wff_node *r;
    int status = 1;
    (void)arena;
    if (len >= SIZE_MAX / stride || (len + 1) * stride > budget ||
        !(s.names = malloc((len + 1) * stride))) {
        fputs("Memory limit reached\n", stderr); return 1;
    }
    budget -= (len + 1) * stride;
    if (!prepare(&s, root, NULL)) {
        fputs("Expected a pure untyped lambda term (no unbound indices)\n", stderr);
        goto done;
    }
    while ((r = redex(root))) {
        if (step++ == LAMBDA_STEPS) {
            fputs("Beta-reduction step limit reached (possibly divergent)\n", stderr); goto done;
        }
        if (!beta(r, &blocks, &budget)) {
            fputs("Beta-reduction memory limit reached\n", stderr); goto done;
        }
    }
    print_formula(stdout, root); putchar('\n'); status = 0;
done:
    while (blocks) { block *b = blocks; blocks = b->next; free(b); }
    free(s.names);
    return status;
}

int main(int argc, char **argv) {
    return example_run(argc, argv, stderr, normalize);
}
