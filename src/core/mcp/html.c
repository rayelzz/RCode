/* 预览只把截图交给调用者。正式发布由这里唯一写入会话，驱动回报不产生第二个页面。 */
#include "core/mcp/html.h"
#include "core/mcp/html_source.h"
#include "base/sha256.h"
#include "core/core_internal.h"
#include "core/sched.h"
#include "core/store.h"
#include "core/res.h"
#include "os/daemon.h"
#include "os/proc.h"
#include "os/selfupdate.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define PAGE_SOURCE "\"html\":{\"type\":\"string\",\"maxLength\":512000,\"description\":\"整页 HTML，内嵌样式、脚本与字体。与 path 二选一。\"}," \
                    "\"path\":{\"type\":\"string\",\"description\":\"有完整读取权限时可传入完整 .html 文件的绝对路径。\"}"
const char yc_html_tools[] =
    "{\"name\":\"html_preview\",\"description\":\"正式展示前检查 HTML 的截图、内容高度、控制台和缺图。调用本工具不会在回复中展示页面。\","
    "\"inputSchema\":{\"type\":\"object\",\"properties\":{" PAGE_SOURCE ",\"width\":{\"type\":\"integer\",\"description\":\"默认 728，范围 240–1600，手机约 375。\"},"
    "\"appearance\":{\"type\":\"string\",\"enum\":[\"dark\",\"light\"]}}}},"
    "{\"name\":\"html_render\",\"description\":\"将完成的图表、图解、交互原型直接展示在本轮文字回复上方。每次调用产生一页。"
    "宽度自适应，页面自带 8px 边距。使用 --background、--foreground、--card、--border、--accent、--chart-1 至 --chart-6、--font-sans、--radius 等主题变量。"
    "外层透明无额外边框。高度由内容决定，禁止 vh 或根元素高度 100%。本地图片用 data URI，有完整读取权限时也可传绝对路径。\","
    "\"inputSchema\":{\"type\":\"object\",\"required\":[\"title\",\"height\"],\"properties\":{" PAGE_SOURCE ","
    "\"title\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":200},\"height\":{\"type\":\"integer\",\"description\":\"取 html_preview 的 contentHeight，初始范围 80–2000。\"}}}}";
#define VISUAL_WHEN "用户要看图表、图解、原型，或比较图标、界面等设计并给出多套方案让用户选择时，在对话中展示自包含的交互页。" \
                    "选稿要能点击切换方案、联动预览适用的状态，适配窄屏。普通问答、只要代码或只要文件时按原要求回答。"
const char yc_html_when[] = VISUAL_WHEN;
const char yc_html_instructions[] =
    VISUAL_WHEN "用内联 HTML 先调用 html_preview 校对截图，再用相同页面和实测高度调用 html_render 发布。"
    "不要启动服务器或用截图、源码代替展示。只有发布成功才说明可交互，失败时简述原因。";

bool yc_html_tool(const char *name) {
    return name && (!strcmp(name, "html_preview") || !strcmp(name, "html_render"));
}

bool yc_html_echo(const char *name) {
    if (!name) return false;
    const char *prefixes[] = { "mcp__rcode__", "rcode: ", "rcode.", "rcode/", "mcp__ycode__", "ycode: ", "ycode.", "ycode/" };
    for (unsigned i = 0; i < sizeof prefixes / sizeof *prefixes; i++) {
        size_t n = strlen(prefixes[i]);
        if (!strncmp(name, prefixes[i], n) && yc_html_tool(name + n)) return true;
    }
    return false;
}

/* 只在整轮结束且没有成功发布时报告失败，避免把已纠正的预览错误显示给用户。 */
bool yc_html_unpublished(const yc_thread *t) {
    bool failed = false;
    for (int i = t->nitems - 1; i >= 0 && t->items[i].kind != IT_USER; i--) {
        const yc_item *it = &t->items[i];
        if (it->kind == IT_HTML) return false;
        if (it->kind == IT_TOOL && it->status == TS_FAILED && yc_html_echo(it->title)) failed = true;
    }
    return failed;
}

