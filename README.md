# Wfflet

A collection of header-only, allocation-free, C99 libraries for manipulating logical formulas and proofs.

| Header | Description |
|---|---|
| `wfflet.h` | Formula, term and sequent parser |
| `wffprint.h` | Unicode, LaTeX and Typst rendering |
| `wffdimacs.h` | Propositional CNF encoding and DIMACS export |
| `tptp.h` | TPTP/TSTP parser (CNF, FOF, TFF, THF) |
| `wffproof.h` | Wffproof format parser |

Supports mixed ASCII/Unicode notation, epsilon terms, lambda abstractions, De Bruijn indices, higher-order applications, type annotations, substitutions and arithmetic.

No external dependencies. Copy the headers you need into your project.

## Quick start

Copy `wfflet.h` into your project and include it.

```c
#include "wfflet.h"
#include <stdio.h>

int main(void) {
    const char *input = "forall x. P x -> Q x";
    wff_node arena[128];
    wff_node *f = wff_parse(input, strlen(input), arena, 128, NULL, NULL);

    if (!f) return 1;
    printf("%s\n", wff_spelling(f->kind));
}
```

Compile and run with:

```sh
gcc demo.c -std=c99 -o demo && ./demo
```

Output: `∀`

## API

```c
wff_node *wff_parse(const char *input, size_t len,
                    wff_node *arena, size_t cap,
                    const char **end, wff_error *error);
```

- `input, len`: input bytes, excluding any terminating NUL.
- `arena, cap`: caller-owned node storage and its capacity in nodes.
  `len + 1` is a conservative starting capacity.
- `end`: if NULL, require complete parsing; otherwise return the first unconsumed
  token after whitespace, or `input + len` at EOF. `*end` is set to NULL on failure.
- `error`: optional diagnostic with `kind`, byte `offset`, `found` and `expected`
  token kinds (`WFF_BAD` means no specific expected token).

Returns the root of the AST or NULL on failure.
The input and the arena must remain valid while the AST is in use.
Text slices are not null-terminated.

### AST

Each `wff_node` has the following fields:

| Field | Description |
|---|---|
| `kind` | `wff_kind` |
| `text, len` | Borrowed identifier/number/index/binder-name slice |
| `left, right` | Children |
| `next` | Next node in a list |
| `type_node` | Optional type AST (names and arrows) |
| `start, end` | Half-open source byte range |

| Node | `left` | `right` |
|---|---|---|
| Binary operator | Operand | Operand |
| Unary operator, binder | Body | — |
| Application | Function head | Argument list |
| Substitution | Expression | Binding list |
| Substitution binding | Target | Replacement |
| Empty expression (`WFF_EMPTY`) | — | — |

### Errors

Each `wff_error` has the following fields:
| Field | Description |
|---|---|
| `kind` | `wff_error_kind` |
| `offset` | Byte offset in the input |
| `found` | Encountered token kind |
| `expected` | Expected token kind, or `WFF_BAD` |

Error kinds are:
- `WFF_OK`
- `WFF_ERR_TOKEN`: unexpected or invalid token
- `WFF_ERR_EXPECTED`: missing expected token
- `WFF_ERR_ARENA`: insufficient arena capacity

### Syntax helpers

```c
const char *wff_spelling(wff_kind kind); /* canonical spelling, or NULL */
int wff_precedence(wff_kind kind);       /* infix precedence, or 0 */
int wff_right_assoc(wff_kind kind);      /* right-associative infix operator? */
int wff_is_binder(wff_kind kind);
```

## Additional APIs

### Printing (`wffprint.h`)

```c
void wff_print(FILE *out, const wff_node *n);
void wff_print_latex(FILE *out, const wff_node *n);
void wff_print_typst(FILE *out, const wff_node *n);
```

Render an AST without normalization or a trailing newline.
LaTeX and Typst renderers emit math-mode source without delimiters.

### DIMACS (`wffdimacs.h`)

- `wff_cnf_requirements`: compute required storage capacities.
- `wff_cnf_encode`: encode formulas into caller-owned CNF storage.
- `wff_dimacs_write`: serialize the CNF to DIMACS.

Uses Tseitin encoding. Non-propositional expressions are treated as opaque atoms.
A sequent is encoded as its counterexample: The sequent is propositionally valid iff the resulting CNF is unsatisfiable.

See [examples/dimacs.c](examples/dimacs.c).

### TPTP/TSTP (`tptp.h`)

- `tptp_parse`: parse an unannotated formula, term or type.
- `tptp_read`: read an annotated record or include directive.

Supports CNF, FOF, TFF and THF syntax, including TSTP annotations.
Does not expand includes or perform semantic validation.

### Proof format (`wffproof.h`)

- `wffproof_read`: read a definition or proof step.
- `wffproof_expr`: parse a formula, term or sequent from a record.
- `wffproof_arguments`: parse rule arguments.
- `wffproof_strip_comments`: remove `%` comments in place.

The `proof` command can parse and print sequent-based proof records.
The built-in `check` command still verifies formula refutations only;
sequent inference rules require a suitable checker.

See the individual headers for detailed API documentation.

## Syntax

ASCII and Unicode notation can be freely mixed. Common spellings:

