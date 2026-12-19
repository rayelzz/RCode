/* 侧栏的本地操作走现有工作队列。目录由 core 解析，不接受命令字符串。 */
#include "core/core_internal.h"
#include "core/git/gitops.h"
#include "core/res.h"
#include "core/sched.h"
#include "base/util.h"
#include "os/proc.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <sys/stat.h>
#include <uv.h>
#ifdef _WIN32
#include "os/win32.h"
#ifndef S_ISDIR
#define S_ISDIR(m) (((m) & _S_IFMT) == _S_IFDIR)
#endif
#ifndef S_ISREG
#define S_ISREG(m) (((m) & _S_IFMT) == _S_IFREG)
#endif
#endif
#ifdef __APPLE__
#include <sys/attr.h>
#endif

typedef struct { char *cwd; yc_msg *req, *result; } side_job;

static int kind(const char *path, uv_stat_t *st) {
    uv_fs_t req;
    int rc = uv_fs_lstat(NULL,&req,path,NULL);
    if (!rc) *st = req.statbuf;
    uv_fs_req_cleanup(&req);
    return rc;
}

/* 拒绝上级链接、Git 内部目录和 ../。允许版本控制中的已删除文件。 */
bool yc_side_valid_path(const char *root, const char *p) {
    if (!p || !*p || yc_path_absolute(p) || strpbrk(p,"\\\r\n\t")) return false;
    for (const char *part=p;;) {
        const char *slash=strchr(part,'/');
        size_t n=slash ? (size_t)(slash-part) : strlen(part);
#ifdef _WIN32
        if (!n || memchr(part,':',n) || part[n-1]=='.' || part[n-1]==' ') return false;
#endif
        if (!n || (n==1 && *part=='.') || (n==2 && !memcmp(part,"..",2)) ||
            (n==4 && !strncasecmp(part,".git",4))) return false;
        char *path=yc_printf("%s/%.*s",root,(int)(part-p+n),p);
        uv_stat_t st;
        int rc=kind(path,&st);
        free(path);
        if (rc && rc!=UV_ENOENT) return false;
        if (!rc && !S_ISDIR(st.st_mode) && (slash || !S_ISREG(st.st_mode))) return false;
        if (!slash) return true;
        part=slash+1;
    }
}

static bool copy_entry(const char *from, const char *to, int depth) {
    uv_fs_t req;
    uv_stat_t st;
    if (depth>64 || kind(from,&st)) return false;
    if (S_ISREG(st.st_mode)) {
        int rc=uv_fs_copyfile(NULL,&req,from,to,UV_FS_COPYFILE_EXCL,NULL);
        uv_fs_req_cleanup(&req);
        return rc==0;
    }
    if (!S_ISDIR(st.st_mode)) return false;
    int rc=uv_fs_mkdir(NULL,&req,to,0755,NULL);
    uv_fs_req_cleanup(&req);
    if (rc) return false;
    rc=uv_fs_scandir(NULL,&req,from,0,NULL);
    bool ok=rc>=0;
    uv_dirent_t e;
    while (ok && (rc=uv_fs_scandir_next(&req,&e))==0) {
        char *src=yc_printf("%s/%s",from,e.name), *dest=yc_printf("%s/%s",to,e.name);
        ok=copy_entry(src,dest,depth+1);
        free(src); free(dest);
    }
    uv_fs_req_cleanup(&req);
    return ok && rc==UV_EOF;
}

static bool transfer(const char *root, char **paths, int n, const char *dest, bool move) {
    if (*dest && !yc_side_valid_path(root,dest)) return false;
    for (int pass=0;pass<2;pass++) for (int i=0;i<n;i++) {
        const char *p=paths[i], *name=yc_basename(p);
        for (int j=0;j<i;j++) if (!strcmp(name,yc_basename(paths[j]))) return false;
        size_t len=strlen(p);
#ifdef _WIN32
        if (!strncasecmp(dest,p,len) && (!dest[len] || dest[len]=='/')) return false;
#else
        if (!strncmp(dest,p,len) && (!dest[len] || dest[len]=='/')) return false;
#endif
        char *from=yc_printf("%s/%s",root,p), *to=yc_printf("%s/%s%s%s",root,dest,*dest?"/":"",name);
        uv_stat_t st;
        bool ok=kind(to,&st)==UV_ENOENT && !kind(from,&st);
        if (ok && pass) {
            if (!move) ok=copy_entry(from,to,0);
#ifdef __APPLE__
            else ok=renamex_np(from,to,RENAME_EXCL)==0;
#elif defined(_WIN32)
            else {
                wchar_t *src=yc_wide(from), *dst=yc_wide(to);
                ok=src && dst && MoveFileW(src,dst);
                free(src); free(dst);
            }
#else
            else {
                uv_fs_t req;
                ok=uv_fs_rename(NULL,&req,from,to,NULL)==0;
                uv_fs_req_cleanup(&req);
            }
#endif
        }
        free(from); free(to);
        if (!ok) return false;
    }
    return true;
}