static char palette[2048];
static bool dark_theme=true;
void yc_html_theme(bool dark,const char *json) {
    if (!json || !*json || strlen(json)>=sizeof palette) return;
    yyjson_doc *d=yyjson_read(json,strlen(json),0);
    if (yyjson_is_obj(yyjson_doc_get_root(d))) {
        dark_theme=dark;
        yc_snprintf(palette,sizeof palette,"%s",json);
    }
    yyjson_doc_free(d);
}

typedef struct {
    int64_t thread;
    int turn, width, height;
    unsigned generation, request;
    bool publish, local, stored;
    char id[33],fingerprint[65];
    char *rpc, *caption;
    char *dir, *path, *html, *title, *appearance, *colors, *file, *reply, *ref;
    const char *error;
} page_job;

static char *folder_for(int64_t thread) {
    return yc_printf("%s/visuals/%lld", CORE.data_dir, (long long)thread);
}

static bool directory(const char *path) {
    uv_fs_t r;
    bool ok = !uv_fs_lstat(NULL, &r, path, NULL) && (r.statbuf.st_mode & 0170000) == 0040000;
    uv_fs_req_cleanup(&r);
    return ok;
}

typedef struct { char *path; bool all; } removal;
static void remove_work(void *data) {
    removal *r = data;
    if (!r->all) { remove(r->path); return; }
    if (!directory(r->path)) return;
    uv_fs_t scan;
    if (uv_fs_scandir(NULL, &scan, r->path, 0, NULL) >= 0) {
        uv_dirent_t e;
        while (!uv_fs_scandir_next(&scan, &e)) {
            if (strlen(e.name) != 37 || strcmp(e.name + 32, ".html") || strspn(e.name,"0123456789abcdef")!=32) continue;
            char *path = yc_printf("%s/%s",r->path,e.name);
            remove(path); free(path);
        }
    }
    uv_fs_req_cleanup(&scan);
    uv_fs_rmdir(NULL, &scan, r->path, NULL);
    uv_fs_req_cleanup(&scan);
}
static void removed(void *data, bool ran) {
    removal *r = data;
    free(r->path); free(r);
}
void yc_html_drop(int64_t thread, const char *id) {
    if (id && !yc_html_id(id)) return;
    removal *r = calloc(1,sizeof *r);
    char *dir = folder_for(thread);
    r->all = !id;
    r->path = id ? yc_printf("%s/%s.html", dir,id) : yc_strdup(dir);
    free(dir);
    yc_sched(&(yc_task_opts){ .lane=YC_LANE_IO,.prio=YC_PRIO_BACKGROUND,.flags=YC_TASK_KEEP },remove_work,removed,r);
}

/* 只有当前条目匹配的附件才能被读取。会话回退后即使序号被重用，旧标识也无效。 */
YC_RES_COMPUTE(yc_res_html) {
    *n = 0;
    char *body = NULL;
    if (yc_html_id(key.path) && yc_store_html_matches(key.id, key.n, key.path)) {
        char *dir = folder_for(key.id), *file = yc_printf("%s/%s.html",dir,key.path);
        uv_fs_t r;
        bool regular = !uv_fs_lstat(NULL,&r,file,NULL) && (r.statbuf.st_mode & 0170000)==0100000 && r.statbuf.st_nlink==1;
        uv_fs_req_cleanup(&r);
        if (regular && directory(dir)) body = yc_read_file(file, YC_PAGE_MAX, n);
        free(file); free(dir);
    }
    if (!body) *err = yc_strdup("可视化回复已失效或附件无法读取");
    return body;
}

static char *mcp_result(yyjson_mut_doc *d, yyjson_mut_val *o, const char *png) {
    yyjson_mut_val *r = yyjson_mut_obj(d), *a = yyjson_mut_obj_add_arr(d,r,"content");
    char *msg = yyjson_mut_val_write(o,0,NULL);
    yyjson_mut_val *part = yyjson_mut_arr_add_obj(d,a);
    yyjson_mut_obj_add_str(d,part,"type","text");
    yyjson_mut_obj_add_str(d,part,"text",msg);
    if (png) {
        part = yyjson_mut_arr_add_obj(d,a);
        yyjson_mut_obj_add_str(d,part,"type","image");
        yyjson_mut_obj_add_str(d,part,"mimeType","image/png");
        yyjson_mut_obj_add_str(d,part,"data",png);
    }
    yyjson_mut_obj_add_val(d,r,"structuredContent",o);
    char *result = yyjson_mut_val_write(r,0,NULL);
    free(msg);
    return result;
}

