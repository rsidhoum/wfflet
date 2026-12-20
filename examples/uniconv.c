#include "io.h"

static int convert(const char *input, size_t len, wff_node *arena, wff_node *root) {
    (void)input; (void)len; (void)arena;
    print_formula(stdout, root); putchar('\n');
    return 0;
}

int main(int argc, char **argv) {
    return example_run(argc, argv, stderr, convert);
}
