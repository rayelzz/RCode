#include "core/mcp/html_source.h"
#include "base/util.h"
#include <uv.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <fcntl.h>
#ifndef _WIN32
#include <strings.h>
#include <sys/stat.h>
#endif

extern const char yc_html_bootstrap[];

bool yc_html_id(const char *id) {
    return id && strlen(id) == 32 && strspn(id, "0123456789abcdef") == 32;
}

bool yc_html_chars(const char *s, size_t limit) {
    if (!s || !*s) return false;
    for (; *s; s++) if (((unsigned char)*s & 192) != 128 && !limit--) return false;
    return true;
}

static const char *skip_space(const char *s) {
    while (isspace((unsigned char)*s)) s++;
    return s;
}

static bool starts(const char *s, const char *prefix) {
    return !strncasecmp(s, prefix, strlen(prefix));
}

static bool under(const char *file, const char *dir) {
    size_t n=strlen(dir);
    while (n>1 && dir[n-1]=='/') n--;
    return n && !strncasecmp(file,dir,n) && (!file[n] || file[n]=='/');
}

/* 只检查样式中的长度；代码、注释、文案里的“100vh”是普通文字。 */
static bool viewport(const char *s, const char *end, char *inline_page) {
    for (; s < end; s++) {
        if (starts(s, "url(")) {
            const char *p = s + 4;
            char quoted = 0;
            for (; p < end; p++) {
                if (*p == '\\' && p + 1 < end) { p++; continue; }
                if (quoted) { if (*p == quoted) quoted = 0; }
                else if (*p == '"' || *p == '\'') quoted = *p;
                else if (*p == ')') break;
            }
            if (p >= end) break;
            s = p;
        } else if (*s == '/' && s[1] == '*') {
            const char *p = strstr(s + 2, "*/");
            if (!p || p >= end) break;
            s = p + 1;
        } else if (*s == '"' || *s == '\'') {
            char quote = *s;
            while (++s < end && *s != quote) if (*s == '\\' && s + 1 < end) s++;
            if (s == end) break;
        } else if (isdigit((unsigned char)*s)) {
            const char *p = s + 1;
            if (*p && strchr("sldSLD", *p)) p++;
            size_t k = starts(p,"vh") || starts(p,"vb") ? 2 : starts(p,"vmax") ? 4 : 0;
            if (k && !isalnum((unsigned char)p[k]) && p[k] != '-' && p[k] != '_') {
                if (!inline_page) return true;
                /* 直接回复无法退回给工具重排。改按卡片宽度计算，避免高度自撑。 */
                size_t offset = (size_t)(p - inline_page);
                memcpy(&inline_page[offset], k == 4 ? "vw  " : "vw", k);
            }
        }
    }
    return false;
}

/* 不打开管道、设备或多处硬链接的文件。解析后再检查一次实际读取的句柄。 */
static char *read_local(const char *path, const char *private_dir, size_t limit, size_t *n, const char **error) {
    if (!path || !yc_path_absolute(path) || starts(path, "//") || starts(path, "\\\\")) return NULL;
    uv_fs_t req;
    if (uv_fs_realpath(NULL, &req, path, NULL) < 0) { uv_fs_req_cleanup(&req); return NULL; }
    char *real = yc_path_fwd_dup(req.ptr);
    uv_fs_req_cleanup(&req);
    /* 两端都取真实路径，避免 /var 与 /private/var、符号链接等别名让同一目录看起来不同。 */
    bool blocked=under(real,private_dir) || starts(real,"//");
    if (!uv_fs_realpath(NULL,&req,private_dir,NULL)) {
        yc_path_fwd(req.ptr);
        blocked=blocked || under(real,req.ptr);
    }
    uv_fs_req_cleanup(&req);
    for (const char *s=real;!blocked && (s=strchr(s,'/'));s++)
        blocked=starts(s,"/.rcode/") || starts(s,"/.rcode-dev/") || starts(s,"/.rcode-c99/");
    const char *dot = strrchr(real, '.');
    if (limit == YC_PAGE_MAX && (!dot || (strcasecmp(dot, ".html") && strcasecmp(dot, ".htm")))) blocked = true;
    if (blocked) { free(real); return NULL; }
    int flags = O_RDONLY;
#ifndef _WIN32
    flags |= O_NONBLOCK | O_NOFOLLOW;
#endif
    uv_file fd = uv_fs_open(NULL, &req, real, flags, 0, NULL);
    uv_fs_req_cleanup(&req);
    free(real);
    if (fd < 0) return NULL;
    int rc = uv_fs_fstat(NULL, &req, fd, NULL);
    uv_stat_t st = req.statbuf;
    uv_fs_req_cleanup(&req);
    char *data = NULL;
    if (!rc && (st.st_mode & 0170000) == 0100000 && st.st_nlink == 1 && st.st_size > 0) {
        if (st.st_size > limit) *error = limit == YC_PAGE_MAX ? "HTML 文件超过 25 MiB" : "单张本地图片超过 10 MiB";
        else {
            data = malloc((size_t)st.st_size + 1);
            *n = 0;
            while (data && *n < st.st_size) {
                uv_buf_t chunk = uv_buf_init(data + *n, (unsigned)(st.st_size - *n));
                int got = uv_fs_read(NULL, &req, fd, &chunk, 1, -1, NULL);
                uv_fs_req_cleanup(&req);
                if (got <= 0) { free(data); data = NULL; break; }
                *n += (size_t)got;
            }
            if (data) data[*n] = 0;
        }
    }
    uv_fs_close(NULL, &req, fd, NULL);
    uv_fs_req_cleanup(&req);
    return data;
}