static char *published(const char *ref) {
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o=yyjson_mut_obj(d);
    yyjson_mut_obj_add_val(d,o,"htmlRender",yyjson_mut_raw(d,ref));
    yyjson_mut_obj_add_str(d,o,"message","页面已在当前会话展示，文字只补充页面未包含的结论。");
    char *reply=mcp_result(d,o,NULL);
    yyjson_mut_doc_free(d);
    return reply;
}

static char *measure(page_job *j) {
#if !defined(__APPLE__) && !defined(__linux__) && !defined(RCODE_WEBVIEW2)
    if (!j->publish) j->error="当前主机没有可用的预览引擎";
    return NULL;
#else
    char width[16];
    yc_snprintf(width,sizeof width,"%d",j->publish ? 0 : j->width);
    char *self = yc_self_exe(), *out = NULL;
    char *argv[] = { self, "--html-preview",width,j->appearance,j->colors,NULL };
    char *cwd=NULL;
#ifdef __linux__
    /* 浏览器的缓存放在独立目录。预览被取消或超时时也由父进程回收。 */
    char tmp[]="/tmp/rcode-visual-XXXXXX";
    cwd=mkdtemp(tmp);
    if (!cwd) { free(self); self=NULL; }
#endif
    int rc = self ? yc_run_stdin(cwd,argv,j->file,&out,36u << 20) : -1;
    if (cwd) yc_selfupdate_rmtree(cwd);
    free(self);
    if (rc || !out) {
        if (!j->publish) j->error = rc == YC_RUN_TIMEOUT ? "页面预览超过 20 秒" : rc == 6 ?
            "未能启动系统 Chromium，请检查主机的安装与沙箱权限" : "页面预览引擎不可用，请检查系统网页组件";
        free(out); return NULL;
    }
    return out;
#endif
}

static void prepare(void *data) {
    page_job *j = data;
    if (j->publish) {
        /* 只对同一轮、同一请求编号、相同参数复用回执。摘要不落库，不保留原始工具参数。 */
        yc_sha256 hash;
        unsigned char digest[32];
        yc_sha256_init(&hash);
        const char *fields[]={j->rpc,j->title,j->path?j->path:"",j->html?j->html:""};
        for (int i=0;i<4;i++) yc_sha256_add(&hash,fields[i],strlen(fields[i])+1);
        yc_sha256_add(&hash,&j->height,sizeof j->height);
        yc_sha256_add(&hash,&j->generation,sizeof j->generation);
        yc_sha256_done(&hash,digest);
        yc_hex(digest,sizeof digest,j->fingerprint);
    }
    yyjson_mut_doc *d = yyjson_mut_doc_new(NULL);
    yyjson_mut_val *missing = yyjson_mut_arr(d);
    char *html = j->caption ? yc_html_prepare_inline(j->html, &j->error) :
                 yc_html_prepare(j->html,j->path,CORE.data_dir,j->local,d,missing,&j->error);
    if (!html) { yyjson_mut_doc_free(d); return; }
    if (j->publish && yyjson_mut_arr_size(missing)) j->error = "页面中有无法读取的图片，请检查路径，或改用内嵌图片";
    if (!j->error && (!yc_mkdirs(j->dir) || !directory(j->dir) || !yc_write_atomic(j->file,html,strlen(html))))
        j->error = "无法写入可视化附件";
    free(html);
    if (j->error) { yyjson_mut_doc_free(d); return; }
    j->stored = j->publish;
    char *raw = measure(j);
    if (!j->publish) remove(j->file);
    yyjson_doc *measurement = raw ? yyjson_read(raw,strlen(raw),0) : NULL;
    yyjson_val *m = yyjson_doc_get_root(measurement);
    yyjson_mut_val *o = yyjson_mut_obj(d);
    if (j->publish) {
        yyjson_mut_val *ref = yyjson_mut_obj_add_obj(d,o,"htmlRender");
        yyjson_mut_obj_add_str(d,ref,"attachmentId",j->id);
        yyjson_mut_obj_add_str(d,ref,"title",j->title);
        yyjson_val *h = yyjson_obj_get(m,"heights");
        if (j->caption) {
            size_t i, count;
            yyjson_val *size;
            yyjson_arr_foreach(h, i, count, size) {
                if (yyjson_get_int(yyjson_arr_get(size, 0)) == 728)
                    j->height = (int)fmax(80, fmin(2000, yyjson_get_num(yyjson_arr_get(size, 1))));
            }
        }
        yyjson_mut_obj_add_int(d,ref,"height",j->height);
        if (yyjson_is_arr(h) && yyjson_arr_size(h) == 9) yyjson_mut_obj_add_val(d,ref,"heights",yyjson_val_mut_copy(d,h));
        j->ref = yyjson_mut_val_write(ref,0,NULL);
        j->reply = published(j->ref);
    } else if (!j->error) {
        const char *png = yc_jstr(m,"png");
        if (!png || strncmp(png,"iVBOR",5)) j->error = "页面预览没有生成有效截图";
        else {
            const char *keys[] = { "width","contentHeight","capturedHeight","consoleMessages" };
            for (int i=0;i<4;i++) {
                yyjson_val *v = yyjson_obj_get(m,keys[i]);
                if (v) yyjson_mut_obj_add_val(d,o,keys[i],yyjson_val_mut_copy(d,v));
            }
            if (yyjson_mut_arr_size(missing)) yyjson_mut_obj_add_val(d,o,"missingImages",missing);
            j->reply = mcp_result(d,o,png);
        }
    }
    yyjson_doc_free(measurement);
    yyjson_mut_doc_free(d);
    free(raw);
}

