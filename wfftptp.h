#ifndef WFFTPTP_H
#define WFFTPTP_H

#include "wfflet.h"
#include <stdio.h>

/* TPTP in wfflet's tree.

   wff_tptp_next reads the annotated formulas and include directives of a
   THF, TFF, TCF, FOF, CNF or TPI file one at a time, straight into
   wff_node, and wff_tptp_print writes such a tree in TPTP syntax.

   TPTP                      tree
   ~ & | => <=> <~>          NOT AND OR IMPL IFF XOR
   a <= b, a ~| b, a ~& b    IMPL(b, a), NOT(OR(a, b)), NOT(AND(a, b))
   = !=                      EQ NE
   ! ? ^ @+ [X: t, Y]: f     FORALL EXISTS LAMBDA EPSILON, one node for each variable
   !> ?*                     FORALL EXISTS
   X                         INDEX of its binder
   f(a, b), f @ a @ b        CALL(f, a, b)
   12, -12, 3/4, 1.5E3       the NAME 12, NEG(12), DIV(3, 4), the NAME 1.5E3
   t > u, t * u, t + u       IMPL MUL ADD in a type, else CALL(>, t, u) and so on
   c: t                      the NAME c with type_node t
   a := b                    BINDING(a, b)
   [a, b] --> [c]            SEQUENT of two CONTEXT
   [a, b], []                CALL([], a, b), NAME []
   {$box(#i)} @ (a)          CALL(CONTEXT(CALL($box, CALL(#, i))), a)
   [.] a, a == b, a << b     CALL([.], a), CALL(==, a, b), CALL(<<, a, b)
   @-[X]: f                  CALL(@@-, LAMBDA(f))
   (&), !!, @@+              NAME & and so on

   A name is the text of its token: a lower word, a $word, a number
   without its sign, a "distinct object", or a 'quoted atom' with its
   quotes and escapes, except that the quotes go when a word is between
   them: 'a' is a, and 'A' is the name A, which only quotes can write. So
   no name of TPTP is [], # or the like, and the atom '12' is not the
   number 12.
   A type is whatever follows the colon of c: t or [X: t]. A variable that
   no quantifier binds gets a FORALL around the whole formula, the first
   one outermost, and the record counts them: that is how the variables of
   a clause are bound. $true, $false, $let, $ite and the defined functions
   are ordinary names and calls.

   The reader takes what the grammar of TPTP 10 allows and is as strict
   about operators: a & b | c and a => b => c need parentheses. It is
   more lenient elsewhere: a formula may stand wherever a term may, and
   ~ a = b is ~ (a = b) in every language. It checks neither types nor
   roles, and it does not read the # quantifier. */

/* How deep formulas may nest, counting each parenthesis, argument list
   and negation. A level costs the reader about half a kilobyte of
   stack. */
#ifndef WFF_TPTP_MAX_DEPTH
#define WFF_TPTP_MAX_DEPTH 2000
#endif
/* How many variables may be in scope at one place, the free ones of the
   record included. Each is a binder around that place, so the tree is
   that much deeper there. The reader takes no stack for them, and the
   printers some forty bytes each. */
#ifndef WFF_TPTP_MAX_SCOPE
#define WFF_TPTP_MAX_SCOPE 50000
#endif

typedef enum {
    WFF_TPTP_THF,
    WFF_TPTP_TFF,
    WFF_TPTP_TCF,
    WFF_TPTP_FOF,
    WFF_TPTP_CNF,
    WFF_TPTP_TPI,
    WFF_TPTP_INCLUDE
} wff_tptp_language;
static const char *const wff_tptp_languages[] = {"thf", "tff", "tcf", "fof", "cnf", "tpi", "include"};

typedef struct {
    const char *text;
    size_t len;
} wff_tptp_slice;
static inline int wff_tptp_is(wff_tptp_slice s, const char *text) {
    return s.len == strlen(text) && !memcmp(s.text, text, s.len);
}

/* language(name, role-subrole, formula, source, info). or
   include('file', [selection], space). A slice is the text as written,
   empty when the record has none. */
typedef struct {
    wff_tptp_language language;
    wff_tptp_slice name, role, subrole;
    wff_node *formula;
    size_t implicit;             /* outermost FORALL nodes that the text does not have */
    wff_tptp_slice source, info; /* the annotations */
    wff_tptp_slice file, space;  /* of an include; the file without its quotes */
    wff_node *selection;         /* of an include: a list of NAME, or NULL for everything */
    size_t start, end;           /* byte offsets of the record */
} wff_tptp_record;

typedef enum {
    WFF_TPTP_OK,
    WFF_TPTP_END,    /* no record is left */
    WFF_TPTP_SYNTAX, /* error.expected says what should be at error.offset */
    WFF_TPTP_ARENA,  /* out of nodes */
    WFF_TPTP_DEPTH   /* past WFF_TPTP_MAX_DEPTH or WFF_TPTP_MAX_SCOPE: expected says which */
} wff_tptp_status;
typedef struct {
    wff_tptp_status kind;
    size_t offset;
    const char *expected;
} wff_tptp_error;

/* A reader. Zero it, set input and limit to the text and nodes and cap
   to an arena, and call wff_tptp_next until it does not return
   WFF_TPTP_OK. Each record adds its nodes at n: set n back to 0 once the
   trees read so far are no longer needed. A record never needs more than
   twice as many nodes as it has bytes, and seldom a third as many. */
typedef struct {
    const char *input, *limit;
    wff_node *nodes;
    size_t cap, n;
    size_t next; /* offset of the next record */
    wff_tptp_error error;
    /* The rest is the reader's own. */
    const char *s, *text; /* the end and the start of the current token */
    size_t len, last;     /* its length; where the token before it ended */
    int k;                /* its kind: a character or a WFF_T_ value */
    /* The variables in scope. Until its body is read a binder has in next
       the one before it in its list, in right the next one of its
       bucket, and in index one more than the number of quantified
       variables around it, or 0 when its variable is free. */
    wff_node *scope;       /* the quantified ones, innermost first */
    wff_node *implicit;    /* the binders of the free ones, newest first */
    wff_node *bucket[1024]; /* both by the hash of their name, the free ones last */
    size_t nscope, nimplicit;
    int depth, type; /* type: reading a type */
    wff_tptp_language language;
} wff_tptp_reader;

enum {
    WFF_T_END = 256,
    WFF_T_BAD,
    WFF_T_LOWER,       /* a_word and `A_word */
    WFF_T_UPPER,       /* A_variable */
    WFF_T_DOLLAR,      /* $word $$word */
    WFF_T_QUOTED,      /* 'atom' */
    WFF_T_DISTINCT,    /* "object" */
    WFF_T_INTEGER,     /* with its sign, as the next two */
    WFF_T_RATIONAL,
    WFF_T_REAL,
    WFF_T_NE,          /* != */
    WFF_T_IMPL,        /* => */
    WFF_T_IF,          /* <= */
    WFF_T_IFF,         /* <=> */
    WFF_T_XOR,         /* <~> */
    WFF_T_NOR,         /* ~| */
    WFF_T_NAND,        /* ~& */
    WFF_T_GENTZEN,     /* --> */
    WFF_T_ASSIGN,      /* := */
    WFF_T_DEFINE,      /* == */
    WFF_T_SUBTYPE,     /* << */
    WFF_T_PI,          /* !> */
    WFF_T_SIGMA,       /* ?* */
    WFF_T_CHOICE,      /* @+ */
    WFF_T_DESCRIPTION, /* @- */
    WFF_T_COMBINATOR,  /* !! ?? @@+ @@- @= */
    WFF_T_SHORT        /* [.] <.> {.} (.) */
};