static bool prompt_file(yc_buf *b, const char *root, const char *p, int *count) {
    if (!yc_side_valid_path(root,p)) return false;
    char *path=yc_printf("%s/%s",root,p);
    size_t n=0;
    char *s=yc_read_file(path,400000,&n);
    free(path);
    if (!s || memchr(s,0,n)) { free(s); return true; }
    if (++*count>50 || b->len+n>400000) { free(s); return false; }
    yc_buf_puts(b,"### "); yc_buf_puts(b,p);
    yc_buf_puts(b,"\n\n~~~~\n"); yc_buf_append(b,s,n); yc_buf_puts(b,"\n~~~~\n\n");
    free(s);
    return true;
}

static char *prompt(const char *root, char **paths, int n) {
    yc_buf b={0};
    int count=0;
    for (int i=0;i<n;i++) {
        char *path=yc_printf("%s/%s",root,paths[i]);
        uv_stat_t st;
        int rc=kind(path,&st);
        free(path);
        if (rc) goto fail;
        if (!S_ISDIR(st.st_mode)) {
            if (!prompt_file(&b,root,paths[i],&count)) goto fail;
            continue;
        }
        char *argv[]={"git","--literal-pathspecs","-c","core.quotePath=false","ls-files","--cached","--others","--exclude-standard","--",paths[i],NULL};
        char *list=NULL;
        if (yc_run(root,argv,NULL,&list,256*1024) || !list) { free(list); goto fail; }
        for (char *p=list; *p;) {
            char *end=strchr(p,'\n');
            if (!end) { free(list); goto fail; }
            *end=0;
            if (!prompt_file(&b,root,p,&count)) { free(list); goto fail; }
            p=end+1;
        }
        free(list);
    }
    if (count) return yc_buf_take(&b);
fail:
    yc_buf_free(&b);
    return NULL;
}

static bool ref_ok(const char *name) {
    return name && *name && *name!='-' && !strpbrk(name," \r\n\t\\");
}

static bool ignore_rule(const char *root, const char *p, const char *mode, bool local) {
    char *argv[]={"git","--literal-pathspecs","ls-files","--", (char *)p,NULL};
    char *s=NULL;
    int rc=yc_run(root,argv,NULL,&s,4096);
    bool tracked=rc || (s && *s);
    free(s);
    if (tracked) return false;
    char *file=NULL;
    if (local) {
        char *args[]={"git","rev-parse","--path-format=absolute","--git-path","info/exclude",NULL};
        if (yc_run(root,args,NULL,&file,4096) || !file) { free(file); return false; }
        file[strcspn(file,"\r\n")]=0;
    } else file=yc_printf("%s/.gitignore",root);
    uv_stat_t st;
    rc=kind(file,&st);
    if (rc!=UV_ENOENT && (rc || !S_ISREG(st.st_mode))) { free(file); return false; }
    yc_buf rule={0};
    const char *start=p, *end=p+strlen(p);
    if (!strcmp(mode,"ext")) {
        start=strrchr(yc_basename(p),'.');
        if (!start || start==yc_basename(p)) { free(file); return false; }
        yc_buf_puts(&rule,"*");
    } else {
        if (!strcmp(mode,"parent")) end=strrchr(p,'/');
        if (!end || end==p) { free(file); return false; }
        yc_buf_puts(&rule,"/");
    }
    for (;start<end;start++) {
        if (strchr("*?!#[] ",*start)) yc_buf_puts(&rule,"\\");
        yc_buf_append(&rule,start,1);
    }
    char *line=yc_buf_take(&rule);
#ifdef _WIN32
    wchar_t *wide=yc_wide(file);
    FILE *f=wide?_wfopen(wide,L"ab+"):NULL;
    free(wide);
#else
    FILE *f=fopen(file,"ab+");
#endif
    bool ok=false;
    if (f) {
        rewind(f);
        char buf[4096];
        bool nl=true;
        while (fgets(buf,sizeof buf,f)) {
            nl=strchr(buf,'\n')!=NULL;
            buf[strcspn(buf,"\r\n")]=0;
            if (!strcmp(buf,line)) { ok=true; break; }
        }
        if (!ok && !ferror(f)) ok=fprintf(f,"%s%s\n",nl?"":"\n",line)>0;
        if (fclose(f)) ok=false;
    }
    free(line); free(file);
    return ok;
}

