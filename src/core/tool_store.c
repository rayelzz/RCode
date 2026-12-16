/* 与 0.4.0 共用 UUID、秒时间戳和表结构。 */
#ifdef __APPLE__
#include "core/tool_store.h"
#include "core/tool_archive.h"
#include "base/util.h"
#include "base/sha256.h"
#include "os/tools.h"
#include "os/trash.h"
#include <sqlite3.h>
#include <yyjson.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include <sys/stat.h>
#include <unistd.h>
#include <uuid/uuid.h>

enum { NOTES, CLIPS, HISTORY };
static const char *files[]={"notes.sqlite","clipboard.sqlite","history.sqlite"};
static const char *schema[]={
    "CREATE TABLE IF NOT EXISTS notes(id TEXT PRIMARY KEY NOT NULL,title TEXT NOT NULL,body TEXT NOT NULL,"
    "command TEXT NOT NULL,keyword TEXT NOT NULL,input TEXT NOT NULL,model TEXT,source_app TEXT,source_bundle_id TEXT,"
    "tags_json TEXT NOT NULL DEFAULT '[]',pinned INTEGER NOT NULL DEFAULT 0,created_at REAL NOT NULL,updated_at REAL NOT NULL,"
    "edited_at REAL,source_kind TEXT NOT NULL DEFAULT 'command',conversation_id TEXT,message_id TEXT,original_body TEXT,"
    "deleted_at REAL,author TEXT NOT NULL DEFAULT 'user');"
    "CREATE TABLE IF NOT EXISTS note_revisions(note_id TEXT NOT NULL,title TEXT NOT NULL,body TEXT NOT NULL,created_at REAL NOT NULL);"
    "CREATE INDEX IF NOT EXISTS idx_note_revisions ON note_revisions(note_id,created_at DESC);"
    "CREATE INDEX IF NOT EXISTS idx_notes_updated ON notes(updated_at DESC);",
    "CREATE TABLE IF NOT EXISTS clipboard_items(id TEXT PRIMARY KEY NOT NULL,payload TEXT NOT NULL,date REAL NOT NULL,"
    "text TEXT,file_paths TEXT,image_path TEXT,image_width INTEGER,image_height INTEGER,byte_size INTEGER NOT NULL DEFAULT 0,"
    "content_hash TEXT NOT NULL UNIQUE,source_bundle_id TEXT,source_app_name TEXT,pinned INTEGER NOT NULL DEFAULT 0,"
    "snippet_name TEXT,snippet_alias TEXT,snippet_alias_key TEXT);"
    "CREATE TABLE IF NOT EXISTS rcode_clip_cache(id TEXT PRIMARY KEY);",
    "CREATE TABLE IF NOT EXISTS history_records(id TEXT PRIMARY KEY NOT NULL,date REAL NOT NULL,mode TEXT NOT NULL,"
    "audio_file_path TEXT,transcript_text TEXT,persona_prompt TEXT,persona_result_text TEXT,open_cc_result_text TEXT,"
    "open_cc_config TEXT,post_processed_text TEXT,selection_original_text TEXT,selection_edited_text TEXT,"
    "recording_duration_seconds REAL,pipeline_timing_json TEXT,pipeline_stats_json TEXT,error_message TEXT,apply_message TEXT,"
    "recording_status TEXT NOT NULL,transcription_status TEXT NOT NULL,processing_status TEXT NOT NULL,apply_status TEXT NOT NULL);"
    "CREATE INDEX IF NOT EXISTS idx_history_records_date ON history_records(date DESC);"
};

static bool exec_sql(sqlite3 *db, const char *sql) {
    return sqlite3_exec(db,sql,NULL,NULL,NULL)==SQLITE_OK;
}

