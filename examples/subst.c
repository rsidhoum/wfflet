#include "io.h"
#include "subst.h"

/* Grow both arenas together, using one allocation per attempt. */
static int substitute(const char *input, size_t len, wff_node *arena, wff_node *root) {
    (void)input; (void)arena;
    for (size_t cap = len + 1; cap <= SIZE_MAX / (sizeof(wff_node) + 1); cap *= 2) {
        wff_node *out = malloc(cap * (sizeof *out + 1)), *r;
        wff_eval_status status;
        if (!out) break;
        r = wff_eval_substitutions(root, out, cap, (char *)(out + cap), cap, &status);
        if (r) { print_formula(stdout, r); putchar('\n'); }
        free(out);
        if (status == WFF_EVAL_OK) return 0;
        if (status != WFF_EVAL_NOSPACE) {
            fputs("Invalid substitution (duplicate target or invalid index)\n", stderr); return 1;
        }
    }
    fputs("Out of memory\n", stderr); return 1;
}

int main(int argc, char **argv) {
    return example_run(argc, argv, stderr, substitute);
}