static bool address_ok(const char *s) {
    if (!s || strpbrk(s," \t\r\n?#")) return false;
    if (!strncmp(s,"git@",4)) return strchr(s+4,':')!=NULL;
    return !strncmp(s,"https://",8) && strchr(s+8,'/') && !strchr(s+8,'@');
}

static void side_work(void *u) {
    side_job *j=u;
    yc_msg *m=j->req, *r=j->result;
    const char *root=j->cwd;
    int op=m->i1, n=0;
    char *paths[513], *arg=m->s2?m->s2:"", *extra=m->s4?m->s4:"";
    for (char *p=m->s1;p && *p;) {
        char *next=strchr(p,'\n');
        if (next) *next++=0;
        if (n>=512 || !yc_side_valid_path(root,p)) return;
        paths[n++]=p;
        p=next;
    }
    paths[n]=NULL;
    if (op<=SIDE_LOCAL_IGNORE && !n) return;
    if (op==SIDE_COPY || op==SIDE_MOVE) {
        r->i2=transfer(root,paths,n,arg,op==SIDE_MOVE);
        return;
    }
    if (op==SIDE_PROMPT) {
        r->s1=prompt(root,paths,n);
        r->i2=r->s1!=NULL;
        return;
    }
    if (op==SIDE_DETAILS) {
        char *path=yc_printf("%s/%s",root,paths[0]);
        uv_stat_t st;
        if (!kind(path,&st)) {
            r->s1=yc_printf("%s\n%llu bytes\n%lld",path,(unsigned long long)st.st_size,(long long)st.st_mtim.tv_sec);
            r->i2=1;
        }
        free(path);
        return;
    }
    if (op!=SIDE_COMPARE) {
        char *branch=yc_git_branch(root);
        bool same=!strcmp(branch?branch:"",m->s3?m->s3:"");
        free(branch);
        if (!same) return;
    }
    if (op==SIDE_IGNORE || op==SIDE_LOCAL_IGNORE) {
        r->i2=ignore_rule(root,paths[0],arg,op==SIDE_LOCAL_IGNORE);
        return;
    }

    char *argv[540]={"git","--no-pager","--literal-pathspecs"};
    int k=3;
#define ARGS(...) do { char *a[]={__VA_ARGS__}; memcpy(argv+k,a,sizeof a); k+=(int)(sizeof a / sizeof *a); } while (0)
    bool files=false;
    switch (op) {
    case SIDE_COMPARE:
        if (n!=2) return;
        ARGS("diff","--no-index","--no-ext-diff","--no-textconv","--",paths[0],paths[1]);
        break;
    case SIDE_STAGE: ARGS("add","-A"); files=true; break;
    case SIDE_UNSTAGE:
        if (yc_git_ref_exists(root,"HEAD")) ARGS("restore","--staged");
        else ARGS("rm","--cached");
        files=true; break;
    case SIDE_STASH: case SIDE_ROLLBACK:
        ARGS("stash","push","-u","-m",op==SIDE_ROLLBACK?"RCode rollback backup":(*arg?arg:"RCode"));
        files=true; break;
    case SIDE_LOG: if (n!=1) return; ARGS("log","--follow","-80","--format=%h %as %an | %s"); files=true; break;
    case SIDE_LOG_REPO: ARGS("log","-80","--format=%h %as %an | %s"); break;
    case SIDE_HEAD: ARGS("rev-parse","HEAD"); break;
    case SIDE_PREVIOUS: ARGS("log","-1","--format=%B"); break;
    case SIDE_SIGN: ARGS("var","GIT_AUTHOR_IDENT"); break;
    case SIDE_AUTHORS: ARGS("log","-30","--format=%an <%ae>"); break;
    case SIDE_CHECK: ARGS("diff","--check","HEAD"); files=true; break;
    case SIDE_STATUS: ARGS("status","--short","--branch"); break;
    case SIDE_REMOTE_LIST: ARGS("remote"); break;
    case SIDE_PRUNE: ARGS("worktree","prune","--verbose"); break;
    case SIDE_UNDO: {
        if (!ref_ok(arg) || !yc_git_ref_exists(root,"HEAD^")) return;
        char *id=yc_git_resolve_commit(root,"HEAD"), *out=NULL;
        char *check[]={"git","branch","-r","--contains","HEAD",NULL};
        bool ok=id && !strcmp(id,arg) && !yc_run(root,check,NULL,&out,4096) && (!out || !*out);
        free(out); free(id);
        if (!ok) return;
        ARGS("reset","--soft","HEAD^");
        break;
    }
    default:
        if (!ref_ok(arg)) return;
        switch (op) {
        case SIDE_COMPARE_REF: ARGS("diff","--no-ext-diff","--no-textconv",arg); files=true; break;
        case SIDE_TAG: ARGS("tag",arg); break;
        case SIDE_NEW_BRANCH: if (!ref_ok(extra)) return; ARGS("branch",extra,arg); break;
        case SIDE_MERGE: ARGS("merge","--no-edit",arg); break;
        case SIDE_REBASE: ARGS("rebase",arg); break;
        case SIDE_RENAME_BRANCH: if (!ref_ok(extra) || !strcmp(arg,m->s3?m->s3:"")) return; ARGS("branch","-m",arg,extra); break;
        case SIDE_DELETE_BRANCH: ARGS("branch","-d",arg); break;
        case SIDE_DELETE_TAG: ARGS("tag","-d",arg); break;
        case SIDE_ADD_REMOTE: case SIDE_EDIT_REMOTE:
            if (!address_ok(extra)) return;
            ARGS("remote",op==SIDE_ADD_REMOTE?"add":"set-url",arg,extra); break;
        case SIDE_REMOVE_REMOTE: ARGS("remote","remove",arg); break;
        case SIDE_PUSH_TO: case SIDE_PULL_FROM: case SIDE_PUSH_TAG: {
            if (!ref_ok(extra) || strpbrk(extra,":*~^")) return;
            if (op==SIDE_PUSH_TAG) { char *name=extra; extra=arg; arg=name; }
            char *check[]={"git","remote","get-url",arg,NULL}, *url=NULL;
            int found=yc_run(root,check,NULL,&url,8192);
            free(url);
            if (found) return;
            if (op==SIDE_PULL_FROM) ARGS("pull","--ff-only",arg,extra);
            else if (op==SIDE_PUSH_TAG) ARGS("push",arg,"tag",extra);
            else { r->s2=yc_printf("HEAD:refs/heads/%s",extra); ARGS("push",arg,r->s2); }
            break;
        }
        default: return;
        }
    }
    if (files) {
        ARGS("--");
        for (int i=0;i<n;i++) {
            char *full=yc_printf("%s/%s",root,paths[i]);
            uv_stat_t st;
            bool dir=!kind(full,&st) && S_ISDIR(st.st_mode);
            free(full);
            if (dir) return;
            argv[k++]=paths[i];
        }
    }
#undef ARGS
    argv[k]=NULL;
    int rc=yc_run_merged(root,argv,&r->s1,128*1024);
    r->i2=rc==0 || (op==SIDE_COMPARE && rc==1);
}

