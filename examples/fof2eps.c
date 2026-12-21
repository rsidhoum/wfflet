#include "io.h"
#include <stdlib.h>
#include <stdint.h>

/* A binding is either a named variable or a suspended epsilon substitution.
   Its parent is the lexical environment at the original binder. */
typedef struct binding {
    const wff_node *binder;
    const struct binding *parent;
    const char *name; /* NULL means substitute the corresponding epsilon term */
    size_t len;
} binding;

typedef struct {
    const wff_node *root, *arena;
    const char *input;
} context;

static int binder(const wff_node *n) {
    return n->kind == WFF_FORALL || n->kind == WFF_EXISTS || n->kind == WFF_EPSILON;
}
static int same_name(const wff_node *a, const wff_node *b) {
    return a->text && b->text && a->len == b->len && !memcmp(a->text, b->text, a->len);
}
static int index_value(const wff_node *n, size_t *value) {
    size_t i = 0, v = 0;
    for (; i < n->len; ++i) {
        unsigned d = (unsigned)(n->text[i] - '0');
        if (v > (SIZE_MAX - d) / 10) return 0;
        v = 10 * v + d;
    }
    *value = v; return 1;
}
static int valid_indices(const wff_node *n, size_t depth) {
    size_t i;
    if (!n) return 1;
    if (n->kind == WFF_INDEX && (!index_value(n, &i) || i >= depth)) return 0;
    return valid_indices(n->left, depth + binder(n)) &&
           valid_indices(n->right, depth) && valid_indices(n->next, depth);
}

/* Retain a binder's original name unless it collides with another binder
   or with a free name anywhere in the input. */
static int conflict(const wff_node *n, const wff_node *b, int bound) {
    int binds;
    if (!n) return 0;
    binds = binder(n) && same_name(n, b);
    if ((binds && n != b) || (n->kind == WFF_NAME && !bound && same_name(n, b))) return 1;
    return conflict(n->left, b, bound || binds) ||
           conflict(n->right, b, bound) || conflict(n->next, b, bound);
}
static const binding *lookup(const wff_node *n, const binding *env) {
    if (n->kind == WFF_INDEX) {
        size_t i = 0;
        index_value(n, &i); /* indices were checked before printing */
        while (env && i--) env = env->parent;
    } else {
        while (env && !same_name(n, env->binder)) env = env->parent;
    }
    return env;
}

static void emit(const context *c, const wff_node *n, const binding *env, int min);

/* Print εx.A for ∃x.A, and εx.¬A for ∀x.A.
   The new binding shields x from substitution while translating A. */
static void epsilon(const context *c, const wff_node *q, const binding *outer, int min) {
    char fresh[128];
    size_t salt = 0;
    binding b = {q, outer, q->text, q->len};
    wff_node decl = *q;
    if (!b.name || conflict(c->root, q, 0)) {
        do {
            snprintf(fresh, sizeof fresh, "_v%zu_%zu", (size_t)(q - c->arena), salt++);
        } while (strstr(c->input, fresh));
        b.name = fresh; b.len = strlen(fresh);
    }
    if (min) putchar('(');
    fputs(wff_spelling(WFF_EPSILON), stdout);
    decl.text = b.name; decl.len = b.len;
    print_binding(stdout, &decl); fputs(". ", stdout);
    if (q->kind == WFF_FORALL) fputs(wff_spelling(WFF_NOT), stdout);
    emit(c, q->left, &b, q->kind == WFF_FORALL ? WFF_PREC_PREFIX : 0);
    if (min) putchar(')');
}

/* A function head can be a bound variable just like any other term. */
static void emit_name(const context *c, const wff_node *n, const binding *env, int min) {
    const binding *b = lookup(n, env);
    if (!b) fwrite(n->text, 1, n->len, stdout);
    else if (b->name) fwrite(b->name, 1, b->len, stdout);
    else epsilon(c, b->binder, b->parent, min);
}

static void emit(const context *c, const wff_node *n, const binding *env, int min) {
    const wff_node *a;
    int prec = print_precedence(n);
    switch (n->kind) {
    case WFF_NUMBER:
        fwrite(n->text, 1, n->len, stdout); break;
    case WFF_NAME: case WFF_INDEX:
        emit_name(c, n, env, min); break;
    case WFF_FORALL: case WFF_EXISTS: {
        binding substitute = {n, env, NULL, 0};
        emit(c, n->left, &substitute, min);
        break;
    }
    case WFF_EPSILON:
        epsilon(c, n, env, min); break;
    case WFF_CALL:
        emit(c, n->left, env, WFF_PREC_ATOM);
        putchar('(');
        for (a = n->right; a; a = a->next) {
            emit(c, a, env, 0);
            if (a->next) fputs(", ", stdout);
        }
        putchar(')'); break;
    case WFF_NOT: case WFF_NEG:
        if (prec < min) putchar('(');
        fputs(wff_spelling(n->kind), stdout); emit(c, n->left, env, prec);
        if (prec < min) putchar(')');
        break;
    default:
        if (prec < min) putchar('(');
        emit(c, n->left, env, prec + wff_right_assoc(n->kind));
        printf(" %s ", wff_spelling(n->kind));
        emit(c, n->right, env, prec + !wff_right_assoc(n->kind));
        if (prec < min) putchar(')');

    }
}

static int has_kind(const wff_node *n, wff_kind k) {
    return n && (n->kind == k || has_kind(n->left, k) ||
                 has_kind(n->right, k) || has_kind(n->next, k));
}

static int translate(const char *input, size_t len, wff_node *arena, wff_node *root) {
    context c = {root, arena, input};
    (void)len;
    if (root->kind == WFF_SEQUENT) {
        fputs("Expected a formula or term, not a sequent\n", stderr); return 1;
    }
    if (has_kind(root, WFF_LAMBDA)) {
        fputs("Lambda abstraction is not a first-order formula\n", stderr); return 1;
    }
    if (has_kind(root, WFF_SUBST)) {
        fputs("Explicit substitution: run subst before fof2eps\n", stderr); return 1;
    }
    if (!valid_indices(root, 0)) {
        fputs("Unbound or invalid De Bruijn index\n", stderr); return 1;
    }
    emit(&c, root, NULL, 0); putchar('\n');
    return 0;
}

int main(int argc, char **argv) {
    return example_run(argc, argv, stderr, translate);
}