/* How a call is written. */
typedef enum {
    WFF_TPTP_APPLY,  /* f(a, b) or f @ a @ b */
    WFF_TPTP_TUPLE,  /* [a, b] */
    WFF_TPTP_HASH,   /* #a */
    WFF_TPTP_PREFIX, /* [.] a */
    WFF_TPTP_INFIX   /* a == b, a << b, and outside types a > b, a * b, a + b */
} wff_tptp_form;
/* The form of the calls of this head, from its name. */
static inline wff_tptp_form wff_tptp_head(const wff_node *head) {
    const char *s = head->text;
    size_t len = head->len;
    if (head->kind != WFF_NAME) return WFF_TPTP_APPLY;
    if (len == 1 && *s == '#') return WFF_TPTP_HASH;
    if (len == 2 && s[0] == '[' && s[1] == ']') return WFF_TPTP_TUPLE;
    if (len == 3 && s[1] == '.' && (*s == '[' || *s == '<' || *s == '{' || *s == '('))
        return WFF_TPTP_PREFIX;
    if (len == 1 ? *s == '>' || *s == '*' || *s == '+'
                 : len == 2 && s[0] == s[1] && (*s == '=' || *s == '<'))
        return WFF_TPTP_INFIX;
    return WFF_TPTP_APPLY;
}

/* Reading. */

static inline int wff_tptp_word(unsigned char c) {
    return wff_letter(c) || wff_digit(c) || c == '_';
}
/* The end of the number whose digits start at s. */
static inline const char *wff_tptp_number(const char *s, const char *limit, int *kind) {
    *kind = WFF_T_INTEGER;
    s = wff_digits(s, limit);
    if (limit - s > 1 && *s == '/' && wff_digit((unsigned char)s[1])) {
        *kind = WFF_T_RATIONAL;
        return wff_digits(s + 1, limit);
    }
    if (limit - s > 1 && *s == '.' && wff_digit((unsigned char)s[1])) {
        *kind = WFF_T_REAL;
        s = wff_digits(s + 1, limit);
    }
    if (s < limit && (*s == 'e' || *s == 'E')) {
        const char *e = s + 1;
        if (e < limit && (*e == '+' || *e == '-')) ++e;
        if (e < limit && wff_digit((unsigned char)*e)) {
            *kind = WFF_T_REAL;
            s = wff_digits(e, limit);
        }
    }
    return s;
}
/* Whether the bytes at s are a then b. */
static inline int wff_tptp_at(const char *s, const char *limit, char a, char b) {
    return limit - s > 1 && s[0] == a && s[1] == b;
}
/* Move to the next token. */
static inline void wff_tptp_lex(wff_tptp_reader *r) {
    const char *s = r->s, *limit = r->limit, *e;
    unsigned char c;
    int k;
    r->last = (size_t)(s - r->input);
    for (;;) {
        while (s < limit && wff_space((unsigned char)*s))
            ++s;
        if (s < limit && *s == '%') {
            e = memchr(s, '\n', (size_t)(limit - s));
            s = e ? e + 1 : limit;
        } else if (wff_tptp_at(s, limit, '/', '*')) {
            for (s += 2; s < limit && !wff_tptp_at(s, limit, '*', '/'); ++s) {
            }
            s = s < limit ? s + 2 : limit;
        } else
            break;
    }
    r->text = s;
    if (s == limit) {
        r->k = WFF_T_END;
        r->len = 0;
        r->s = s;
        return;
    }
    k = c = (unsigned char)*s++;
    if (wff_letter(c)) {
        k = c >= 'a' ? WFF_T_LOWER : WFF_T_UPPER;
        while (s < limit && wff_tptp_word((unsigned char)*s))
            ++s;
    } else if (wff_digit(c))
        s = wff_tptp_number(s - 1, limit, &k);
    else
        switch (c) {
        case '$':
            if (s < limit && *s == '$') ++s;
            for (e = s; s < limit && wff_tptp_word((unsigned char)*s); ++s) {
            }
            k = s > e ? WFF_T_DOLLAR : WFF_T_BAD;
            break;
        case '\'':
        case '"':
            for (; s < limit && *s != (char)c; ++s)
                if (*s == '\\' && limit - s > 1) ++s;
            k = s == limit ? WFF_T_BAD : c == '"' ? WFF_T_DISTINCT : WFF_T_QUOTED;
            if (s < limit) ++s;
            break;
        case '`':
            k = WFF_T_BAD;
            if (s < limit && *s >= 'A' && *s <= 'Z') {
                k = WFF_T_LOWER;
                while (s < limit && wff_tptp_word((unsigned char)*s))
                    ++s;
            }
            break;
        case '(':
        case '[':
        case '{':
            if (wff_tptp_at(s, limit, '.', c == '(' ? ')' : (char)(c + 2))) s += 2, k = WFF_T_SHORT;
            break;
        case '<':
            if (wff_tptp_at(s, limit, '=', '>'))
                s += 2, k = WFF_T_IFF;
            else if (wff_tptp_at(s, limit, '~', '>'))
                s += 2, k = WFF_T_XOR;
            else if (wff_tptp_at(s, limit, '.', '>'))
                s += 2, k = WFF_T_SHORT;
            else if (s < limit && (*s == '=' || *s == '<'))
                k = *s++ == '=' ? WFF_T_IF : WFF_T_SUBTYPE;
            else
                k = WFF_T_BAD;
            break;
        case '=':
            if (s < limit && (*s == '>' || *s == '=')) k = *s++ == '>' ? WFF_T_IMPL : WFF_T_DEFINE;
            break;
        case '!':
            if (s < limit && (*s == '=' || *s == '>' || *s == '!'))
                k = *s == '=' ? WFF_T_NE : *s == '>' ? WFF_T_PI : WFF_T_COMBINATOR, ++s;
            break;
        case '?':
            if (s < limit && (*s == '*' || *s == '?')) k = *s++ == '*' ? WFF_T_SIGMA : WFF_T_COMBINATOR;
            break;
        case '~':
            if (s < limit && (*s == '|' || *s == '&')) k = *s++ == '|' ? WFF_T_NOR : WFF_T_NAND;
            break;
        case '@':
            if (wff_tptp_at(s, limit, '@', '+') || wff_tptp_at(s, limit, '@', '-'))
                s += 2, k = WFF_T_COMBINATOR;
            else if (s < limit && (*s == '+' || *s == '-' || *s == '='))
                k = *s == '+' ? WFF_T_CHOICE : *s == '-' ? WFF_T_DESCRIPTION : WFF_T_COMBINATOR, ++s;
            break;
        case ':':
            if (s < limit && *s == '=') ++s, k = WFF_T_ASSIGN;
            break;
        case '-':
            if (wff_tptp_at(s, limit, '-', '>')) {
                s += 2, k = WFF_T_GENTZEN;
                break;
            }
            /* fall through */
        case '+':
            if (s < limit && wff_digit((unsigned char)*s)) s = wff_tptp_number(s, limit, &k);
            break;
        case ')':
        case ']':
        case '}':
        case ',':
        case '.':
        case '&':
        case '|':
        case '^':
        case '>':
        case '*':
        case '#':
            break;
        default:
            k = WFF_T_BAD;
        }
    r->k = k;
    r->len = (size_t)(s - r->text);
    r->s = s;
}
/* The kind of the token after the current one. */
static inline int wff_tptp_peek(wff_tptp_reader *r) {
    const char *s = r->s, *text = r->text;
    size_t len = r->len, last = r->last;
    int k = r->k, next;
    wff_tptp_lex(r);
    next = r->k;
    r->s = s, r->text = text, r->len = len, r->last = last, r->k = k;
    return next;
}
static inline int wff_tptp_take(wff_tptp_reader *r, int k) {
    if (r->k != k) return 0;
    wff_tptp_lex(r);
    return 1;
}
/* Record the first error, at the current token. Always returns 0. */
static inline int wff_tptp_fail(wff_tptp_reader *r, wff_tptp_status kind, const char *expected) {
    if (r->error.kind == WFF_TPTP_OK) {
        r->error.kind = kind;
        r->error.offset = (size_t)(r->text - r->input);
        r->error.expected = expected;
    }
    return 0;
}
static inline int wff_tptp_expect(wff_tptp_reader *r, int k, const char *what) {
    return wff_tptp_take(r, k) || wff_tptp_fail(r, WFF_TPTP_SYNTAX, what);
}
/* Go one level deeper, if the limit allows. */
static inline int wff_tptp_deeper(wff_tptp_reader *r) {
    return r->depth++ < WFF_TPTP_MAX_DEPTH || wff_tptp_fail(r, WFF_TPTP_DEPTH, "less nesting");
}
/* Whether one more variable may come in scope. */
static inline int wff_tptp_room(wff_tptp_reader *r) {
    return r->nscope + r->nimplicit < WFF_TPTP_MAX_SCOPE ||
           wff_tptp_fail(r, WFF_TPTP_DEPTH, "fewer variables");
}
/* Where the variables with this name start in the table. */
static inline wff_node **wff_tptp_bucket(wff_tptp_reader *r, const char *text, size_t len) {
    size_t hash = len;
    while (len--)
        hash = hash * 31 + (unsigned char)*text++;
    return &r->bucket[hash % (sizeof r->bucket / sizeof *r->bucket)];
}
/* Take the variables of a list out of the table: nothing else is in it. */
static inline void wff_tptp_forget(wff_tptp_reader *r, const wff_node *b) {
    for (; b; b = b->next)
        *wff_tptp_bucket(r, b->text, b->len) = NULL;
}
/* A new node that spans the current token. */
static inline wff_node *wff_tptp_new(wff_tptp_reader *r, wff_kind kind) {
    wff_node *n;
    if (r->n == r->cap) {
        wff_tptp_fail(r, WFF_TPTP_ARENA, NULL);
        return NULL;
    }
    n = &r->nodes[r->n++];
    memset(n, 0, sizeof *n);
    n->kind = kind;
    n->start = (size_t)(r->text - r->input);
    n->end = n->start + r->len;
    return n;
}
static inline wff_node *wff_tptp_name(wff_tptp_reader *r, const char *text, size_t len) {
    wff_node *n = wff_tptp_new(r, WFF_NAME);
    if (n) {
        n->text = text;
        n->len = len;
    }
    return n;
}
/* The current variable: the index of its quantifier, or else of the
   binder that will go around the formula. Such an index is settled when
   the record ends; until then right points to that binder. */
