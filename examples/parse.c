/* Parse a formula and walk its AST, including types and argument lists. */
#include "wfflet.h"
#include <stdio.h>

static void dump(const wff_node *n, int depth, const char *edge) {
    for (; n; n = n->next) {
        const char *kind = wff_spelling(n->kind);
        if (!kind) {
            switch (n->kind) {
            case WFF_NAME:    kind = "name"; break;
            case WFF_INDEX:   kind = "index"; break;
            case WFF_NUMBER:  kind = "number"; break;
            case WFF_CALL:    kind = "application"; break;
            case WFF_SUBST:   kind = "substitution"; break;
            case WFF_BINDING: kind = "binding"; break;
            default:          kind = "node"; break;
            }
        }
        printf("%*s%s%s", depth * 2, "", edge, kind);
        if (n->text)
            printf(" %.*s", (int)n->len, n->text);
        else if (n->kind == WFF_INDEX)
            printf(" %zu", n->index);
        printf(" [%zu, %zu)\n", n->start, n->end);
        dump(n->type_node, depth + 1, "type: ");
        dump(n->left, depth + 1, "left: ");
        dump(n->right, depth + 1, "right: ");
    }
}

int main(int argc, char **argv) {
    const char *input = argc > 1 ? argv[1] : "forall x : int. P x -> Q x";
    wff_node arena[128];
    wff_node *f;
    wff_error error = wff_parse(input, strlen(input), arena, 128, &f, NULL);
    if (error.kind != WFF_OK) {
        printf("Parse error at byte %zu\n", error.offset);
        return 1;
    }
    dump(f, 0, "");
    return 0;
}