/* 首次接管已有库时用 SQLite 备份已提交的 WAL。永远不覆盖已有快照。 */
static bool snapshot(sqlite3 *db, const char *dir, int kind) {
    char *dest=yc_printf("%s/backup-c99/%s",dir,files[kind]);
    if (yc_file_exists(dest)) { free(dest); return true; }
    char *folder=yc_printf("%s/backup-c99",dir);
    bool ok=yc_mkdirs(folder);
    free(folder);
    char *tmp=yc_printf("%s.part",dest);
    sqlite3 *copy=NULL;
    if (ok) ok=sqlite3_open(tmp,&copy)==SQLITE_OK;
    if (ok) {
        sqlite3_backup *b=sqlite3_backup_init(copy,"main",db,"main");
        ok=b && sqlite3_backup_step(b,-1)==SQLITE_DONE;
        if (b && sqlite3_backup_finish(b)!=SQLITE_OK) ok=false;
    }
    if (sqlite3_close(copy)!=SQLITE_OK) ok=false;
    if (ok) ok=!chmod(tmp,0600) && !rename(tmp,dest);
    if (!ok) unlink(tmp);
    free(tmp); free(dest);
    return ok;
}

static sqlite3_stmt *prepare(sqlite3 *db, const char *sql) {
    sqlite3_stmt *st=NULL;
    return sqlite3_prepare_v2(db,sql,-1,&st,NULL)==SQLITE_OK ? st : NULL;
}
static void bind_text(sqlite3_stmt *st,int col,const char *text) {
    if (text) sqlite3_bind_text(st,col,text,-1,SQLITE_TRANSIENT);
}
static bool finish(sqlite3_stmt *st) {
    bool ok=st && sqlite3_step(st)==SQLITE_DONE;
    sqlite3_finalize(st);
    return ok;
}

/* 侧栏和当前页共用一个事务。统计整库，翻页和搜索不改变分类数量。 */
static char *summary(sqlite3 *db,int kind) {
    const char *sql[]={
        "SELECT 'all','',count(*) FROM notes WHERE deleted_at IS NULL "
        "UNION ALL SELECT 'pin','',count(*) FROM notes WHERE deleted_at IS NULL AND pinned "
        "UNION ALL SELECT 'recent','',count(*) FROM notes WHERE deleted_at IS NULL AND updated_at>=strftime('%s','now','-7 days') "
        "UNION ALL SELECT 'kind',source_kind,count(*) FROM notes WHERE deleted_at IS NULL GROUP BY source_kind "
        "UNION ALL SELECT 'tag',j.value,count(*) FROM notes n,json_each(CASE WHEN json_valid(n.tags_json) THEN n.tags_json ELSE '[]' END) j "
        "WHERE n.deleted_at IS NULL AND j.type='text' GROUP BY j.value "
        "UNION ALL SELECT 'trash','',count(*) FROM notes WHERE deleted_at IS NOT NULL",
        ("SELECT 'all','',count(*) FROM clipboard_items UNION ALL SELECT 'pin','',count(*) FROM clipboard_items WHERE pinned "
        "UNION ALL SELECT 'snippets','',count(*) FROM clipboard_items WHERE snippet_name IS NOT NULL "
        "UNION ALL SELECT 'type',payload,count(*) FROM clipboard_items GROUP BY payload "
        "UNION ALL SELECT 'app',source_bundle_id,count(*) FROM clipboard_items WHERE source_bundle_id IS NOT NULL GROUP BY source_bundle_id")
    };
    if (kind>=HISTORY) return NULL;
    sqlite3_stmt *st=prepare(db,sql[kind]);
    if (!st) return NULL;
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *array=yyjson_mut_arr(d);
    yyjson_mut_doc_set_root(d,array);
    while (sqlite3_step(st)==SQLITE_ROW) {
        yyjson_mut_val *o=yyjson_mut_obj(d);
        const char *k=(const char *)sqlite3_column_text(st,0), *v=(const char *)sqlite3_column_text(st,1);
        if (!k || !v || strlen(v)>255) continue;
        yyjson_mut_obj_add_strcpy(d,o,"scope",k);
        yyjson_mut_obj_add_strcpy(d,o,"value",v);
        yyjson_mut_obj_add_int(d,o,"count",sqlite3_column_int(st,2));
        yyjson_mut_arr_append(array,o);
    }
    sqlite3_finalize(st);
    char *s=yyjson_mut_write(d,0,NULL);
    yyjson_mut_doc_free(d);
    return s;
}