static void prepared(void *data, bool ran) {
    page_job *j = data;
    yc_thread *t = yc_thread_get(j->thread);
    bool pending = !j->caption && yc_mcp_html_pending(j->request);
    bool current = t && t->loaded && t->turn == j->turn && t->turn_gen == j->generation &&
                   (t->status == TH_RUNNING || t->status == TH_STARTING);
    bool valid = (pending || j->caption) && ran && current && !t->cancel_at;
    const char *error = valid ? j->error : "可视化回复已中止";
    bool repeated=false;
    for (int i=valid && j->publish?t->nitems-1:-1;i>=0 && t->items[i].kind!=IT_USER;i--) {
        yc_item *it=&t->items[i];
        if (it->kind==IT_HTML && it->tool_id && !strcmp(it->tool_id,j->fingerprint)) {
            free(j->reply); j->reply=published(it->detail);
            repeated=true; error=NULL;
            break;
        }
    }
    if (!error && !j->reply) error = "可视化结果无法生成";
    if (!error && j->publish && !repeated) {
        char *text = yc_printf("【可视化】%s", j->title);
        yc_item_row r = { .thread=t->id,.seq=t->next_seq,.kind=IT_HTML,.title=j->title,.text=text,.input=j->id,.detail=j->ref };
        if (yc_store_put_item(&r)) {
            yc_item *it = yc_item_new(t, IT_HTML);
            it->title = yc_strdup(j->title);
            it->tool_id=yc_strdup(j->fingerprint);
            it->input = yc_strdup(j->id);
            it->detail = yc_strdup(j->ref);
            yc_buf_puts(&it->text,text);
            yc_item_emit(t,it);
            it->dirty = false;
            it->saved_len = it->text.len;
        } else error = "无法保存可视化记录";
        free(text);
    }
    if ((error || repeated) && j->stored) yc_html_drop(j->thread,j->id);
    if (pending) yc_mcp_html_reply(j->request,j->reply,error);
    if (j->caption && current) {
        if (t->cancel_at) yc_ev_turn_ended(t, "cancelled", NULL);
        else {
            if (!error && *j->caption) yc_ev_text(t, false, NULL, j->caption, strlen(j->caption));
            yc_ev_turn_ended(t, "end_turn", error);
        }
    }
    free(j->caption);
    free(j->dir); free(j->file); free(j->html); free(j->path); free(j->title);
    free(j->colors); free(j->appearance); free(j->ref); free(j->reply); free(j->rpc); free(j);
}

