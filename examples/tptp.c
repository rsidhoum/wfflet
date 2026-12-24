/* Read a TPTP problem and print each formula in wfflet's notation. */
#include "wffprint.h"
#include "wfftptp.h"
#include <stdlib.h>

int main(void) {
    static char text[1 << 20];
    size_t len = fread(text, 1, sizeof text, stdin);
    wff_tptp_reader r = {.input = text, .limit = text + len, .cap = 1024};
    wff_tptp_record record;
    wff_tptp_status status = WFF_TPTP_ARENA;
    r.nodes = malloc(r.cap * sizeof *r.nodes);
    /* Each record reuses the arena. A record that does not fit is read
       again once the arena is larger. */
    for (; r.nodes; r.n = 0) {
        status = wff_tptp_next(&r, &record);
        if (status == WFF_TPTP_ARENA) {
            free(r.nodes);
            r.nodes = malloc((r.cap *= 2) * sizeof *r.nodes);
        } else if (status != WFF_TPTP_OK)
            break;
        else if (record.language != WFF_TPTP_INCLUDE) {
            printf("%.*s, %.*s: ", (int)record.name.len, record.name.text, (int)record.role.len,
                   record.role.text);
            wff_print(stdout, record.formula);
            putchar('\n');
        }
    }
    if (status == WFF_TPTP_SYNTAX || status == WFF_TPTP_DEPTH)
        printf("Error at byte %zu: expected %s\n", r.error.offset, r.error.expected);
    free(r.nodes);
    return status != WFF_TPTP_END;
}