static inline wff_node *wff_tptp_variable(wff_tptp_reader *r) {
    wff_node *n = wff_tptp_new(r, WFF_INDEX), *b, **link = wff_tptp_bucket(r, r->text, r->len);
    if (!n) return NULL;
    for (; (b = *link) && (b->len != r->len || memcmp(b->text, r->text, r->len)); link = &b->right) {
    }
    if (b && b->index) {
        n->index = r->nscope - b->index;
        return n;
    }
    if (!b) {
        if (!wff_tptp_room(r) || !(b = wff_tptp_new(r, WFF_FORALL))) return NULL;
        b->text = r->text;
        b->len = r->len;
        b->next = r->implicit;
        r->implicit = *link = b;
        ++r->nimplicit;
    }
    n->index = r->nscope;
    n->right = b;
    return n;
}
/* A number without its sign: a name like any other, under a NEG when
   negative. */
static inline wff_node *wff_tptp_numeral(wff_tptp_reader *r, const char *text, size_t len,
                                         int negative) {
    wff_node *n = wff_tptp_new(r, WFF_NAME), *neg;
    if (!n) return NULL;
    while (len > 1 && *text == '0' && wff_digit((unsigned char)text[1]))
        ++text, --len;
    n->text = text;
    n->len = len;
    if (!negative) return n;
    if ((neg = wff_tptp_new(r, WFF_NEG))) neg->left = n;
    return neg;
}
static inline wff_node *wff_tptp_formula(wff_tptp_reader *r);
static inline wff_node *wff_tptp_binary(wff_tptp_reader *r);
/* Formulas separated by commas, up to the closing token. Returns the end
   of the list. */
static inline wff_node **wff_tptp_list(wff_tptp_reader *r, wff_node **tail, int close,
                                       const char *what) {
    do {
        if (!(*tail = wff_tptp_formula(r))) return NULL;
        tail = &(*tail)->next;
    } while (wff_tptp_take(r, ','));
    return wff_tptp_expect(r, close, what) ? tail : NULL;
}
/* A term: a name, a variable or a number, with its arguments if any, or
   something between brackets. */
static inline wff_node *wff_tptp_atom(wff_tptp_reader *r) {
    wff_node *n = NULL, *head;
    const char *text = r->text, *slash;
    size_t start = (size_t)(text - r->input), len = r->len, i;
    int k = r->k, functor = 0;
    switch (k) {
    case '(':
        wff_tptp_lex(r);
        k = r->k;
        /* (&) is the connective as a term. */
        if (k == '&' || k == '|' || k == '=' || (k >= WFF_T_NE && k <= WFF_T_NAND) ||
            ((k == '~' || k == WFF_T_SHORT) && wff_tptp_peek(r) == ')')) {
            n = wff_tptp_name(r, r->text, r->len);
            wff_tptp_lex(r);
        } else
            n = wff_tptp_formula(r);
        if (!n || !wff_tptp_expect(r, ')', "')'")) return NULL;
        n->start = start;
        break;
    case '[':
        if (!(n = wff_tptp_name(r, "[]", 2))) return NULL;
        wff_tptp_lex(r);
        if (wff_tptp_take(r, ']')) break;
        head = n;
        if (!(n = wff_tptp_new(r, WFF_CALL))) return NULL;
        n->left = head;
        n->start = start;
        if (!wff_tptp_list(r, &n->right, ']', "']'")) return NULL;
        break;
    case '{':
        if (!(n = wff_tptp_new(r, WFF_CONTEXT))) return NULL;
        wff_tptp_lex(r);
        if (!wff_tptp_list(r, &n->left, '}', "'}'")) return NULL;
        /* Outside THF {$box} @ (a, b) is an atom, the arguments in one list. */
        if (r->language != WFF_TPTP_THF && r->k == '@' && wff_tptp_peek(r) == '(') {
            wff_tptp_lex(r);
            functor = 1;
        }
        break;
    case '#':
        if (!wff_tptp_deeper(r) || !(n = wff_tptp_new(r, WFF_CALL)) ||
            !(n->left = wff_tptp_name(r, "#", 1)))
            return NULL;
        wff_tptp_lex(r);
        if (!(n->right = wff_tptp_atom(r))) return NULL;
        break;
    case WFF_T_UPPER:
        n = wff_tptp_variable(r);
        functor = 1;
        wff_tptp_lex(r);
        break;
    case WFF_T_DOLLAR:
        n = wff_tptp_name(r, text, len);
        functor = 1;
        wff_tptp_lex(r);
        break;
    case WFF_T_QUOTED:
        /* 'a' is a. */
        if (len > 2 && wff_letter((unsigned char)text[1])) {
            for (i = 2; i < len - 1 && wff_tptp_word((unsigned char)text[i]); ++i) {
            }
            if (i == len - 1) ++text, len -= 2;
        }
        /* fall through */
    case WFF_T_LOWER:
    case WFF_T_DISTINCT:
        functor = 1;
        /* fall through */
    case WFF_T_COMBINATOR:
        n = wff_tptp_name(r, text, len);
        wff_tptp_lex(r);
        break;
    case WFF_T_INTEGER:
    case WFF_T_REAL:
    case WFF_T_RATIONAL:
        i = *text == '-' || *text == '+';
        slash = k == WFF_T_RATIONAL ? memchr(text, '/', len) : text + len;
        if (!(n = wff_tptp_numeral(r, text + i, (size_t)(slash - text) - i, *text == '-')))
            return NULL;
        if (k == WFF_T_RATIONAL) {
            head = n;
            if (!(n = wff_tptp_new(r, WFF_DIV))) return NULL;
            n->left = head;
            if (!(n->right = wff_tptp_numeral(r, slash + 1, (size_t)(text + len - slash) - 1, 0)))
                return NULL;
        }
        wff_tptp_lex(r);
        break;
    default:
        wff_tptp_fail(r, WFF_TPTP_SYNTAX, "a formula");
    }
    if (n && functor && r->k == '(') {
        head = n;
        if (!(n = wff_tptp_new(r, WFF_CALL))) return NULL;
        n->left = head;
        n->start = start;
        wff_tptp_lex(r);
        if (!wff_tptp_list(r, &n->right, ')', "')'")) return NULL;
    }
    if (n) n->end = r->last;
    return n;
}
/* A negation, or with a name the call of a constant, at *slot. Returns
   where its operand goes. */