static char *list(sqlite3 *db,int kind,const yc_msg *m,yc_tool_page *page) {
    const char *sql[]={
        "SELECT id,title,body,pinned,tags_json,source_app,CAST(round(updated_at*1000000) AS INTEGER),NULL,"
        "source_kind,input,model,created_at,original_body,command FROM notes WHERE (deleted_at IS NOT NULL)=?2 "
        "AND instr(lower(title||char(10)||body||tags_json||input),lower(?1))>0 "
        "AND (?4!='pin' OR pinned) AND (?4!='recent' OR updated_at>=strftime('%s','now','-7 days')) "
        "AND (?4!='kind' OR source_kind=?5) AND (?4!='tag' OR EXISTS(SELECT 1 FROM json_each(CASE WHEN json_valid(tags_json) THEN tags_json ELSE '[]' END) WHERE value=?5)) "
        "ORDER BY pinned DESC, CASE WHEN ?6=1 THEN created_at END DESC, CASE WHEN ?6=2 THEN title END COLLATE NOCASE, updated_at DESC,id LIMIT 81 OFFSET ?3",
        "SELECT id,coalesce(snippet_name,substr(text,1,60),file_paths,image_path),coalesce(text,file_paths,image_path,''),pinned,"
        "payload,coalesce(source_app_name,source_bundle_id),date,byte_size,source_bundle_id,file_paths,image_path,image_width,image_height,snippet_alias "
        "FROM clipboard_items WHERE instr(lower(coalesce(text,'')||coalesce(file_paths,'')||coalesce(snippet_name,'')||coalesce(snippet_alias,'')||coalesce(source_app_name,'')||coalesce(source_bundle_id,'')),lower(?1))>0 "
        "AND (?4!='app' OR source_bundle_id=?5) AND (?4!='snippets' OR snippet_name IS NOT NULL) AND (?2=0 OR pinned) AND (?4!='type' OR payload=?5) ORDER BY pinned DESC,date DESC,id LIMIT 81 OFFSET ?3",
        "SELECT id,datetime(date,'unixepoch','localtime'),coalesce(post_processed_text,persona_result_text,transcript_text,error_message,''),"
        "0,mode,audio_file_path,date,transcription_status FROM history_records WHERE instr(lower(coalesce(transcript_text,'')||coalesce(post_processed_text,'')),"
        "lower(?1))>0 AND (?2=0 OR transcription_status='failed') ORDER BY date DESC LIMIT 81 OFFSET ?3"
    };
    const char *q=!strcmp(m->s1,"versions") ?
        "SELECT note_id,title,body,0,'',NULL,created_at FROM note_revisions WHERE note_id=?1 ORDER BY created_at DESC LIMIT 81 OFFSET ?3" : sql[kind];
    sqlite3_stmt *st=prepare(db,q);
    if (!st) return NULL;
    bind_text(st,1,m->s2 ? m->s2 : "");
    if (strcmp(m->s1,"versions")) sqlite3_bind_int(st,2,m->i1!=0);
    sqlite3_bind_int(st,3,m->i2>0 ? m->i2 : 0);
    if (sqlite3_bind_parameter_count(st)>=5) {
        bind_text(st,4,m->s3 ? m->s3 : "");
        bind_text(st,5,m->s4 ? m->s4 : "");
        if (sqlite3_bind_parameter_count(st)==6) sqlite3_bind_int(st,6,m->i3);
    }
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *arr=yyjson_mut_arr(d);
    yyjson_mut_doc_set_root(d,arr);
    const char *fields[]={"id","title","body","pin","tags","source","time","count"};
    const char *extra[][6]={{"kind","input","model","created","original","command"},
        {"app","files","image","width","height","alias"}};
    int rc;
    size_t size=0;
    while ((rc=sqlite3_step(st))==SQLITE_ROW) {
        if (size>(2u<<20) || yyjson_mut_arr_size(arr)>=80) { page->more=1; rc=SQLITE_DONE; break; }
        yyjson_mut_val *o=yyjson_mut_obj(d);
        for (int i=0;i<sqlite3_column_count(st);i++) {
            const char *v=(const char *)sqlite3_column_text(st,i);
            if (v) { size+=strlen(v); yyjson_mut_obj_add_strcpy(d,o,i<8 ? fields[i] : extra[kind][i-8],v); }
        }
        yyjson_mut_arr_append(arr,o);
    }
    sqlite3_finalize(st);
    char *json=rc==SQLITE_DONE ? yyjson_mut_write(d,0,NULL) : NULL;
    yyjson_mut_doc_free(d);
    return json;
}
static bool transfer(sqlite3 *src,sqlite3 *db,const char *read,const char *write) {
    sqlite3_stmt *a=prepare(src,read), *b=prepare(db,write);
    bool ok=a && b && sqlite3_column_count(a)==sqlite3_bind_parameter_count(b);
    while (ok) {
        int rc=sqlite3_step(a);
        if (rc==SQLITE_DONE) break;
        if (rc!=SQLITE_ROW) { ok=false; break; }
        sqlite3_reset(b);
        for (int i=0;i<sqlite3_column_count(a);i++)
            if (sqlite3_bind_value(b,i+1,sqlite3_column_value(a,i))!=SQLITE_OK) ok=false;
        if (ok) ok=sqlite3_step(b)==SQLITE_DONE;
    }
    sqlite3_finalize(a); sqlite3_finalize(b);
    return ok;
}