| Unicode | ASCII aliases |
|---|---|
| ∀ | `forall`, `all` |
| ∃ | `exists`, `some`, `ex` |
| ε | `eps`, `epsilon` |
| λ | `lambda`, `\` |
| ¬ | `not`, `!`, `~` |
| ∧ | `and`, `/\`, `&&`, `&` |
| ∨ | `or`, `\/`, `\|\|` |
| ⊕ | `xor`, `^` |
| → | `implies`, `->`, `=>` |
| ↔ | `iff`, `equivalent`, `<->`, `<=>` |
| = | `equals`, `eq`, `==` |
| ⊢ | `\|-` |
| ≠ | `!=`, `<>`, `/=` |
| < | `<` |
| ≤ | `<=` |
| > | `>` |
| ≥ | `>=` |
| + | `+` |
| − | `-` |
| × | `*` |
| ÷ | `/` |
| mod | `%`, `mod` |

Simplified EBNF:

```ebnf
input        = expression ;
expression   = prefix { binary prefix } ;
prefix       = "¬" expression
             | "−" expression
             | application { "[" [bindings] "]" } ;
application  = atom { "(" [arguments] ")" | whitespace atom } ;
arguments    = expression { "," expression } ;
atom         = name | number | index | "(" [expression] ")" | binder ;
binder       = ("∀" | "∃" | "ε" | "λ") declarations ["."] expression ;
declaration  = [name] [":" type] ;
declarations = declaration { name [":" type] } ;
type         = (name | "(" type ")") ["→" type] ;
bindings     = binding { "," binding } ;
binding      = target (":=" | "↦" | "→") expression
             | expression "/" target ;
target       = name | index ;
number       = digit {digit} ;
index        = "#" number ;
binary       = "=" | "≠" | "<" | "≤" | ">" | "≥"
             | "+" | "−" | "×" | "÷" | "mod"
             | "∧" | "⊕" | "∨" | "→" | "↔" | "," | "⊢" ;
```

Precedence, strongest to weakest:

```text
application > substitution > unary minus > ×/÷/mod > +/−
    > =/≠/</≤/>/≥ > ¬/dotless binders > ∧ > ⊕ > ∨ > → > ↔ > , > ⊢
```

All binary operators are left-associative, except implication and type arrows.
A dotted binder consumes the remaining expression up to its enclosing delimiter.
A dotless binder has the precedence of negation.
Multiple declarations desugar into nested binders of the same kind.

```text
forall x y. P x y
forall f : int -> float x : int. P(f x)
forall x P(x) or Q
forall forall (P(#0, #1))
eps x y. P x y
F forall x. P x
F lambda x. P x
(lambda x x) y
P x[x -> y]
P(x)[y / x]
A, B |- C, D
|- A
A |-
|-
lambda g a. (g, a |- a)
forall P. (|- forall x. P(x))
f((A, B), (C |- D))
```

Multiple dotless bound variables require explicit types after the first.
For anonymous dotless binders, use a parenthesized body or another binder.

## Command-line tool

Run `make` to build the `wfflet` executable in `src/`.

```sh
echo 'forall x. P x -> Q x' | ./src/wfflet
```

| Commands | Description |
|---|---|
| `print`, `latex`, `typst` | Formula rendering |
| `db`, `named` | Binder representation |
| `subst`, `beta`, `norm` | Substitution and normalization |
| `alpha`, `equal`, `unify` | Formula comparison and unification |
| `eps`, `inst`, `critical` | Quantifier and epsilon calculus operations |
| `prop`, `unsat`, `dimacs` | Propositional reasoning and SAT export |
| `type` | Type inference |
| `tptp`, `from-tptp` | TPTP/TSTP processing |
| `proof`, `check` | Wffproof parsing and verification |
| `proof-latex`, `proof-typst`, `proof-dot`, `bussproofs` | Proof rendering |

```sh
echo 'forall x. P x' | ./src/wfflet eps
echo '(lambda x. x) y' | ./src/wfflet norm
echo 'A, A -> B |- B' | ./src/wfflet prop
echo 'A and not A' | ./src/wfflet dimacs | cadical
./src/wfflet check proof.wff
```

Run `./src/wfflet --help` for the complete command reference.
## Examples

Run `make` to build the examples:

- `parse`: parse a formula and traverse its AST.
- `prefix`: parse a formula embedded in a larger input.
- `dimacs`: encode formulas and sequents into DIMACS CNF.

```sh
./examples/parse 'forall x. P x'
./examples/prefix 'P x -> Q x # comment'
./examples/dimacs 'A, A -> B |- B' | cadical
```

## Hacking

- `wff_kind`, `wff_operators`: node/token kinds, precedence, associativity and aliases. The first alias is canonical; terminate alias arrays with NULL.
- `wff_lex`: tokenizer.
- `wff_atom`, `wff_prefix`, `wff_bound`: atoms, applications, binders.
- `wff_postfix`: explicit substitutions.
- `wff_expr`: precedence-climbing parser.
- `wff_new`: arena allocation.

Add aliases to the operator table. To add an infix operator, add a kind and a table entry with its precedence and associativity.

## License

[MIT](LICENSE)