static inline wff_node **wff_tptp_prefix(wff_tptp_reader *r, wff_node **slot, const char *name,
                                         size_t len) {
    wff_node *n = wff_tptp_deeper(r) ? wff_tptp_new(r, name ? WFF_CALL : WFF_NOT) : NULL;
    if (!n || (name && !(n->left = wff_tptp_name(r, name, len)))) return NULL;
    *slot = n;
    return name ? &n->right : &n->left;
}
/* The variables of a quantifier, [X: t, Y]:, each a binder at *slot and
   in scope from there on. Returns where the body goes. */
static inline wff_node **wff_tptp_variables(wff_tptp_reader *r, wff_kind kind, wff_node **slot) {
    if (!wff_tptp_expect(r, '[', "'['")) return NULL;
    do {
        wff_node *b, **bucket;
        int type = r->type;
        if (r->k != WFF_T_UPPER) {
            wff_tptp_fail(r, WFF_TPTP_SYNTAX, "a variable");
            return NULL;
        }
        if (!wff_tptp_room(r) || !(b = wff_tptp_new(r, kind))) return NULL;
        b->text = r->text;
        b->len = r->len;
        wff_tptp_lex(r);
        if (wff_tptp_take(r, ':')) {
            r->type = 1;
            b->type_node = wff_tptp_binary(r);
            r->type = type;
            if (!b->type_node) return NULL;
        }
        *slot = b;
        slot = &b->left;
        bucket = wff_tptp_bucket(r, b->text, b->len);
        b->right = *bucket;
        b->next = r->scope;
        b->index = ++r->nscope;
        r->scope = *bucket = b;
    } while (wff_tptp_take(r, ','));
    return wff_tptp_expect(r, ']', "']'") && wff_tptp_expect(r, ':', "':'") ? slot : NULL;
}
/* A unit: negations and quantifiers, then an atom or an equation. A
   quantifier binds no further than that, except in TCF, where it binds
   the rest of the clause. The prefixes are read in a loop, so they cost
   no stack. */
static inline wff_node *wff_tptp_unit(wff_tptp_reader *r) {
    wff_node *root = NULL, **slot = &root, *n, *b, *scope = r->scope;
    int depth = r->depth, whole = 0;
    while (slot && !whole) {
        int k = r->k;
        wff_kind kind = k == '!' || k == WFF_T_PI                ? WFF_FORALL
                        : k == '?' || k == WFF_T_SIGMA           ? WFF_EXISTS
                        : k == '^' || k == WFF_T_DESCRIPTION     ? WFF_LAMBDA
                        : k == WFF_T_CHOICE                      ? WFF_EPSILON
                                                                 : WFF_END;
        if (k == '~' || k == WFF_T_SHORT) {
            /* [.] a applies the constant [.]. */
            slot = wff_tptp_prefix(r, slot, k == '~' ? NULL : r->text, r->len);
            wff_tptp_lex(r);
        } else if (kind != WFF_END) {
            /* @-[X]: a is @@- @ (^[X]: a). */
            if (k == WFF_T_DESCRIPTION) slot = wff_tptp_prefix(r, slot, "@@-", 3);
            wff_tptp_lex(r);
            if (slot) slot = wff_tptp_variables(r, kind, slot);
            whole = r->language == WFF_TPTP_TCF;
        } else
            break;
    }
    n = !slot ? NULL : whole ? wff_tptp_binary(r) : wff_tptp_atom(r);
    if (n && !whole && (r->k == '=' || r->k == WFF_T_NE)) {
        wff_node *equation = wff_tptp_new(r, r->k == '=' ? WFF_EQ : WFF_NE);
        wff_tptp_lex(r);
        if (!equation || !(equation->right = wff_tptp_atom(r))) return NULL;
        equation->left = n;
        equation->start = n->start;
        equation->end = r->last;
        n = equation;
    }
    if (!n) return NULL;
    /* The variables go out of scope, and the prefixes end where their
       operand does. */
    while ((b = r->scope) != scope) {
        *wff_tptp_bucket(r, b->text, b->len) = b->right;
        r->scope = b->next;
        b->right = b->next = NULL;
        b->index = 0;
        --r->nscope;
    }
    *slot = n;
    for (b = root; b != n; b = b->kind == WFF_CALL ? b->right : b->left)
        b->end = n->end;
    r->depth = depth;
    return root;
}
/* The node of an infix operator whose left operand is given: of this
   kind, or with a name the call of that constant. Returns where its right
   operand goes. */
static inline wff_node **wff_tptp_join(wff_tptp_reader *r, wff_kind kind, const char *name,
                                       wff_node *left, wff_node **out) {
    wff_node *n = wff_tptp_new(r, name ? WFF_CALL : kind);
    if (!n) return NULL;
    n->start = left->start;
    *out = n;
    if (!name) {
        n->left = left;
        return &n->right;
    }
    if (!(n->left = wff_tptp_name(r, name, strlen(name)))) return NULL;
    n->right = left;
    return &left->next;
}
/* Units joined by connectives: a chain of & or of |, an application
   f @ a @ b, a pair around => or the like, or a type made with >, * or
   +. Mixing them takes parentheses. */
