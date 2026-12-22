/* Emit a formula's CNF or a sequent's counterexample CNF for a SAT solver. */
#include "wffdimacs.h"
#include "wffprint.h"

static void print_atom(FILE *out, const wff_node *n, void *ctx) {
    (void)ctx;
    wff_print(out, n);
}

int main(int argc, char **argv) {
    const char *input = argc > 1 ? argv[1] : "A, A -> B |- B";
    wff_node arena[128];
    wff_node *f;
    wff_error error = wff_parse(input, strlen(input), arena, 128, &f, NULL);
    if (error.kind != WFF_OK) {
        printf("Parse error at byte %zu\n", error.offset);
        return 1;
    }

    const wff_node *left = f->kind == WFF_SEQUENT ? f->left : f;
    const wff_node *right = f->kind == WFF_SEQUENT ? f->right : NULL;
    wff_cnf_sizes size;
    if (!wff_cnf_requirements(left, right, &size)) return 1;

    wff_cnf_atom atoms[size.atoms];
    wff_cnf_gate gates[size.gates];
    wff_cnf_clause clauses[size.clauses];
    wff_cnf cnf = {
        .atoms = atoms,     .atom_cap = size.atoms,
        .gates = gates,     .gate_cap = size.gates,
        .clauses = clauses, .clause_cap = size.clauses
    };
    if (!wff_cnf_encode(left, right, &cnf)) return 1;

    /* With a sequent, UNSAT means the original sequent is valid. */
    return !wff_dimacs_write(stdout, &cnf, print_atom, NULL);
}