/* 来源只读，同一快照中的正文与版本一起提交。旧记录只增不改。 */
static bool import(sqlite3 *db,const char *path) {
    if (!path || !yc_path_absolute(path)) return false;
    sqlite3 *src=NULL;
    bool ok=sqlite3_open_v2(path,&src,SQLITE_OPEN_READONLY,NULL)==SQLITE_OK;
    if (ok) ok=exec_sql(src,"PRAGMA trusted_schema=OFF; BEGIN;");
    if (ok) ok=exec_sql(db,"CREATE TEMP TABLE added(id TEXT PRIMARY KEY);"
        "CREATE TEMP TRIGGER track AFTER INSERT ON notes BEGIN INSERT INTO added VALUES(new.id); END;") &&
        transfer(src,db,"SELECT id,title,body,command,keyword,input,model,source_app,source_bundle_id,tags_json,pinned,"
        "created_at,updated_at,edited_at,source_kind,conversation_id,message_id,original_body,deleted_at,author FROM notes WHERE deleted_at IS NULL",
        "INSERT INTO notes(id,title,body,command,keyword,input,model,source_app,source_bundle_id,tags_json,pinned,created_at,"
        "updated_at,edited_at,source_kind,conversation_id,message_id,original_body,deleted_at,author) "
        "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT DO NOTHING") &&
        transfer(src,db,"SELECT note_id,title,body,created_at FROM note_revisions",
        "INSERT INTO note_revisions(note_id,title,body,created_at) SELECT ?1,?2,?3,?4 WHERE EXISTS(SELECT 1 FROM added WHERE id=?1)");
    sqlite3_close(src);
    return ok;
}

/* 仅管理这版新采集的历史。旧库的记录、固定内容和常用片段不参与自动清理。 */
typedef struct clip_file { struct clip_file *next; char *path; } clip_file;
static bool prune(sqlite3 *db,const char *dir,const yc_msg *m,clip_file **files) {
    bool manual=!strcmp(m->s1,"deleteClip");
    sqlite3_stmt *st=prepare(db,manual ?
        "DELETE FROM clipboard_items WHERE id=?1 RETURNING id,image_path" :
        "WITH recent AS MATERIALIZED (SELECT c.id,c.date,row_number() OVER (ORDER BY c.date DESC,c.id) AS pos,"
        "sum(CASE WHEN c.payload='image' THEN c.byte_size ELSE 0 END) OVER (ORDER BY c.date DESC,c.id) AS bytes "
        "FROM clipboard_items c JOIN rcode_clip_cache r ON c.id=r.id WHERE NOT c.pinned AND c.snippet_name IS NULL) "
        "DELETE FROM clipboard_items WHERE id IN (SELECT id FROM recent WHERE pos>?1 OR date<?2 OR (?3>0 AND bytes>?3)) "
        "RETURNING id,image_path");
    if (!st) return false;
    if (manual) bind_text(st,1,m->s2);
    else {
        sqlite3_bind_int(st,1,m->i1);
        sqlite3_bind_double(st,2,m->i2 ? yc_now()-86400.0*m->i2 : 0);
        sqlite3_bind_int64(st,3,(sqlite3_int64)m->i3*1024*1024);
    }
    int rc,n=0;
    while ((rc=sqlite3_step(st))==SQLITE_ROW) {
        n++;
        const char *id=(const char *)sqlite3_column_text(st,0), *path=(const char *)sqlite3_column_text(st,1);
        uuid_t uuid;
        if (!id || !path || uuid_parse(id,uuid)) continue;
        char *expected=yc_printf("%s/clipboard-images/%s.png",dir,id);
        if (strcmp(path,expected)) { free(expected); continue; }
        clip_file *entry=malloc(sizeof *entry);
        if (entry) { *entry=(clip_file){*files,expected}; *files=entry; }
        else free(expected);
    }
    sqlite3_finalize(st);
    return rc==SQLITE_DONE && (!manual || n==1);
}


