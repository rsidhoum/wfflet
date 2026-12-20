#ifndef WFFLET_IO_H
#define WFFLET_IO_H

#include "print.h"
#include <stdlib.h>
#include <stdint.h>
#include <errno.h>

typedef int (*example_handler)(const char *input, size_t len,
                              wff_node *arena, wff_node *root);

/* Submit a formula, retaining the source and AST until the handler returns. */
static inline int example_submit(char *s, size_t len, FILE *diag, example_handler handle) {
    wff_node *arena, *root;
    wff_error error;
    int status = 1;
    s[len] = '\0';
    if (memchr(s, 0, len)) fputs("Unexpected NUL byte\n", diag);
    else if (strspn(s, " \t\r\n\v\f") == len) return 0;
    else if (len >= SIZE_MAX / sizeof *arena ||
             !(arena = malloc((len + 1) * sizeof *arena)))
        fputs("Out of memory\n", diag);
    else {
        root = wff_parse(s, len, arena, len + 1, NULL, &error);
        if (root) status = handle(s, len, arena, root);
        else fprintf(diag, "Parse error at byte %zu\n", error.offset);
        free(arena);
    }
    if (fflush(stdout) == EOF || ferror(stdout)) status = 1;
    if (diag != stdout && fflush(diag) == EOF) status = 1;
    return status;
}

/* Submit each nonblank line immediately; EOF submits any final line. */
static inline int example_stream(FILE *in, const char *name, FILE *diag,
                                 example_handler handle) {
    size_t cap = 256, len = 0;
    char *s = malloc(cap), *tmp;
    int ch, status = 0;
    if (!s) { fputs("Out of memory\n", diag); return 1; }
    while ((ch = fgetc(in)) != EOF) {
        if (ch == '\n') {
            status |= example_submit(s, len, diag, handle);
            len = 0; continue;
        }
        if (len + 1 == cap) {
            if (cap > SIZE_MAX / 2 || !(tmp = realloc(s, cap *= 2))) {
                fputs("Out of memory\n", diag); status = 1; goto done;
            }
            s = tmp;
        }
        s[len++] = (char)ch;
    }
    if (ferror(in)) { fprintf(diag, "%s: read error\n", name); status = 1; }
    else status |= example_submit(s, len, diag, handle);
done:
    free(s); fflush(diag);
    return status;
}

/* Process positional filenames in order; "-" and no arguments use stdin. */
static inline int example_run(int argc, char **argv, FILE *diag, example_handler handle) {
    int i, status = 0;
    FILE *in;
    if (argc == 1) return example_stream(stdin, "-", diag, handle);
    for (i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "-")) status |= example_stream(stdin, "-", diag, handle);
        else if (!(in = fopen(argv[i], "r"))) {
            fprintf(diag, "%s: %s\n", argv[i], strerror(errno)); fflush(diag); status = 1;
        } else {
            status |= example_stream(in, argv[i], diag, handle);
            if (fclose(in) == EOF) { fprintf(diag, "%s: close error\n", argv[i]); status = 1; }
        }
    }
    return status;
}

#endif