static const char *mime_type(const char *path) {
    const char *mime = yc_image_mime(path);
    if (mime) return mime;
    const char *ext = strrchr(path, '.');
    if (ext && !strcasecmp(ext, ".svg")) return "image/svg+xml";
    if (ext && !strcasecmp(ext, ".bmp")) return "image/bmp";
    if (ext && !strcasecmp(ext, ".ico")) return "image/x-icon";
    if (ext && !strcasecmp(ext, ".avif")) return "image/avif";
    return NULL;
}

static bool image_bytes(const char *mime, const char *b, size_t n) {
    if (!strcmp(mime, "image/svg+xml")) {
        const char *s = skip_space(b);
        if (starts(s, "<?xml") && strstr(s, "?>")) s = skip_space(strstr(s, "?>") + 2);
        return starts(s, "<svg") && (s[4] == '>' || isspace((unsigned char)s[4]));
    }
    if (n < 12) return false;
    if (!strcmp(mime, "image/png")) return !memcmp(b, "\x89PNG\r\n\x1a\n", 8);
    if (!strcmp(mime, "image/jpeg")) return !memcmp(b, "\xff\xd8\xff", 3);
    if (!strcmp(mime, "image/gif")) return !memcmp(b, "GIF8", 4);
    if (!strcmp(mime, "image/webp")) return !memcmp(b, "RIFF", 4) && !memcmp(b + 8, "WEBP", 4);
    if (!strcmp(mime, "image/avif")) return !memcmp(b + 4, "ftypavi", 7);
    if (!strcmp(mime, "image/bmp")) return !memcmp(b, "BM", 2);
    return !strcmp(mime, "image/x-icon") && !memcmp(b, "\0\0\1\0", 4);
}

static const char *until(const char *p, const char *end) {
    for (; *p; p++) if (*p == *end && starts(p, end)) break;
    return p;
}

static const char *tag_end(const char *p) {
    while (*p && *p != '>') {
        if (*p == '\'' || *p == '"') {
            const char *next = strchr(p + 1, *p);
            if (!next) return p + strlen(p);
            p = next;
        }
        p++;
    }
    return *p ? p + 1 : p;
}

static const char *bootstrap_at(const char *s) {
    const char *at = skip_space(s);
    while (starts(at, "<!--")) {
        const char *end = strstr(at + 4, "-->");
        if (!end) return at;
        at = skip_space(end + 3);
    }
    if (starts(at, "<!doctype")) at = skip_space(tag_end(at));
    if (starts(at, "<html")) at = skip_space(tag_end(at));
    if (starts(at, "<head") && (at[5] == '>' || isspace((unsigned char)at[5]))) at = tag_end(at);
    return at;
}