static bool change(sqlite3 *db,int kind,const yc_msg *m,const char *dir,char **new_file,clip_file **files,yc_tool_page *page) {
    const char *op=m->s1, *a=m->s2, *b=m->s3;
    if (!a || !*a) return false;
    if (!strcmp(op,"deleteClip")) return prune(db,dir,m,files);
    if (!strcmp(op,"snippet")) {
        if (!b || strlen(b)>200) return false;
        const char *alias=*b && m->s4 ? m->s4 : "";
        if (strlen(alias)>160) return false;
        sqlite3_stmt *save=prepare(db,"UPDATE clipboard_items SET snippet_name=nullif(?2,''),snippet_alias=nullif(?3,''),"
            "snippet_alias_key=nullif(?4,'') WHERE id=?1 AND payload='text' AND (?4='' OR NOT EXISTS("
            "SELECT 1 FROM clipboard_items WHERE id<>?1 AND snippet_alias_key=?4))");
        if (!save) return false;
        bind_text(save,1,a); bind_text(save,2,b); bind_text(save,3,alias);
        char *key=yc_tools_key(alias);
        bind_text(save,4,key); free(key);
        return finish(save) && sqlite3_changes(db)==1;
    }
    if (!strcmp(op,"importNotes")) return import(db,a);
    uuid_t uuid;
    uuid_string_t id;
    uuid_generate_random(uuid);
    uuid_unparse_upper(uuid,id);
    sqlite3_stmt *st=NULL;
    double now=yc_now();
    if (!strcmp(op,"saveNote")) {
        bool edit=m->s4 && *m->s4;
        if (edit) {
            st=prepare(db,"INSERT INTO note_revisions(note_id,title,body,created_at) SELECT id,title,body,?2 "
                "FROM notes WHERE id=?1 AND deleted_at IS NULL AND CAST(round(updated_at*1000000) AS INTEGER)=?3");
            if (!st) return false;
            bind_text(st,1,m->s4); sqlite3_bind_double(st,2,now); sqlite3_bind_int64(st,3,(sqlite3_int64)m->ver);
            if (!finish(st) || sqlite3_changes(db)!=1) return false;
        }
        st=prepare(db,edit ?
            "UPDATE notes SET title=?2,original_body=CASE WHEN source_kind NOT IN ('manual','import') THEN coalesce(original_body,body) "
            "ELSE original_body END,body=?3,updated_at=?4,edited_at=?4,tags_json=coalesce(?5,tags_json) WHERE id=?1" :
            "INSERT INTO notes(id,title,body,command,keyword,input,created_at,updated_at,source_kind,tags_json)"
            " VALUES(?1,?2,?3,'RCode','','',?4,?4,?6,coalesce(?5,'[]'))");
        if (!st) return false;
        char title[512];
        yc_snprintf(title,sizeof title,"%s",b && *b ? b : a);
        title[strcspn(title,"\r\n")]=0;
        bind_text(st,1,edit ? m->s4 : id); bind_text(st,2,title); bind_text(st,3,a); sqlite3_bind_double(st,4,now);
        if (m->nblob) {
            yyjson_doc *doc=m->nblob<=4096 ? yyjson_read(m->blob,m->nblob,0) : NULL;
            yyjson_val *array=yyjson_doc_get_root(doc), *v;
            size_t i,n;
            bool ok=yyjson_is_arr(array) && yyjson_arr_size(array)<=64;
            yyjson_arr_foreach(array,i,n,v) if (!yyjson_is_str(v) || yyjson_get_len(v)>128) ok=false;
            yyjson_doc_free(doc);
            if (!ok) { sqlite3_finalize(st); return false; }
            sqlite3_bind_text(st,5,m->blob,(int)m->nblob,SQLITE_TRANSIENT);
        }
        if (!edit) bind_text(st,6,m->i1==1 ? "screenshot" : m->i1==2 ? "import" : "manual");
        yc_snprintf(page->id,sizeof page->id,"%s",edit ? m->s4 : id);
        page->version=(uint64_t)llround(now*1e6);
    } else if (!strcmp(op,"saveHistory")) {
        st=prepare(db,"INSERT INTO history_records(id,date,mode,audio_file_path,transcript_text,recording_status,"
            "transcription_status,processing_status,apply_status,error_message) VALUES(?1,?2,'dictation',?3,?4,'succeeded',?5,'skipped','skipped',?6)");
        if (!st) return false;
        bind_text(st,1,id); sqlite3_bind_double(st,2,now); bind_text(st,3,b);
        bind_text(st,m->i1 ? 6 : 4,a); bind_text(st,5,m->i1 ? "failed" : "succeeded");
    } else if (!strcmp(op,"clipImage") || !strcmp(op,"clipFiles")) {
        bool image=!strcmp(op,"clipImage");
        char hex[72]={0};
        unsigned char hash[32];
        uint32_t w=0,h=0;
        if (image) {
            if (m->nblob<32 || m->nblob>(24u<<20) || !m->blob || memcmp(m->blob,"\x89PNG\r\n\x1a\n",8)) return false;
            for (int i=0;i<4;i++) {
                w=(w<<8)|(unsigned char)m->blob[16+i];
                h=(h<<8)|(unsigned char)m->blob[20+i];
            }
            if (!w || !h || (uint64_t)w*h>32000000) return false;
            yc_sha256_of(m->blob,m->nblob,hash);
            memcpy(hex,"image:",6); yc_hex(hash,32,hex+6);
            char *folder=yc_printf("%s/clipboard-images",dir);
            char *file=yc_printf("%s/%s.png",folder,id);
            bool ok=yc_mkdirs(folder) && yc_write_atomic(file,m->blob,m->nblob);
            free(folder);
            if (!ok) { free(file); return false; }
            chmod(file,0600);
            *new_file=file;
        } else {
            yyjson_doc *d=yyjson_read(a,strlen(a),0);
            yyjson_val *paths=yyjson_doc_get_root(d),*path;
            size_t i,n;
            bool ok=yyjson_arr_size(paths)>0;
            yc_buf buf={0};
            yc_buf_puts(&buf,"files:");
            yyjson_arr_foreach(paths,i,n,path) {
                const char *s=yyjson_get_str(path);
                if (!s || *s!='/' || strlen(s)!=yyjson_get_len(path)) { ok=false; break; }
                if (i) yc_buf_puts(&buf,"\n");
                yc_buf_puts(&buf,s);
            }
            yc_sha256_of(buf.p,buf.len,hash); yc_hex(hash,32,hex);
            yc_buf_free(&buf); yyjson_doc_free(d);
            if (!ok) return false;
        }
        st=prepare(db,"INSERT INTO clipboard_items(id,payload,date,file_paths,image_path,image_width,image_height,byte_size,content_hash,source_bundle_id)"
            " VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10) ON CONFLICT(content_hash) DO UPDATE SET date=excluded.date,source_bundle_id=excluded.source_bundle_id RETURNING id");
        if (!st) return false;
        bind_text(st,1,id); bind_text(st,2,image ? "image" : "files"); sqlite3_bind_double(st,3,now);
        if (image) { bind_text(st,5,*new_file); sqlite3_bind_int(st,6,w); sqlite3_bind_int(st,7,h); }
        else bind_text(st,4,a);
        sqlite3_bind_int64(st,8,(sqlite3_int64)m->nblob); bind_text(st,9,hex); bind_text(st,10,b);
        if (sqlite3_step(st)!=SQLITE_ROW) { sqlite3_finalize(st); return false; }
        if (image && strcmp((const char *)sqlite3_column_text(st,0),id)) {
            unlink(*new_file); free(*new_file); *new_file=NULL;
        }
    } else if (!strcmp(op,"clipText")) {
        char *input=yc_printf("text:%s",a),hex[65];
        unsigned char hash[32];
        yc_sha256_of(input,strlen(input),hash); free(input);
        yc_hex(hash,32,hex);
        st=prepare(db,"INSERT INTO clipboard_items(id,payload,date,text,byte_size,content_hash,source_bundle_id)"
            " VALUES(?1,'text',?2,?3,?4,?5,?6) ON CONFLICT(content_hash) DO UPDATE SET date=excluded.date,"
            "source_bundle_id=excluded.source_bundle_id");
        if (!st) return false;
        bind_text(st,1,id); sqlite3_bind_double(st,2,now); bind_text(st,3,a); sqlite3_bind_int(st,4,(int)strlen(a));
        bind_text(st,5,hex); bind_text(st,6,b);
    } else {
        const char *sql=NULL;
        if (!strcmp(op,"pinNote")) sql="UPDATE notes SET pinned=NOT pinned WHERE id=?1";
        if (!strcmp(op,"pinClip")) sql="UPDATE clipboard_items SET pinned=NOT pinned WHERE id=?1";
        if (!strcmp(op,"trashNote")) sql="UPDATE notes SET deleted_at=strftime('%s','now') WHERE id=?1";
        if (!strcmp(op,"restoreNote")) sql="UPDATE notes SET deleted_at=NULL WHERE id=?1";
        if (!sql || !(st=prepare(db,sql))) return false;
        bind_text(st,1,a);
    }
    if (!finish(st) || sqlite3_changes(db)!=1) return false;
    if (kind!=CLIPS || !strcmp(op,"pinClip")) return true;
    sqlite3_stmt *cache=prepare(db,"INSERT OR IGNORE INTO rcode_clip_cache SELECT id FROM clipboard_items WHERE id=?1");
    if (!cache) return false;
    bind_text(cache,1,id);
    return finish(cache) && prune(db,dir,m,files);
}

