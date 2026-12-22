/* Parse the formula prefix of a larger input with a host-language comment.
 * Use "# comment" rather than "//": slash is an arithmetic operator. */
#include "wfflet.h"
#include "wffprint.h"

int main(int argc, char **argv) {
    const char *input = argc > 1 ? argv[1] : "forall x. P x # a comment";
    wff_node arena[128];
    const char *end;
    wff_node *f;
    wff_error error = wff_parse(input, strlen(input), arena, 128, &f, &end);
    if (error.kind != WFF_OK) {
        printf("Parse error at byte %zu\n", error.offset);
        return 1;
    }

    /* Prefix parsing alone does not validate the remaining input. */
    if (*end && *end != '#') {
        printf("Unexpected suffix at byte %zu\n", (size_t)(end - input));
        return 1;
    }

    wff_print(stdout, f);
    putchar('\n');
    if (*end) printf("Comment:%s\n", end + 1);
    return 0;
}