static void tag(char *s, size_t size, unsigned request) { yc_snprintf(s,size,"visual-%u",request); }
void yc_html_cancel(unsigned request) {
    char key[48]; tag(key,sizeof key,request);
    yc_sched_cancel_key(key);
}

static page_job *new_page(yc_thread *t, const char *html, const char *appearance) {
    unsigned char bytes[16];
    if (uv_random(NULL, NULL, bytes, sizeof bytes, 0, NULL)) return NULL;
    page_job *j = calloc(1, sizeof *j);
    if (!j) abort();
    yc_hex(bytes, sizeof bytes, j->id);
    j->thread=t->id; j->turn=t->turn; j->generation=t->turn_gen;
    j->html = yc_strdup(html);
    j->appearance = yc_strdup(appearance ? appearance : dark_theme ? "dark" : "light");
    if (*palette && dark_theme==!strcmp(j->appearance,"dark")) j->colors=yc_strdup(palette);
    j->dir=folder_for(t->id);
    return j;
}

static void schedule_page(page_job *j) {
    j->file=yc_printf("%s/%s.%s",j->dir,j->id,j->publish ? "html" : "tmp");
    char key[48], serial[64];
    tag(key,sizeof key,j->request);
    yc_snprintf(serial,sizeof serial,"html-%lld",(long long)j->thread);
    yc_sched(&(yc_task_opts){ .lane=YC_LANE_BULK,.prio=YC_PRIO_VISIBLE,.key=j->caption ? NULL : key,.serial=serial,.seconds=j->publish ? 6 : 20 },prepare,prepared,j);
}

const char *yc_html_start(yc_thread *t, yyjson_val *args, bool publish, bool local, unsigned request,const char *rpc) {
    if (!t->loaded || t->id <= 0 || (t->status != TH_RUNNING && t->status != TH_STARTING)) return "只能在当前运行的会话中展示页面";
    const char *html = yc_jstr(args,"html"), *path = yc_jstr(args,"path"), *title = yc_jstr(args,"title"), *appearance = yc_jstr(args,"appearance");
    if (!!html == !!path || (html && strlen(html) != yyjson_get_len(yyjson_obj_get(args,"html"))) ||
        (path && (!*path || strlen(path)>4096 || strlen(path)!=yyjson_get_len(yyjson_obj_get(args,"path"))))) return "html 和 path 只能填写其中一个";
    if (path && !local) return "当前会话请传 html，文件路径需要完整读取权限";
    if (appearance && strcmp(appearance,"dark") && strcmp(appearance,"light")) return "appearance 应为 dark 或 light";
    yyjson_val *h = yyjson_obj_get(args,"height"), *w = yyjson_obj_get(args,"width");
    if (publish && (!yc_html_chars(title,200) || !yyjson_is_int(h) || strlen(title)!=yyjson_get_len(yyjson_obj_get(args,"title")))) return "请提供 1–200 字符的标题和整数高度";
    if (w && !yyjson_is_int(w)) return "页面宽度需要整数";
    page_job *j = new_page(t, html, appearance);
    if (!j) return "无法生成附件编号";
    j->request=request;
    j->publish=publish; j->local=local; j->rpc=yc_strdup(rpc);
    j->path=yc_strdup(path);
    char clean[820];
    if (title) yc_clean_line(clean,sizeof clean,title,strlen(title),sizeof clean-1);
    j->title=yc_strdup(title && *clean ? clean : "HTML");
    j->width=w ? (int)fmax(240,fmin(1600,yyjson_get_num(w))) : 728;
    j->height=(int)fmax(80,fmin(2000,yyjson_get_num(h)));
    schedule_page(j);
    return NULL;
}

/* 文字通道仅允许内嵌资源。与工具发布共用测高、附件存储和轮次校验。 */
void yc_html_publish_inline(yc_thread *t, const char *html, const char *caption) {
    page_job *j = new_page(t, html, NULL);
    if (!j) { yc_ev_turn_ended(t, NULL, "无法生成附件编号"); return; }
    j->publish = true;
    j->rpc = yc_strdup("inline");
    j->caption = yc_strdup(caption);
    j->title = yc_strdup("交互预览");
    j->height = 480;
    schedule_page(j);
}