static char *prepare(const char *html, const char *path, const char *private_dir, bool local,
                     yyjson_mut_doc *doc, yyjson_mut_val *missing, const char **error, char *inline_page) {
    size_t n = 0;
    char *owned = NULL;
    *error = NULL;
    if (path) {
        if (!local) { *error = "当前会话请直接传 html，并将本地资源嵌入页面"; return NULL; }
        html = owned = read_local(path, private_dir, YC_PAGE_MAX, &n, error);
        const char *p = html ? skip_space(html) : "";
        if (!html || memchr(html, 0, n) || (!starts(p, "<!doctype html") && !starts(p, "<html"))) {
            if (!*error) *error = "请传入可读取的完整 HTML 文件绝对路径";
            free(owned);
            return NULL;
        }
    } else if (!yc_html_chars(html, YC_PAGE_INLINE_CHARS)) {
        *error = "内联 HTML 需为 1 至 512000 个字符";
        return NULL;
    }
    yc_buf out = {0};
    const char *at = bootstrap_at(html);
    if (!starts(skip_space(html), "<!doctype")) yc_buf_puts(&out, "<!doctype html>");
    yc_buf_append(&out, html, (size_t)(at - html));
    if (inline_page) {
        yc_buf_puts(&out, "<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; "
                          "style-src 'unsafe-inline'; script-src 'unsafe-inline'; img-src data:; font-src data:; media-src data:\">");
    }
    yc_buf_puts(&out, yc_html_bootstrap);
    const char *copy = at;
    int files = 0;
    bool style = false, tag = false;
    const char *style_end = NULL;
    for (const char *s = at; *s && !*error; s++) {
        if (starts(s, "<!--")) {
            const char *p = strstr(s + 4, "-->");
            if (!p) break;
            s = p + 2;
            continue;
        }
        if (*s == '<') {
            tag = true;
            if (starts(s, "<style") && (s[6] == '>' || isspace((unsigned char)s[6]))) {
                const char *p = tag_end(s + 6);
                style_end = until(p, "</style");
                if (viewport(p, style_end, inline_page)) { *error = "页面高度应由内容决定，请移除 vh、vb 或 vmax 单位"; break; }
                style = true;
            }
            if (starts(s, "<script") && (s[7] == '>' || isspace((unsigned char)s[7]))) {
                const char *p = until(tag_end(s + 7), "</script");
                if (!*p) break;
                s = p;
                continue;
            }
        }
        if (s == style_end) style = false;
        if (*s == '>') tag = false;
        if (tag && isspace((unsigned char)*s) && starts(s + 1, "style")) {
            const char *p = skip_space(s + 6);
            if (*p == '=') {
                p = skip_space(p + 1);
                const char *end = *p == '\'' || *p == '"' ? strchr(p + 1, *p) : p + strcspn(p, " \t\r\n>");
                if (end && viewport(p + (*p == '\'' || *p == '"'), end, inline_page)) {
                    *error = "请移除内联样式中的视口高度单位";
                    break;
                }
                style_end = end;
                style = true;
            }
        }
        bool url = style && starts(s, "url(");
        bool src = tag && isspace((unsigned char)*s) && (starts(s + 1, "src") || starts(s + 1, "poster") || starts(s + 1, "href"));
        if (!url && !src) continue;
        const char *p = url ? skip_space(s + 4) : skip_space(s + 1 + strcspn(s + 1, " \t\r\n=>"));
        if (src) {
            if (*p != '=') continue;
            p = skip_space(p + 1);
        }
        char quote = (*p == '"' || *p == '\'') ? *p++ : 0;
        if ((*p != '/' || p[1] == '/') && !(isalpha((unsigned char)*p) && p[1] == ':' && (p[2] == '\\' || p[2] == '/'))) continue;
        const char *end = quote ? strchr(p, quote) : p + strcspn(p, " \r\n\t)>");
        if (!end || end - p > 4096) continue;
        char *file = yc_strndup(p, (size_t)(end - p));
        const char *mime = mime_type(file);
        if (!mime) { free(file); continue; }
        if (!local) *error = "本地图片请作为 data URI 嵌入，当前会话无权直接读取路径";
        else if (++files > 512) *error = "页面本地图片不能超过 512 张";
        else {
            char *bytes = read_local(file, private_dir, YC_PAGE_IMAGE_MAX, &n, error);
            if (bytes && image_bytes(mime, bytes, n)) {
                if (out.len + (size_t)(p - copy) + 4 * ((n + 2) / 3) + 64 > YC_PAGE_MAX) *error = "内嵌图片后页面超过 25 MiB";
                else {
                    yc_buf_append(&out, copy, (size_t)(p - copy));
                    char *base64 = yc_base64((const unsigned char *)bytes, n);
                    yc_buf_puts(&out, "data:"); yc_buf_puts(&out, mime); yc_buf_puts(&out, ";base64,");
                    yc_buf_puts(&out, base64); free(base64);
                    copy = end;
                }
            } else if (!*error) yyjson_mut_arr_add_strcpy(doc, missing, file);
            free(bytes);
        }
        free(file);
        if (end > s) s = end - 1;
    }
    if (!*error && out.len + strlen(copy) > YC_PAGE_MAX) *error = "发布页面超过 25 MiB";
    if (!*error) yc_buf_puts(&out, copy);
    free(owned);
    if (*error) { yc_buf_free(&out); return NULL; }
    return yc_buf_take(&out);
}

char *yc_html_prepare(const char *html, const char *path, const char *private_dir, bool local,
                      yyjson_mut_doc *doc, yyjson_mut_val *missing, const char **error) {
    return prepare(html, path, private_dir, local, doc, missing, error, NULL);
}

char *yc_html_prepare_inline(char *html, const char **error) {
    return prepare(html, NULL, NULL, false, NULL, NULL, error, html);
}
