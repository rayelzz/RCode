/* RK_FORGE's data and CMD_FORGE: a repository's pull requests and issues, as gh gives them, condensed by the core
 * (core/git/forgeparse.c) and shown by the client (ui/views/forge.c).
 *
 * The key: id a root, path what is wanted: "repo", "pr \t open|closed \t words", "issue \t open|closed \t words" (a list,
 * words GitHub's search, "" all), "pr#12", "issue#3" (one, whole), "diff#12" (its patch: plain text, not records).
 *
 * The data: records, a tag byte first, then its fields, every field ended by a NUL (none inside: the core takes them
 * out). A client reads them with yc_forge_next. Times are Unix seconds, 0 not known. */
#ifndef YC_PROTO_FORGE_H
#define YC_PROTO_FORGE_H

#include <stdbool.h>
#include <stddef.h>

#define YC_FORGE_LIST 50                  /* a list's rows; more: FR_MORE */
#define YC_FORGE_NOTES 100                /* a page's comments, reviews and checks, each: the newest; the rest counted in FR_CUT */
#define YC_FORGE_FILES 300
#define YC_FORGE_BODY (64u << 10)         /* a description's bytes; a comment's: YC_FORGE_NOTE (longer: cut, "…" after it) */
#define YC_FORGE_NOTE (16u << 10)
#define YC_FORGE_PATCH (512u << 10)
#define YC_FORGE_QUERY 200                /* the words searched, bytes */
#define YC_FORGE_COMMENT (60u << 10)      /* a comment written here (GitHub takes 65536 characters) */

/* the tags, each with its fields */
enum {
    FR_REPO = 'r',      /* FR_REPO_*: once in "repo" */
    FR_ROW = 'i',       /* FR_* below: a list's row */
    FR_MORE = 'm',      /* (none): the list stopped at YC_FORGE_LIST */
    FR_HEAD = 'h',      /* FR_* below: the page's own */
    FR_BODY = 'b',      /* text */
    FR_NOTE = 'c',      /* FN_*: a comment or a review, oldest first */
    FR_CHECK = 'k',     /* FK_*: a check, failed ones first, then waiting, passed, skipped */
    FR_FILE = 'f',      /* path, lines added, lines removed */
    FR_CUT = 'x'        /* the tag cut short, how many were left out */
};
enum { FR_REPO_NAME, FR_REPO_URL, FR_REPO_ROLE, FR_REPO_METHODS, FR_REPO_DEFAULT, FR_REPO_ISSUES, FR_REPO_FIELDS };
        /* role GitHub's (READ, TRIAGE, WRITE, MAINTAIN, ADMIN); methods some of "msr" (merge, squash, rebase), default one;
         * issues "1" when it has them */
enum { FR_NUMBER, FR_STATE, FR_TITLE, FR_AUTHOR, FR_UPDATED, FR_HEAD_REF, FR_BASE_REF, FR_REVIEW, FR_PASSED, FR_FAILED, FR_WAITING,
       FR_LABELS, FR_ROW_FIELDS,
       FR_CREATED = FR_ROW_FIELDS, FR_OID, FR_URL, FR_ADDED, FR_REMOVED, FR_CHANGED, FR_MERGE, FR_HEAD_FIELDS };
        /* state "o" open, "d" a draft, "m" merged, "c" closed; review "a" approved, "x" changes asked for, "r" one needed, ""
         * none; labels "rrggbb name" each, \x1f between; merge "y" it can be merged, "n" conflicts, "b" the branch's rules
         * do not let it yet, "u" they want the branch brought up to date first, "?" GitHub is still working it out, "" not open or an issue */
enum { FN_AUTHOR, FN_AT, FN_KIND, FN_TEXT, FN_FIELDS };   /* kind "c" a comment; a review: "a" approved, "x" changes asked for, "r" remarks,
                                                           * "d" dismissed (text may be "": remarks on lines, on GitHub's page) */
enum { FK_STATE, FK_NAME, FK_URL, FK_FIELDS };            /* state "f" failed, "w" waiting or running, "p" passed, "s" skipped */
#define YC_FORGE_FIELDS FR_HEAD_FIELDS

/* The next record of [*p, end): its tag, its fields in f (the missing ones ""), *p after it; 0 at the end, or when what
 * is left is no whole record. The fields point into the data. */
int yc_forge_next(const char **p, const char *end, const char *f[YC_FORGE_FIELDS]);
int yc_forge_fields(int tag);             /* how many a tag has; -1 not a tag */

/* a page's key: "pr#12" -> true, *pr, *n 12 (1 to 2^31-1, digits only) */
bool yc_forge_item(const char *path, bool *pr, int *n);

/* CMD_FORGE (thread the root, i1 the op, i2 the number, seq the client's request, echoed): COMMENT i3 1 a pull request's,
 * 0 an issue's, s1 the text; MERGE i3 how ('m', 's', 'r'), s1 the commit it was looked at (merged only if it is still the
 * branch's last). Its answer is EV_GIT_DONE with i2 CMD_FORGE, i3 the op, seq. */
enum { YC_FORGE_OP_COMMENT = 1, YC_FORGE_OP_MERGE };

#endif
