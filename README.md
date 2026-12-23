# Wfflet

Wfflet is a header-only C99 parser for logical formulas, terms, and sequents.
The parser uses a caller-owned arena and borrows identifier text from the input.
The headers use only the C standard library.

## Embed the parser

Copy `wfflet.h` into your project. Add `wffprint.h` if you want to print the AST.

```c
#include "wffprint.h"

int main(void) {
    const char input[] = "A, A -> B |- B";
    wff_node arena[64];
    wff_node *root;
    wff_error error = wff_parse(input, sizeof input - 1, arena, 64, &root, NULL);
    if (error.kind != WFF_OK) {
        fprintf(stderr, "Parse error at byte %zu\n", error.offset);
        return 1;
    }
    wff_print(stdout, root);
    putchar('\n');
}
```

Pass a byte length and an arena capacity in nodes. Supplying an `end`
pointer lets you parse a prefix and find the next token. Keep the input
and arena alive while using the AST. Node text slices carry a length.

Free variables use `WFF_NAME`. Bound occurrences use `WFF_INDEX`, with
`index` counting outward from the innermost binder at zero. Explicit
`#0`, `#1`, and higher indices use the same representation. Use
`wff_decimal` to read an index and detect values larger than `SIZE_MAX`.
Binder names are optional display hints in `text` and `len`.
`wff_same` and `wff_same_term` ignore those hints, so alpha-equivalent
terms compare equal directly.

Parsers return a diagnostic by value and write parsed data through an
output pointer. Read the diagnostic’s `kind` for success, end of input
(for record readers), or failure.

| Header | Purpose |
|---|---|
| `wfflet.h` | Formula, term, context, and sequent parsing |
| `wffprint.h` | Canonical Unicode and ASCII operators, plus LaTeX and Typst |
| `wffdimacs.h` | Propositional CNF encoding and DIMACS export |
| `wfftptp.h` | TPTP/TSTP parsing |
| `wffproof.h` | Wffproof record and argument parsing |
| `wffinfer.h` | Wffinfer declarations and rule application parsing |

## Syntax

Mix Unicode operators and ASCII aliases. Use `wff_print` for canonical
Unicode operators and `wff_print_ascii` for canonical ASCII operators.
Both preserve free names and use binder names where they can be printed
without capture or ambiguity. Use `wff_print_debruijn` or the CLI's `db`
command for canonical output across binder renamings.

```text
forall x y. P x y implies Q(y)
all x P(x) or Q
λf : i -> o. f a
f(a, b)
f(a)(b)
f a b
a = b = c
a mod b + 1 <= c
A, B |- C, D
|- A
A |-
|-
f({A, B}, {})
lambda g a. (g, a |- a)
let x = f(a) in P(x)
```

Dotted binders take the remaining formula at their level. Dotless
binders bind like negation. Use parentheses around a sequent in a
binder body. Binary operators associate to the left except implication
and type arrows. An empty call such as `f()` denotes the head itself.

`let x = value in body` is shorthand for `(lambda x. body)(value)`.
The name `x` is bound in `body` only. Use `let x : T = value in body`
to give the binder a type. Group the entire `let` expression with parentheses
to delimit its body. `let` and `in` are reserved keywords.

A `WFF_SEQUENT` has two `WFF_CONTEXT` children. Each context stores its first
member in `left` and links subsequent members with `next`. Empty contexts
have a null member pointer. Use commas between sequent members and braces
for context values outside a sequent. Both `{}` and `()` denote an empty
context.

All four forms substitute `u` for `x` in `t`.

```text
t[x := u]
t[x -> u]
t[x <- u]
t[u / x]
```

A name or index followed by an assignment operator starts a target-first
binding. Otherwise, the last top-level ASCII slash separates the
replacement from its target. Thus `t[x -> a / b]` substitutes a quotient,
and `t[(a -> b) / x]` substitutes an implication. Use commas for multiple
bindings. `t[]` leaves `t` unchanged.

## Inference scripts

`wff_infer_read_instruction` reads one instruction into a caller-owned arena.
`wff_infer_read_file` parses a complete in-memory file into a caller-owned
record array and node arena. Premises
end with semicolons and `---` introduces the conclusion. Both axiom and
lemma conclusions end with a semicolon. Each following rule application
is a separate instruction.

```text
axiom id lambda A.
---
A |- A;

lemma identity lambda A.
---
A |- A;
id(A);
```

Sequents and arguments use Wfflet syntax. For example, `rule({A, B}, C);`
passes a context and a formula. Parameter types are optional. The reader
stores parameter references in premises and conclusions as de Bruijn
indices, with the last parameter at zero outside formula binders. It leaves
import resolution and inference to the caller.

## CLI

Run `make` to build `src/wfflet` and the examples.

```sh
printf '%s\n' 'forall x. P x -> Q x' | ./src/wfflet
printf '%s\n' '∀x. P(x) → Q(x)' | ./src/wfflet ascii
printf '%s\n' 'A, A -> B |- B' | ./src/wfflet prop
printf '%s\n' 'A, A -> B |- B' | ./src/wfflet dimacs
./src/wfflet --help
```

Most commands read one expression or sequent per line. DIMACS reads one
input through EOF. The TPTP commands read annotated records. Commands
such as `alpha` and `unify` take a sequent with one expression on each side.

[MIT license](LICENSE)