static void side_done(void *u, bool ran) {
    side_job *j=u;
    yc_msg *r=j->result;
    if (ran) {
        if ((r->i1>=SIDE_STAGE && r->i1<=SIDE_LOCAL_IGNORE) || (r->i1>=SIDE_TAG && r->i1<=SIDE_UNDO)
            || r->i1==SIDE_PRUNE || r->i1<=SIDE_MOVE) {
            yc_git_changed_at(j->cwd);
            yc_res_invalidate_root(RK_BRANCHES,r->thread);
            yc_res_invalidate_root(RK_STASHES,r->thread);
            yc_res_invalidate_root(RK_LOG,r->thread);
        }
        yc_emit(r);
    } else yc_msg_free(r);
    yc_msg_free(j->req); free(j->cwd); free(j);
}

void yc_sidebar_task(const char *folder, const yc_msg *request) {
    side_job *j=calloc(1,sizeof *j);
    j->cwd=yc_strdup(folder);
    j->req=yc_msg_clone(request);
    j->result=yc_msg_new(EV_SIDEBAR);
    j->result->thread=request->thread;
    j->result->i1=request->i1;
    j->result->seq=request->seq;
    bool fs=request->i1<=SIDE_DETAILS;
    char *serial=fs?yc_printf("fs:%s",folder):yc_strdup(folder);
    yc_sched(&(yc_task_opts){.lane=fs?YC_LANE_BULK:YC_LANE_GIT,.prio=YC_PRIO_VISIBLE,.flags=YC_TASK_KEEP,.serial=serial},side_work,side_done,j);
    free(serial);
}
