# Wfflet

Wfflet is a header-only C99 parser for logical formulas, terms, and sequents.
The parser uses a caller-owned arena and borrows identifier text from the input.
The headers use only the C standard library.

| Header | Purpose |
|---|---|
| `wfflet.h` | Formula, term, context, and sequent parsing |
| `wffprint.h` | Unicode, ASCII, De Bruijn, LaTeX, and Typst output |
| `wfftptp.h` | TPTP reading and writing, on the same tree |
| `wffdimacs.h` | Propositional CNF encoding and DIMACS export |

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

Pass a byte length and an arena capacity in nodes: one node more than
the text has bytes is always enough. Supplying an `end` pointer lets you
parse a prefix and find the next token. Keep the input and arena alive
while using the AST. Node text slices carry a length.

Free variables use `WFF_NAME`. Bound occurrences use `WFF_INDEX`, with
`index` counting outward from the innermost binder at zero. Explicit
`#0`, `#1`, and higher indices use the same representation. Use
`wff_decimal` to read an index and detect values larger than `SIZE_MAX`.
Binder names are optional display hints in `text` and `len`.
`wff_same` and `wff_same_term` ignore those hints, so alpha-equivalent
terms compare equal directly.

`wff_parse` returns a diagnostic by value and writes the tree through an
output pointer. The diagnostic has the kind of the failure, the byte
offset and length of the token that stopped the parser, and the token
that was expected there, if there is one.

The parser is recursive. `WFF_MAX_DEPTH` bounds the nesting of an
expression, 1000 levels unless you define it otherwise, and deeper input
fails with `WFF_ERR_DEPTH`. A chain such as `a and b and c` is not
nesting and can have any length. The comment on `wff_node` in `wfflet.h`
describes the tree of each construct.

## Syntax

Mix Unicode operators and ASCII aliases. Use `wff_print` for canonical
Unicode operators and `wff_print_ascii` for canonical ASCII operators.
Both preserve free names and use binder names where they can be printed
without capture or ambiguity. Use `wff_print_debruijn` or the CLI's `db`
command for canonical output across binder renamings. All three write
text that parses back to the same tree. `wff_print_latex` and
`wff_print_typst` write math for a document.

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

Operators, from the loosest to the tightest. The first spelling is the
one `wff_print` writes, the second the one `wff_print_ascii` writes.

| Operators | Other spellings |
|---|---|
| `⊢` `\|-` | |
| `↔` `<->` | `<=>` `<==>` `⇔` `≡` `⟷` `⟺` `iff` `equiv` `equivalent` `equivalence` |
| `→` `->` | `=>` `==>` `⇒` `⊃` `⟶` `⟹` `implies` `impl` `imp` |
| `∨` `or` | `\/` `\|\|` `\|` |
| `⊕` `xor` | `⊻` `^` |
| `∧` `and` | `/\` `&&` `&` |
| `¬` `not`, and a binder without a dot | `!` `~` `∼` `neg` |
| `=`, `≠` `!=`, `<`, `≤` `<=`, `>`, `≥` `>=` | `==` `＝` `eq` `equal` `equals`, `/=` `<>` |
| `+`, `−` `-` | |
| `×` `*`, `÷` `/`, `mod` | |
| unary `−` `-` | |
| `t[x := u]` | |
| `f(a, b)`, `f a b` | |

Binary operators associate to the left except implication and type
arrows. The binders are `∀` (`forall`, `all`), `∃` (`exists`, `some`,
`ex`), `ε` (`epsilon`, `eps`, `ϵ`) and `λ` (`lambda`, `\`).

Dotted binders take the remaining formula at their level. Dotless
binders bind like negation. Use parentheses around a sequent in a
binder body. An empty call such as `f()` denotes the head itself.

A name is a word: a run of letters, digits, `_`, `'`, `$` and non-ASCII
characters. The words above and `let` and `in` are reserved. A name
between backticks can hold any text, a reserved word included:
`` `not` ``, `` `a b` ``. A run of several backticks opens a name that
itself has backticks, and the next run of the same length closes it.

A constant is a name without arguments, and the syntax gives none a
meaning: it is for the program that reads the tree to interpret the
ones it knows. So `⊤`, `⊥`, `true` and `false` are names like any
other, and so are numbers: `0`, `12` and `2e10` are words, `0 x` is
`0(x)`, and `1.5`, which is not one word, is written `` `1.5` ``.
`wffdimacs.h` and the LaTeX and Typst printers take `⊤`, `true`, `top`
and `$true` for truth, and `⊥`, `false`, `bot` and `$false` for
falsity. The `type` and `unify` commands of the tool take a name made of
digits for a number. `wfftptp.h` reads a number of TPTP as a name too:
`12` and `1.5E3` are the names so written, `-12` is the negation of the
name `12`, and `3/4` the division of the names `3` and `4`.

`let x = value in body` is shorthand for `(lambda x. body)(value)`.
The name `x` is bound in `body` only. Use `let x : T = value in body`
to give the binder a type. Group the entire `let` expression with parentheses
to delimit its body.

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

## TPTP

`wfftptp.h` reads the annotated formulas and include directives of a
THF, TFF, TCF, FOF, CNF or TPI file one record at a time, into the same
`wff_node` tree. It allocates nothing: each record goes into your arena,
and you decide when to reuse it.

```c
wff_tptp_reader r = {.input = text, .limit = text + len, .nodes = arena, .cap = cap};
wff_tptp_record record;
while (wff_tptp_next(&r, &record) == WFF_TPTP_OK) {
    /* record.name, record.role, record.formula, ... */
    r.n = 0; /* the next record may reuse the nodes */
}
```

`wff_tptp_next` returns `WFF_TPTP_END` after the last record, and
otherwise says what went wrong, with the place in `r.error`. After
`WFF_TPTP_ARENA` the reader is still at the record that did not fit, so
the same call reads it again once the arena is larger:
`examples/tptp.c` does that.

A bound variable is the `WFF_INDEX` of its quantifier. A variable that
no quantifier binds gets a `WFF_FORALL` around the whole formula, and
`record.implicit` counts those, so the variables of a clause are bound
like any other. Types, tuples, `$let`, sequents and the modal forms each
have a place in the tree: the table at the top of `wfftptp.h` lists
them all.

`wff_tptp_print` writes a tree in TPTP syntax and
`wff_tptp_print_record` a whole record. A tree that the reader made
prints as text that reads back as the same tree. Other trees print too,
with names quoted and variables renamed where TPTP requires it.

Two limits keep the stack bounded: `WFF_TPTP_MAX_DEPTH`, 2000 levels of
nesting, and `WFF_TPTP_MAX_SCOPE`, 50000 variables in scope at one
place. Every file of the TPTP 10.0.0 library reads within them.

## CLI

Run `make` to build `src/wfflet` and the examples.

```sh
printf '%s\n' 'forall x. P x -> Q x' | ./src/wfflet
printf '%s\n' '∀x. P(x) → Q(x)' | ./src/wfflet ascii
printf '%s\n' 'A, A -> B |- B' | ./src/wfflet prop
printf '%s\n' 'A, A -> B |- B' | ./src/wfflet dimacs
printf '%s\n' 'fof(a, axiom, ![X]: (p(X) => q(X))).' | ./src/wfflet from-tptp
./src/wfflet --help
```

Most commands read one expression or sequent per line. DIMACS reads one
input through EOF. `tptp` reads a TPTP file and prints its records
again, and `from-tptp` prints their formulas in Wfflet's notation.
Commands such as `alpha` and `unify` take a sequent with one expression
on each side.

[MIT license](LICENSE)
