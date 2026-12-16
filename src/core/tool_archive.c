/* 批量导入共用资料库事务。导出直接遍历数据库，避免遗漏翻页以外的资料。 */
#include "core/tool_archive.h"
#include "base/util.h"
#include "os/tools.h"
#include <yyjson.h>
#include <uuid/uuid.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

int yc_import_notes(sqlite3 *db,const char *paths,int *skipped) {
    if (!paths) return -1;
    yyjson_doc *doc=yyjson_read(paths,strlen(paths),0);
    yyjson_val *files=yyjson_doc_get_root(doc),*file;
    const char *sql="INSERT INTO notes(id,title,body,command,keyword,input,model,tags_json,created_at,updated_at,source_kind) "
        "SELECT ?1,json_extract(?2,'$.title'),json_extract(?2,'$.body'),json_extract(?2,'$.command'),'','',nullif(json_extract(?2,'$.model'),''),"
        "json_extract(?2,'$.tags'),json_extract(?2,'$.created'),json_extract(?2,'$.updated'),'import'";
    sqlite3_stmt *st=NULL;
    int added=0;
    if (!yyjson_is_arr(files) || sqlite3_prepare_v2(db,sql,-1,&st,NULL)!=SQLITE_OK) added=-1;
    else {
        size_t i,n;
        yyjson_arr_foreach(files,i,n,file) {
            const char *path=yyjson_get_str(file);
            char *json=path && i<200 ? yc_tools_document(path) : NULL;
            if (!json) { ++*skipped; continue; }
            uuid_t uuid; uuid_string_t id;
            uuid_generate_random(uuid); uuid_unparse_upper(uuid,id);
            sqlite3_bind_text(st,1,id,-1,SQLITE_TRANSIENT);
            sqlite3_bind_text(st,2,json,-1,SQLITE_TRANSIENT);
            free(json);
            if (sqlite3_step(st)!=SQLITE_DONE) { added=-1; break; }
            sqlite3_reset(st);
            added++;
        }
    }
    sqlite3_finalize(st);
    yyjson_doc_free(doc);
    return added;
}
static const char *col(sqlite3_stmt *st,int i) {
    const char *s=(const char *)sqlite3_column_text(st,i);
    return s ? s : "";
}
static bool note(const char *dir,sqlite3_stmt *st,int n) {
    char title[146];
    yc_snprintf(title,sizeof title,"%s",col(st,0));
    for (char *p=title;*p;p++) if (*p=='/' || *p==':' || (unsigned char)*p<32) *p='-';
    char *name=yc_printf("%s/%04d-%s.md",dir,n,title);
    FILE *file=fopen(name,"wx");
    free(name);
    if (!file) return false;
    fprintf(file,"---\ntitle: %s\ncommand: %s\nfrom: %s\nmodel: %s\ntags: %s\ncreated: %s\nupdated: %s\n---\n\n%s",
        col(st,2),col(st,3),col(st,4),col(st,5),col(st,6),col(st,7),col(st,8),col(st,1));
    bool ok=!ferror(file);
    return !fclose(file) && ok;
}
char *yc_export_notes(sqlite3 *db,const char *path,const char *format) {
    if (!path || !yc_path_absolute(path) || !format || strcmp(format,"md")) return NULL;
    const char *sql=
        "SELECT title,body,json_quote(title),json_quote(command),source_kind,json_quote(coalesce(model,'')),tags_json,"
        "strftime('%Y-%m-%dT%H:%M:%SZ',created_at,'unixepoch'),strftime('%Y-%m-%dT%H:%M:%SZ',updated_at,'unixepoch') "
        "FROM notes WHERE deleted_at IS NULL ORDER BY updated_at DESC,id";
    sqlite3_stmt *st=NULL;
    if (sqlite3_prepare_v2(db,sql,-1,&st,NULL)!=SQLITE_OK) return NULL;
    char *dir=yc_printf("%s/RCode-Notes-XXXXXX",path);
    if (!mkdtemp(dir)) { sqlite3_finalize(st); free(dir); return NULL; }
    bool ok=true;
    int rc=0,n=0;
    while (ok && (rc=sqlite3_step(st))==SQLITE_ROW) {
        ++n;
        ok=note(dir,st,n);
    }
    sqlite3_finalize(st);
    if (!ok || rc!=SQLITE_DONE) {
        rmdir(dir);
        free(dir); return NULL;
    }
    return dir;
}