static inline wff_node *wff_tptp_binary(wff_tptp_reader *r) {
    wff_node *a = wff_tptp_unit(r), *n, *b, **slot, **top = &a;
    int k = r->k, depth = r->depth;
    if (!a) return NULL;
    switch (k) {
    case '&':
    case '|':
    case '*':
    case '+':
        /* A chain nests to the left. */
        do {
            wff_kind kind = k == '&' ? WFF_AND : k == '|' ? WFF_OR : k == '*' ? WFF_MUL : WFF_ADD;
            const char *name = r->type || k == '&' || k == '|' ? NULL : k == '*' ? "*" : "+";
            if ((name && !wff_tptp_deeper(r)) || !(slot = wff_tptp_join(r, kind, name, a, &n)))
                return NULL;
            wff_tptp_lex(r);
            if (!(*slot = wff_tptp_unit(r))) return NULL;
            n->end = r->last;
            a = n;
        } while (r->k == k);
        break;
    case '>':
        /* a > b > c nests to the right. */
        do {
            if (!wff_tptp_deeper(r) ||
                !(slot = wff_tptp_join(r, WFF_IMPL, r->type ? NULL : ">", *top, &n)))
                return NULL;
            *top = n;
            wff_tptp_lex(r);
            if (!(*slot = wff_tptp_unit(r))) return NULL;
            top = slot;
        } while (r->k == '>');
        for (n = a; n != *top; n = n->kind == WFF_IMPL ? n->right : n->right->next)
            n->end = r->last;
        break;
    case '@':
        /* f @ a @ b is one call, and so are f(a) @ b and (f @ a) @ b. */
        if (a->kind != WFF_CALL || wff_tptp_head(a->left) != WFF_TPTP_APPLY) {
            if (!(n = wff_tptp_new(r, WFF_CALL))) return NULL;
            n->left = a;
            n->start = a->start;
            a = n;
        }
        for (slot = &a->right; *slot; slot = &(*slot)->next) {
        }
        while (wff_tptp_take(r, '@')) {
            if (!(*slot = wff_tptp_unit(r))) return NULL;
            slot = &(*slot)->next;
        }
        a->end = r->last;
        break;
    case WFF_T_IMPL:
    case WFF_T_IF:
    case WFF_T_IFF:
    case WFF_T_XOR:
    case WFF_T_NOR:
    case WFF_T_NAND:
        n = wff_tptp_new(r, k == WFF_T_IFF    ? WFF_IFF
                            : k == WFF_T_XOR  ? WFF_XOR
                            : k == WFF_T_NOR  ? WFF_OR
                            : k == WFF_T_NAND ? WFF_AND
                                              : WFF_IMPL);
        wff_tptp_lex(r);
        if (!n || !(b = wff_tptp_unit(r))) return NULL;
        n->left = k == WFF_T_IF ? b : a;
        n->right = k == WFF_T_IF ? a : b;
        n->start = a->start;
        n->end = r->last;
        a = n;
        if (k == WFF_T_NOR || k == WFF_T_NAND) {
            if (!(n = wff_tptp_new(r, WFF_NOT))) return NULL;
            n->left = a;
            n->start = a->start;
            n->end = a->end;
            a = n;
        }
        break;
    }
    r->depth = depth;
    return a;
}
/* A side of a sequent: the members of the tuple, as a context. */
static inline wff_node *wff_tptp_side(wff_tptp_reader *r, wff_node *tuple) {
    wff_node *c = wff_tptp_new(r, WFF_CONTEXT);
    if (!c) return NULL;
    c->start = tuple->start;
    c->end = tuple->end;
    if (tuple->kind == WFF_CALL && wff_tptp_head(tuple->left) == WFF_TPTP_TUPLE)
        c->left = tuple->right;
    else if (wff_tptp_head(tuple) != WFF_TPTP_TUPLE)
        c->left = tuple;
    return c;
}
/* A formula, and around it the forms that bind loosest: c: type,
   a := b, a == b, a << b and [a] --> [b]. */
static inline wff_node *wff_tptp_formula(wff_tptp_reader *r) {
    wff_node *a, *b, *n = NULL, **slot = NULL;
    int k, type = r->type;
    if (!wff_tptp_deeper(r) || !(a = wff_tptp_binary(r))) return NULL;
    k = r->k;
    if (k == ':') {
        if (a->kind != WFF_NAME || a->type_node) {
            wff_tptp_fail(r, WFF_TPTP_SYNTAX, "a name before ':'");
            return NULL;
        }
        wff_tptp_lex(r);
        r->type = 1;
        a->type_node = wff_tptp_binary(r);
        r->type = type;
        if (!a->type_node) return NULL;
        a->end = r->last;
    } else if (k == WFF_T_ASSIGN || k == WFF_T_DEFINE || k == WFF_T_SUBTYPE || k == WFF_T_GENTZEN) {
        if (k == WFF_T_DEFINE || k == WFF_T_SUBTYPE)
            slot = wff_tptp_join(r, WFF_CALL, k == WFF_T_DEFINE ? "==" : "<<", a, &n);
        else if ((n = wff_tptp_new(r, k == WFF_T_ASSIGN ? WFF_BINDING : WFF_SEQUENT))) {
            n->left = a;
            slot = &n->right;
        }
        wff_tptp_lex(r);
        if (!slot || !(b = wff_tptp_binary(r))) return NULL;
        *slot = b;
        if (k == WFF_T_GENTZEN &&
            (!(n->left = wff_tptp_side(r, a)) || !(n->right = wff_tptp_side(r, b))))
            return NULL;
        n->start = a->start;
        n->end = r->last;
        a = n;
    }
    --r->depth;
    return a;
}
/* A general term of an annotation, as text: everything up to the comma
   or the closing bracket that ends it. */
static inline wff_tptp_slice wff_tptp_skip(wff_tptp_reader *r) {
    wff_tptp_slice s = {r->text, 0};
    size_t open = 0;
    for (; r->k != WFF_T_END && r->k != WFF_T_BAD; wff_tptp_lex(r)) {
        int closing = r->k == ')' || r->k == ']' || r->k == '}';
        if (r->k == '(' || r->k == '[' || r->k == '{')
            ++open;
        else if (!open && (closing || r->k == ','))
            break;
        else if (closing)
            --open;
    }
    if (r->text == s.text)
        wff_tptp_fail(r, WFF_TPTP_SYNTAX, "a term");
    else
        s.len = (size_t)(r->input + r->last - s.text);
    return s;
}
/* The current token as text, if it is one of the name of a formula. */
static inline int wff_tptp_label(wff_tptp_reader *r, wff_tptp_slice *out, const char *what) {
    if (r->k != WFF_T_LOWER && r->k != WFF_T_QUOTED && r->k != WFF_T_INTEGER)
        return wff_tptp_fail(r, WFF_TPTP_SYNTAX, what);
    out->text = r->text;
    out->len = r->len;
    wff_tptp_lex(r);
    return 1;
}
/* The inside of a record, after its opening parenthesis. first is where
   its nodes start in the arena. */
static inline int wff_tptp_body(wff_tptp_reader *r, wff_tptp_record *out, size_t first) {
    wff_node *f, *b, *next, **tail = &out->selection;
    if (out->language == WFF_TPTP_INCLUDE) {
        int quoted = r->k == WFF_T_QUOTED;
        if (!wff_tptp_label(r, &out->file, "a file name")) return 0;
        out->file.text += quoted;
        out->file.len -= 2 * (size_t)quoted;
        if (!wff_tptp_take(r, ',')) return 1;
        if (!wff_tptp_take(r, '*')) {
            if (!wff_tptp_expect(r, '[', "'[' or '*'")) return 0;
            do {
                wff_tptp_slice name;
                if (!(*tail = wff_tptp_name(r, r->text, r->len)) ||
                    !wff_tptp_label(r, &name, "a name"))
                    return 0;
                tail = &(*tail)->next;
            } while (wff_tptp_take(r, ','));
            if (!wff_tptp_expect(r, ']', "']'")) return 0;
        }
        return !wff_tptp_take(r, ',') || wff_tptp_label(r, &out->space, "a name");
    }
    if (!wff_tptp_label(r, &out->name, "a name") || !wff_tptp_expect(r, ',', "','")) return 0;
    if (r->k != WFF_T_LOWER) return wff_tptp_fail(r, WFF_TPTP_SYNTAX, "a role");
    wff_tptp_label(r, &out->role, "a role");
    if (wff_tptp_take(r, '-') && !(out->subrole = wff_tptp_skip(r)).len) return 0;
    if (!wff_tptp_expect(r, ',', "','") || !(f = wff_tptp_formula(r))) return 0;
    if (r->implicit) {
        /* Now that the free variables are counted, each index is known:
           it grows by the number of binders inside its own. Then these
           go around the formula. */
        size_t inside = 0;
        wff_tptp_forget(r, r->implicit);
        for (b = r->implicit; b; b = b->next)
            b->index = inside++;
        for (b = r->nodes + first; b < r->nodes + r->n; ++b)
            if (b->kind == WFF_INDEX && b->right) {
                b->index += b->right->index;
                b->right = NULL;
            }
        for (b = r->implicit; b; b = next) {
            next = b->next;
            b->right = b->next = NULL;
            b->index = 0;
            b->left = f;
            b->start = f->start;
            b->end = f->end;
            f = b;
        }
        r->implicit = NULL;
    }
    out->formula = f;
    out->implicit = r->nimplicit;
    if (wff_tptp_take(r, ',')) {
        if (!(out->source = wff_tptp_skip(r)).len) return 0;
        if (wff_tptp_take(r, ',') && !(out->info = wff_tptp_skip(r)).len) return 0;
    }
    return 1;
}
/* Read the next record into *out. Returns WFF_TPTP_OK, WFF_TPTP_END when
   the input has no more, or what went wrong, with the details in
   r->error: the reader then stays at that record and gives back its
   nodes, so that after WFF_TPTP_ARENA the same call can be made again
   with a larger arena. */
