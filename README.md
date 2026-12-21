# Wfflet

A header-only, C99, allocation-free parser for logical formulas, terms, and sequents.
Supports:
- Mixed ASCII/Unicode notation
- Epsilon terms
- Lambda abstractions
- De Bruijn indices
- Higher-order applications
- Types annotations
- Substitutions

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
| `text, len` | Borrowed identifier/index/binder-name slice |
| `left, right` | Children |
| `next` | Next node in a list |
| `type_node` | Optional type AST (names and arrows) |
| `start, end` | Half-open source byte range |

| Node | `left` | `right` |
|---|---|---|
| Binary operator | Operand | Operand |
| Negation, binder | Body | — |
| Application | Function head | Argument list |
| Substitution | Expression | Binding list |
| Substitution binding | Target | Replacement |
| Sequent | Antecedent list | Succedent list |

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

Simplified EBNF:

```ebnf
input        = formula | [list] "⊢" [list] ;
list         = formula { "," formula } ;
formula      = prefix { binary prefix } ;
prefix       = "¬" formula
             | ("∀" | "∃") declarations ["."] formula
             | application { "[" [bindings] "]" } ;
application  = atom { "(" [list] ")" | whitespace atom } ;
atom         = name | index | "(" formula ")"
             | "ε" declaration ["."] formula
             | "λ" declarations "." formula ;
declaration  = [name] [":" type] ;
declarations = declaration { name [":" type] } ;
type         = (name | "(" type ")") ["→" type] ;
bindings     = binding { "," binding } ;
binding      = target (":=" | "↦" | "→") formula
             | formula "/" target ;
target       = name | index ;
index        = ["#"] digit {digit} ;
binary       = "=" | "∧" | "⊕" | "∨" | "→" | "↔" ;
```

Precedence, strongest to weakest:

```text
application > substitution > = > ¬/dotless binders > ∧ > ⊕ > ∨ > → > ↔
```

All binary operators are left-associative, except implication and type arrows.
A dotted binder consumes the remaining expression up to its enclosing delimiter.
A dotless binder has the precedence of negation.

```text
forall x y. P x y
forall f : int -> float x : int. P(f x)
forall x P(x) or Q
forall forall (P(0, 1))
eps x. P x
(lambda x. x) y
P x[x -> y]
P(x)[y / x]
A, B |- C, D
```

Multiple dotless bound variables require explicit types after the first.
For anonymous dotless binders, use a parenthesized body or another quantifier/epsilon binder.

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
- `wff_root`: top-level formulas and sequents.
- `wff_new`: arena allocation.

Add aliases to the operator table. To add an infix operator, add a kind and a table entry with its precedence and associativity.

## License

[MIT](LICENSE)
