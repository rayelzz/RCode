/* An HTTPS request with the computer's curl (it comes with macOS, Windows 10 and the Linux distributions): RCode has no TLS of
 * its own. The URL and the headers go in a config file of curl's (-K), 0600 and removed after: a key is never in a command line. */
#ifndef YC_CURL_H
#define YC_CURL_H
#include <stddef.h>

#define YC_CURL_SECONDS 20             /* a request's time, curl's --max-time (a job's own deadline a little more) */
#define YC_CURL_BODY_MAX (8u << 20)    /* an answer's bytes read at most: past it, an error */
enum { YC_CURL_OK, YC_CURL_FILE, YC_CURL_MISSING, YC_CURL_SLOW };   /* the config could not be written; curl did not run; stopped */

/* On a pool thread. cfg: where its config goes for as long as it runs; headers: a NULL ended list, NULL: key's two (Bearer and
 * x-api-key); method NULL: GET; data: the body, NULL none. A POST whose cfg has "-tool" in its name gets longer and follows no
 * redirect. Returns the HTTP status, 0 no answer (*why); *out all it wrote, malloc'd (the answer, its length *body, then a
 * line with the status), NULL when there is nothing. */
int yc_curl_run(const char *cfg, const char *url, const char *key, const char *method, const char *const *headers, const char *data,
                char **out, size_t *body, int *why);

#endif