static inline wff_tptp_status wff_tptp_next(wff_tptp_reader *r, wff_tptp_record *out) {
    static const wff_tptp_record none;
    size_t first = r->n, language = 0;
    *out = none;
    r->error.kind = WFF_TPTP_OK;
    r->s = r->input + r->next;
    r->scope = r->implicit = NULL;
    r->nscope = r->nimplicit = 0;
    r->depth = r->type = 0;
    wff_tptp_lex(r);
    if (r->k == WFF_T_END) return r->error.kind = WFF_TPTP_END;
    out->start = (size_t)(r->text - r->input);
    while (language < 7 && (r->k != WFF_T_LOWER || r->len != strlen(wff_tptp_languages[language]) ||
                            memcmp(r->text, wff_tptp_languages[language], r->len)))
        ++language;
    r->language = out->language = (wff_tptp_language)language;
    if (language == 7)
        wff_tptp_fail(r, WFF_TPTP_SYNTAX, "thf, tff, tcf, fof, cnf, tpi or include");
    else {
        wff_tptp_lex(r);
        if (wff_tptp_expect(r, '(', "'('") && wff_tptp_body(r, out, first) &&
            wff_tptp_expect(r, ')', "')'") && r->k != '.')
            wff_tptp_fail(r, WFF_TPTP_SYNTAX, "'.'");
    }
    if (r->error.kind != WFF_TPTP_OK) {
        wff_tptp_forget(r, r->scope);
        wff_tptp_forget(r, r->implicit);
        r->n = first;
        return r->error.kind;
    }
    out->end = r->next = (size_t)(r->text - r->input) + 1;
    return WFF_TPTP_OK;
}

/* Writing. */

/* How loosely a formula binds, from the forms that need parentheses
   almost everywhere to those that never do. */
enum {
    WFF_TL_ANY,     /* c: t, a := b, a == b, a << b, [a] --> [b] */
    WFF_TL_BINARY,  /* a & b, a => b, f @ a, t > u */
    WFF_TL_UNIT,    /* a = b, a != b */
    WFF_TL_PREUNIT, /* ~ a, ![X]: a, [.] a */
    WFF_TL_ATOM
};
/* A variable in scope. It is written as a stem and a number, or as the
   stem alone, and split so that two variables have the same name only
   when both parts are the same. */
typedef struct wff_tptp_scope {
    const char *stem;
    size_t len;
    size_t number; /* one more than the number, or 0 without one */
    const struct wff_tptp_scope *parent;
} wff_tptp_scope;
typedef struct {
    FILE *out;
    wff_tptp_language language;
    int ok;
} wff_tptp_writer;

/* Name the variable of binder b under the scope parent: as the binder
   does if that is an upper word that no variable around it has. Else
   the variable keeps the word, or takes the first letter of a lower word
   as a capital, or X, and gets a number that makes it new. */
