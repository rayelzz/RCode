#include "os/curl.h"
#include "os/proc.h"
#include "base/util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <uv.h>

/* a curl config string: quoted, its quotes and backslashes escaped, no line breaks */
static void cfg_str(yc_buf *b, const char *s) {
    yc_buf_puts(b, "\"");
    for (; s && *s; s++) {
        if (*s == '"' || *s == '\\') yc_buf_append(b, "\\", 1);
        if ((unsigned char)*s >= 0x20) yc_buf_append(b, s, 1);
    }
    yc_buf_puts(b, "\"\n");
}

/* headers: NULL, or a NULL ended list sent instead of the key's two (a profile's own mapping: its header, its key in it);
 * method NULL: GET; body: POST's, NULL none */
static bool write_cfg_ex(const char *path, const char *url, const char *key, const char *method, const char *const *headers, const char *body) {
    yc_buf b = { 0 };
    bool tool = strstr(path, "-tool") && body && method && !strcmp(method,"POST");
    yc_buf_puts(&b, "silent\nshow-error\n");
    if (!tool) yc_buf_puts(&b,"location\n");
    char *t = yc_printf("max-time = %d\n", tool ? 100 : YC_CURL_SECONDS);
    yc_buf_puts(&b, t);
    free(t);
    yc_buf_puts(&b, "write-out = \"\\n%{http_code}\"\nurl = ");
    cfg_str(&b, url);
    if (method && *method) { yc_buf_puts(&b, "request = "); cfg_str(&b, method); }
    if (body) { yc_buf_puts(&b, "data-raw = "); cfg_str(&b, body); }
    for (int i = 0; headers && headers[i]; i++) { yc_buf_puts(&b, "header = "); cfg_str(&b, headers[i]); }
    if (!headers && key && *key) {
        char *h = yc_printf("Authorization: Bearer %s", key);
        yc_buf_puts(&b, "header = ");
        cfg_str(&b, h);
        free(h);
        h = yc_printf("x-api-key: %s", key);
        yc_buf_puts(&b, "header = ");
        cfg_str(&b, h);
        free(h);
    }
    yc_buf_puts(&b, "header = \"anthropic-version: 2023-06-01\"\n");
    uv_fs_t req;
    int fd = uv_fs_open(NULL, &req, path, UV_FS_O_WRONLY | UV_FS_O_CREAT | UV_FS_O_TRUNC, 0600, NULL);
    uv_fs_req_cleanup(&req);
    bool ok = fd >= 0;
    if (ok) {
        uv_buf_t buf = uv_buf_init(b.p, (unsigned)b.len);
        ok = uv_fs_write(NULL, &req, fd, &buf, 1, -1, NULL) == (int)b.len;
        uv_fs_req_cleanup(&req);
        uv_fs_close(NULL, &req, fd, NULL);
        uv_fs_req_cleanup(&req);
    }
    yc_buf_free(&b);
    return ok;
}

int yc_curl_run(const char *cfg, const char *url, const char *key, const char *method, const char *const *headers, const char *data,
                char **out, size_t *body, int *why) {
    *out = NULL;
    *body = 0;
    *why = YC_CURL_OK;
    if (!write_cfg_ex(cfg, url, key, method, headers, data)) { *why = YC_CURL_FILE; return 0; }
    char *argv[] = { "curl", "-K", (char *)cfg, NULL };
    int rc = yc_run(NULL, argv, NULL, out, YC_CURL_BODY_MAX);
    remove(cfg);
    if (rc == YC_RUN_FAILED && !*out) { *why = YC_CURL_MISSING; return 0; }
    if (rc == YC_RUN_TIMEOUT || rc == YC_RUN_CANCELLED) { free(*out); *out = NULL; *why = YC_CURL_SLOW; return 0; }
    const char *nl = *out ? strrchr(*out, '\n') : NULL;
    *body = nl ? (size_t)(nl - *out) : 0;
    return nl ? atoi(nl + 1) : 0;
}
