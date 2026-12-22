/* What gh prints about a repository's pull requests and issues (its --json), made into the records the client shows
 * (proto/forge.h). Pure: no I/O, any bytes (fuzz_forge). */
#ifndef YC_FORGEPARSE_H
#define YC_FORGEPARSE_H

#include "proto/forge.h"
#include <stdint.h>

/* what a key's path asks for (proto/forge.h); false: not one of them */
typedef struct {
    enum { YC_FORGE_REPO = 1, YC_FORGE_ROWS, YC_FORGE_PAGE, YC_FORGE_DIFF } what;
    bool pr, closed;                      /* ROWS: pull requests (else issues), the closed ones */
    int number;                           /* PAGE, DIFF */
    char query[YC_FORGE_QUERY + 1];       /* ROWS: the words, "" none */
} yc_forge_spec;
bool yc_forge_spec_parse(const char *path, yc_forge_spec *s);

/* gh's JSON for s (n bytes) as records, malloc'd, *out_n their length; NULL when it is not of that shape */
char *yc_forge_records(const yc_forge_spec *s, const char *json, size_t n, size_t *out_n);

/* Why gh failed, from its exit status and what it said: a message for the person (malloc'd). One that may pass by itself
 * (no network just now) starts with YC_ERR_TRANSIENT's mark. */
char *yc_forge_why(int rc, const char *said);
#define YC_FORGE_NO_GH (-100)   /* rc: gh is not installed (yc_env_which) */

int64_t yc_forge_time(const char *iso);   /* "2026-12-21T04:21:38Z" as Unix seconds; 0 not a time, or before 1970 */

#endif