char *yc_tool_store(const char *root,const yc_msg *m,yc_tool_page *page) {
    const char *op=m->s1;
    int kind=(!strcmp(op,"clipboard") || !strcmp(op,"clipText") || !strcmp(op,"clipFiles") || !strcmp(op,"clipImage") || !strcmp(op,"snippet") || !strcmp(op,"pinClip") || !strcmp(op,"deleteClip")) ? CLIPS :
             (!strcmp(op,"history") || !strcmp(op,"saveHistory")) ? HISTORY : NOTES;
    bool exporting=!strcmp(op,"exportNotes");
    bool read=exporting || !strcmp(op,"notes") || !strcmp(op,"clipboard") || !strcmp(op,"versions") || !strcmp(op,"history");
    char *dir=yc_printf("%s/toolbox/data",root), *path=yc_printf("%s/%s",dir,files[kind]);
    sqlite3 *db=NULL;
    bool existing=yc_file_exists(path);
    char *result=NULL,*created=NULL;
    clip_file *files=NULL;
    if (!yc_mkdirs(dir) || sqlite3_open(path,&db)!=SQLITE_OK) goto done;
    if (!existing) chmod(path,0600);
    sqlite3_busy_timeout(db,400);
    if (existing && !read && !snapshot(db,dir,kind)) goto done;
    if (!exec_sql(db,"PRAGMA trusted_schema=OFF; PRAGMA journal_mode=WAL; BEGIN IMMEDIATE;") || !exec_sql(db,schema[kind])) goto done;
    if (exporting) result=yc_export_notes(db,m->s2,m->s3);
    else if (!strcmp(op,"importMarkdown")) {
        page->added=yc_import_notes(db,m->s2,&page->skipped);
        if (page->added>=0) result=yc_strdup("ok");
    } else if (read) {
        result=list(db,kind,m,page);
        if (strcmp(op,"versions") && !m->i2) page->counts=summary(db,kind);
    }
    else if (change(db,kind,m,dir,&created,&files,page)) {
        if (kind!=CLIPS || exec_sql(db,"DELETE FROM rcode_clip_cache WHERE id NOT IN (SELECT id FROM clipboard_items)")) result=yc_strdup("ok");
    }
    if (!result || !exec_sql(db,"COMMIT;")) {
        exec_sql(db,"ROLLBACK;");
        free(result); result=NULL;
    }
done:
    sqlite3_close(db);
    if (!result && created) unlink(created);
    while (files) {
        clip_file *next=files->next;
        if (result) { char error[256]; yc_trash(files->path,error,sizeof error); }
        free(files->path); free(files); files=next;
    }
    free(created); free(dir); free(path);
    return result;
}
#endif