static inline void wff_tptp_bind(wff_tptp_scope *v, const wff_node *b,
                                 const wff_tptp_scope *parent) {
    static const char capitals[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    const wff_tptp_scope *s;
    size_t len = b->len, digits = 0, around = 0;
    int word = len && wff_letter((unsigned char)b->text[0]);
    for (size_t i = 0; word && i < len; ++i)
        word = wff_tptp_word((unsigned char)b->text[i]);
    /* X12 is X and 12, X007 is X00 and 7, X0 is X and 0. */
    while (word && digits < len && wff_digit((unsigned char)b->text[len - digits - 1]))
        ++digits;
    while (digits > 1 && b->text[len - digits] == '0')
        --digits;
    v->parent = parent;
    v->number = 0;
    if (!word || b->text[0] >= 'a' || digits > 9) {
        v->stem = &capitals[word ? (b->text[0] | 32) - 'a' : 'X' - 'A'];
        v->len = 1;
    } else {
        v->stem = b->text;
        v->len = len - digits;
        for (size_t i = v->len; i < len; ++i)
            v->number = v->number * 10 + (size_t)(b->text[i] - '0');
        v->number += digits > 0;
    }
    for (;;) {
        for (s = parent; s; s = s->parent)
            if (s->len == v->len && s->number == v->number && !memcmp(s->stem, v->stem, v->len))
                break;
        if (!s) return;
        /* Taken: number it, starting from how many variables are around. */
        if (!around)
            for (s = parent; s; s = s->parent)
                ++around;
        v->number = ++around;
    }
}
static inline void wff_tptp_write_variable(FILE *out, const wff_tptp_scope *v) {
    fwrite(v->stem, 1, v->len, out);
    if (v->number) fprintf(out, "%zu", v->number - 1);
}
/* Whether a name is a number that the reader gives back as that name:
   an integer or a real, without a sign and without leading zeros. */
static inline int wff_tptp_numeric(const wff_node *n) {
    const char *limit = n->text + n->len;
    int k;
    return n->kind == WFF_NAME && n->len && wff_digit((unsigned char)n->text[0]) &&
           !(n->len > 1 && n->text[0] == '0' && wff_digit((unsigned char)n->text[1])) &&
           wff_tptp_number(n->text, limit, &k) == limit && k != WFF_T_RATIONAL;
}
/* How a name is written: 0 as it is; 1 as it is, and never before
   arguments in parentheses; 2 between parentheses; 3 between quotes. */
static inline int wff_tptp_name_class(const wff_node *n) {
    wff_tptp_reader r;
    if (wff_tptp_head(n) == WFF_TPTP_TUPLE) return 0;
    if (wff_tptp_numeric(n)) return 1;
    r.input = r.s = n->text;
    r.limit = n->text + n->len;
    wff_tptp_lex(&r);
    if (r.text != n->text || r.len != n->len) return 3;
    switch (r.k) {
    case WFF_T_LOWER:
    case WFF_T_DOLLAR:
    case WFF_T_QUOTED:
    case WFF_T_DISTINCT:
        return 0;
    case WFF_T_COMBINATOR:
        return 1;
    case '&':
    case '|':
    case '=':
    case '~':
    case WFF_T_NE:
    case WFF_T_IMPL:
    case WFF_T_IF:
    case WFF_T_IFF:
    case WFF_T_XOR:
    case WFF_T_NOR:
    case WFF_T_NAND:
    case WFF_T_SHORT:
        return 2;
    default:
        return 3;
    }
}
static inline int wff_tptp_named(const wff_node *n, const char *name) {
    return n->kind == WFF_NAME && n->len == strlen(name) && !memcmp(n->text, name, n->len);
}
/* If n is a call written a == b, a << b, a > b, a * b or a + b, the
   first character of its operator, else 0. */
static inline int wff_tptp_infix(const wff_node *n) {
    return n->kind == WFF_CALL && wff_tptp_head(n->left) == WFF_TPTP_INFIX && n->right &&
                   n->right->next && !n->right->next->next
               ? n->left->text[0]
               : 0;
}
/* Whether n is an integer: such a name, without a type. */
static inline int wff_tptp_digits(const wff_node *n) {
    return wff_tptp_numeric(n) && !n->type_node &&
           wff_digits(n->text, n->text + n->len) == n->text + n->len;
}
/* Whether n is an operator with two operands, not counting the DIV of
   two integers, which is a rational number. */
static inline int wff_tptp_chained(const wff_node *n) {
    return n->kind >= WFF_AND && n->kind <= WFF_MOD &&
           !(n->kind == WFF_DIV && wff_tptp_digits(n->right) &&
             wff_tptp_digits(n->left->kind == WFF_NEG ? n->left->left : n->left));
}
/* How such an operator is written: its symbol between the operands, or
   as a function when TPTP has no symbol for it; how loosely it then
   binds, and what its operands must at least be. */
typedef struct {
    const char *text;
    int function, level, left, right;
} wff_tptp_op;
static inline wff_tptp_op wff_tptp_operator(const wff_node *n, int type) {
    static const char *const functions[] = {"$less",       "$lesseq",  "$greater",
                                            "$greatereq",  "$sum",     "$difference",
                                            "$product",    "$quotient", "$remainder_e"};
    wff_tptp_op op = {NULL, 0, WFF_TL_BINARY, WFF_TL_UNIT, WFF_TL_UNIT};
    wff_kind k = n->kind;
    if (k == WFF_AND || k == WFF_OR) {
        op.text = k == WFF_AND ? "&" : "|";
        if (n->left->kind == k) op.left = WFF_TL_BINARY;
    } else if (k == WFF_XOR || k == WFF_IFF || (k == WFF_IMPL && !type))
        op.text = k == WFF_XOR ? "<~>" : k == WFF_IFF ? "<=>" : "=>";
    else if (k == WFF_EQ || k == WFF_NE) {
        op.text = k == WFF_EQ ? "=" : "!=";
        op.level = WFF_TL_UNIT;
        op.left = op.right = WFF_TL_ATOM;
    } else if (type && (k == WFF_IMPL || k == WFF_ADD || k == WFF_MUL)) {
        /* t > u > v nests to the right, the other two to the left. */
        op.text = k == WFF_IMPL ? ">" : k == WFF_ADD ? "+" : "*";
        op.left = k != WFF_IMPL && n->left->kind == k ? WFF_TL_BINARY : WFF_TL_ATOM;
        op.right = k == WFF_IMPL && n->right->kind == k ? WFF_TL_BINARY : WFF_TL_ATOM;
    } else {
        op.text = functions[k - WFF_LT];
        op.function = 1;
        op.level = WFF_TL_ATOM;
        op.left = op.right = WFF_TL_ANY;
    }
    return op;
}
static inline void wff_tptp_write(wff_tptp_writer *w, const wff_node *n, int min,
                                  const wff_tptp_scope *scope, int type);
/* The operators and right operands of the len nodes of a chain, from top
   down its left operands, innermost first. Halving the chain keeps the
   stack shallow however long it is. min is what top must at least be. */
static inline void wff_tptp_write_chain(wff_tptp_writer *w, const wff_node *top, size_t len,
                                        int min, const wff_tptp_scope *scope, int type) {
    wff_tptp_op op;
    while (len > 1) {
        const wff_node *mid = top, *above = top;
        size_t half = len / 2;
        for (size_t i = 0; i < half; ++i) {
            above = mid;
            mid = mid->left;
        }
        wff_tptp_write_chain(w, mid, len - half, wff_tptp_operator(above, type).left, scope, type);
        len = half;
    }
    op = wff_tptp_operator(top, type);
    if (op.function)
        fputs(", ", w->out);
    else
        fprintf(w->out, " %s ", op.text);
    wff_tptp_write(w, top->right, op.right, scope, type);
    if (op.function) fputc(')', w->out);
    if (op.level < min) fputc(')', w->out);
}
/* At most count nodes of a list, between commas. */
static inline void wff_tptp_write_list(wff_tptp_writer *w, const wff_node *a, size_t count,
                                       const wff_tptp_scope *scope, int type) {
    for (; a && count; a = a->next, --count) {
        wff_tptp_write(w, a, WFF_TL_ANY, scope, type);
        if (a->next && count > 1) fputs(", ", w->out);
    }
}
/* The variables of a quantifier, then its body. Those of one list share
   a frame, sixteen at a time, so that a long list takes little stack. */
static inline void wff_tptp_write_binders(wff_tptp_writer *w, const wff_node *n,
                                          const wff_tptp_scope *scope, int type, int first) {
    wff_tptp_scope block[16];
    for (size_t i = 0;; n = n->left) {
        wff_tptp_bind(&block[i], n, scope);
        fputs(first ? "[" : ", ", w->out);
        wff_tptp_write_variable(w->out, &block[i]);
        if (n->type_node) {
            fputs(": ", w->out);
            wff_tptp_write(w, n->type_node, WFF_TL_BINARY, scope, 1);
        }
        scope = &block[i++];
        first = 0;
        if (n->left->kind != n->kind) break;
        if (i == sizeof block / sizeof *block) {
            wff_tptp_write_binders(w, n->left, scope, type, 0);
            return;
        }
    }
    fputs("]: ", w->out);
    wff_tptp_write(w, n->left, w->language == WFF_TPTP_TCF ? WFF_TL_BINARY : WFF_TL_UNIT, scope,
                   type);
}
/* Write n where something that binds at least as tightly as min must
   stand, under the variables of scope. type: n is a type. */
static inline void wff_tptp_write(wff_tptp_writer *w, const wff_node *n, int min,
                                  const wff_tptp_scope *scope, int type) {
    FILE *out = w->out;
    const wff_node *a = n, *head = n->left;
    const wff_tptp_scope *v = scope;
    wff_tptp_form form = WFF_TPTP_APPLY;
    size_t count = 0, functional = 0, i;
    int level = WFF_TL_ATOM, thf = w->language == WFF_TPTP_THF, c;
    if (wff_tptp_chained(n)) {
        /* The chain of left operands opens here and closes above. */
        int m = min;
        for (; wff_tptp_chained(a); a = a->left, ++count) {
            wff_tptp_op op = wff_tptp_operator(a, type);
            if (op.level < m) fputc('(', out);
            if (op.function) fprintf(out, "%s(", op.text);
            m = op.left;
        }
        wff_tptp_write(w, a, m, scope, type);
        wff_tptp_write_chain(w, n, count, min, scope, type);
        return;
    }
    switch (n->kind) {
    case WFF_NAME:
        if (n->type_node) level = WFF_TL_ANY;
        break;
    case WFF_BINDING:
    case WFF_SEQUENT:
        level = WFF_TL_ANY;
        break;
    case WFF_NOT:
        level = WFF_TL_PREUNIT;
        break;
    case WFF_FORALL:
    case WFF_EXISTS:
    case WFF_EPSILON:
    case WFF_LAMBDA:
        level = w->language == WFF_TPTP_TCF ? WFF_TL_BINARY : WFF_TL_PREUNIT;
        break;
    case WFF_CALL:
        for (a = n->right; a; a = a->next)
            ++count;
        form = wff_tptp_head(head);
        if (form != WFF_TPTP_APPLY && form != WFF_TPTP_TUPLE &&
            count != (form == WFF_TPTP_INFIX ? 2 : 1))
            form = WFF_TPTP_APPLY; /* not a tree of the reader: its head will go between quotes */
        else if (form == WFF_TPTP_INFIX)
            level = head->text[0] == '=' || head->text[0] == '<' ? WFF_TL_ANY : WFF_TL_BINARY;
        else if (form == WFF_TPTP_PREFIX)
            level = WFF_TL_PREUNIT;
        if (form == WFF_TPTP_APPLY) {
            /* f(a, b) where the language has it, and for the functions
               that are written so everywhere. */
            if (head->kind == WFF_CONTEXT)
                functional = thf ? 0 : count;
            else if (head->kind == WFF_NAME && !head->type_node && wff_tptp_name_class(head) % 3 == 0)
                functional = !thf || wff_tptp_named(head, "$distinct")                     ? count
                             : wff_tptp_named(head, "$let") || wff_tptp_named(head, "$ite") ? 3
                                                                                            : 0;
            if (functional > count) functional = count;
            if (functional < count) level = WFF_TL_BINARY;
        }
        break;
    default:
        break;
    }
    if (level < min) fputc('(', out);
    switch (n->kind) {
    case WFF_NAME:
        c = wff_tptp_name_class(n);
        if (c == 2) fputc('(', out);
        if (c == 3) fputc('\'', out);
        for (i = 0; i < n->len; ++i) {
            if (c == 3 && (n->text[i] == '\'' || n->text[i] == '\\')) fputc('\\', out);
            fputc(n->text[i], out);
        }
        if (c >= 2) fputc(c == 2 ? ')' : '\'', out);
        if (n->type_node) {
            fputs(": ", out);
            wff_tptp_write(w, n->type_node, WFF_TL_BINARY, scope, 1);
        }
        break;
    case WFF_INDEX:
        /* A variable that nothing here binds is free. */
        for (i = n->index; v && i; --i)
            v = v->parent;
        if (n->text)
            fprintf(out, "Free_%.*s", (int)n->len, n->text);
        else if (v)
            wff_tptp_write_variable(out, v);
        else
            fprintf(out, "Free_%zu", i);
        break;
    case WFF_NOT:
        fputc('~', out);
        wff_tptp_write(w, n->left, WFF_TL_PREUNIT, scope, type);
        break;
    case WFF_NEG:
        if (wff_tptp_numeric(n->left) && !n->left->type_node)
            fprintf(out, "-%.*s", (int)n->left->len, n->left->text);
        else {
            fputs("$uminus(", out);
            wff_tptp_write(w, n->left, WFF_TL_ANY, scope, type);
            fputc(')', out);
        }
        break;
    case WFF_DIV:
        wff_tptp_write(w, n->left, WFF_TL_ATOM, scope, type);
        fprintf(out, "/%.*s", (int)n->right->len, n->right->text);
        break;
    case WFF_FORALL:
    case WFF_EXISTS:
    case WFF_EPSILON:
    case WFF_LAMBDA:
        fputs(n->kind == WFF_FORALL   ? type ? "!>" : "!"
              : n->kind == WFF_EXISTS ? type ? "?*" : "?"
              : n->kind == WFF_LAMBDA ? "^"
                                      : "@+",
              out);
        wff_tptp_write_binders(w, n, scope, type, 1);
        break;
    case WFF_BINDING:
        wff_tptp_write(w, n->left, WFF_TL_BINARY, scope, type);
        fputs(" := ", out);
        wff_tptp_write(w, n->right, WFF_TL_BINARY, scope, type);
        break;
    case WFF_SEQUENT:
        for (a = n->left; a; a = a == n->left ? n->right : NULL) {
            fputc('[', out);
            wff_tptp_write_list(w, a->kind == WFF_CONTEXT ? a->left : a,
                                a->kind == WFF_CONTEXT ? SIZE_MAX : 1, scope, type);
            fputs(a == n->left ? "] --> " : "]", out);
        }
        break;
    case WFF_CONTEXT:
        fputc('{', out);
        wff_tptp_write_list(w, n->left, SIZE_MAX, scope, type);
        fputc('}', out);
        break;
    case WFF_CALL:
        a = n->right;
        if (form == WFF_TPTP_TUPLE) {
            fputc('[', out);
            wff_tptp_write_list(w, a, SIZE_MAX, scope, type);
            fputc(']', out);
        } else if (form == WFF_TPTP_HASH) {
            fputc('#', out);
            wff_tptp_write(w, a, WFF_TL_ATOM, scope, type);
        } else if (form == WFF_TPTP_PREFIX) {
            fprintf(out, "%.*s ", (int)head->len, head->text);
            wff_tptp_write(w, a, WFF_TL_PREUNIT, scope, type);
        } else if (form == WFF_TPTP_INFIX) {
            /* a > b > c nests to the right, a * b * c to the left, and
               the operands of == and << are whole formulas. */
            int c = head->text[0], operand = c == '=' || c == '<' ? WFF_TL_BINARY : WFF_TL_ATOM;
            wff_tptp_write(w, a, c != '>' && wff_tptp_infix(a) == c ? WFF_TL_BINARY : operand,
                           scope, type);
            fprintf(out, " %.*s ", (int)head->len, head->text);
            wff_tptp_write(w, a->next,
                           c == '>' && wff_tptp_infix(a->next) == c ? WFF_TL_BINARY : operand, scope,
                           type);
        } else {
            wff_tptp_write(w, head, WFF_TL_ATOM, scope, type);
            if (functional) {
                fputs(head->kind == WFF_CONTEXT ? " @ (" : "(", out);
                wff_tptp_write_list(w, a, functional, scope, type);
                fputc(')', out);
                for (i = 0; i < functional; ++i)
                    a = a->next;
            }
            for (; a; a = a->next) {
                fputs(" @ ", out);
                wff_tptp_write(w, a, WFF_TL_ATOM, scope, type);
            }
        }
        break;
    default:
        w->ok = 0;
    }
    if (level < min) fputc(')', out);
}
/* A formula under its first implicit binders, which are not written:
   their variables are free in the text. */
static inline void wff_tptp_write_open(wff_tptp_writer *w, const wff_node *f, size_t implicit,
                                       const wff_tptp_scope *scope) {
    wff_tptp_scope block[16];
    size_t i = 0;
    for (; implicit && f->kind == WFF_FORALL && i < sizeof block / sizeof *block; f = f->left) {
        wff_tptp_bind(&block[i], f, scope);
        scope = &block[i++];
        --implicit;
    }
    if (implicit && f->kind == WFF_FORALL)
        wff_tptp_write_open(w, f, implicit, scope);
    else
        wff_tptp_write(w, f, WFF_TL_ANY, scope, 0);
}
/* Write n in TPTP syntax. The language says how to apply: THF writes
   f @ a, the others f(a). Operators that TPTP has no symbol for become
   its functions, as a + b is $sum(a, b), a name that TPTP could not read
   goes between quotes, and a variable takes the name of its binder,
   changed if need be to an upper word that is free there. Returns 0 if n
   has a substitution, which TPTP cannot say and which is left out. */
static inline int wff_tptp_print(FILE *out, const wff_node *n, wff_tptp_language language) {
    wff_tptp_writer w = {out, language, 1};
    wff_tptp_write(&w, n, WFF_TL_ANY, NULL, 0);
    return w.ok;
}
static inline void wff_tptp_put(FILE *out, const char *before, wff_tptp_slice s) {
    fputs(before, out);
    fwrite(s.text, 1, s.len, out);
}
/* Write a record, without a newline. What wff_tptp_next read comes out
   as text that it reads as the same record, laid out anew. One case
   differs: a <= b is written b => a, and free variables that first occur
   there in another order get their binders in that order. Returns 0 as
   wff_tptp_print does. */
static inline int wff_tptp_print_record(FILE *out, const wff_tptp_record *rec) {
    wff_tptp_writer w = {out, rec->language, 1};
    fprintf(out, "%s(", wff_tptp_languages[rec->language]);
    if (rec->language == WFF_TPTP_INCLUDE) {
        wff_tptp_put(out, "'", rec->file);
        fputc('\'', out);
        if (rec->selection || rec->space.len) fputs(rec->selection ? ", [" : ", *", out);
        for (const wff_node *a = rec->selection; a; a = a->next)
            fprintf(out, "%.*s%s", (int)a->len, a->text, a->next ? ", " : "]");
        if (rec->space.len) wff_tptp_put(out, ", ", rec->space);
    } else {
        wff_tptp_put(out, "", rec->name);
        wff_tptp_put(out, ", ", rec->role);
        if (rec->subrole.len) wff_tptp_put(out, "-", rec->subrole);
        fputs(", ", out);
        wff_tptp_write_open(&w, rec->formula, rec->implicit, NULL);
        if (rec->source.len) wff_tptp_put(out, ", ", rec->source);
        if (rec->info.len) wff_tptp_put(out, ", ", rec->info);
    }
    fputs(").", out);
    return w.ok;
}

#endif
