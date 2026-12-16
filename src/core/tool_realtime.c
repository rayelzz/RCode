/* 来自原生工具的三个实时语音协议。网络线程拥有连接，核心线程只投递有界的 PCM。 */
#include "core/tool_realtime.h"
#include "base/util.h"
#include "base/sha256.h"
#include "os/tool_socket.h"
#include <stdlib.h>
#include <string.h>
#include <uuid/uuid.h>
#include <uv.h>
#include <yyjson.h>
#include <zlib.h>

enum { SONIOX, ALI, QWEN, DOUBAO };
struct yc_realtime {
    int type;
    char *model,*key,*token,*vocab;
    uuid_string_t id;
    yc_buf queue,confirmed;
    char *last;
    uv_mutex_t lock;
    bool eof,cancel,ready,finished;
    void *socket;
};
static const char *str(yyjson_val *o,const char *key) {
    const char *s=yyjson_get_str(yyjson_obj_get(o,key));
    return s ? s : "";
}
yc_realtime *yc_realtime_open(const char *wire,const char *model,const char *key,const char *vocab) {
    if (!wire || !model || !*model || !key || !*key || strpbrk(key,"\r\n")) return NULL;
    int type=!strcmp(wire,"tools.soniox") ? SONIOX : !strcmp(wire,"tools.aliCloud") ?
        (!strncasecmp(model,"qwen",4) ? QWEN : ALI) : !strcmp(wire,"tools.doubaoRealtime") ? DOUBAO : -1;
    if (type<0) return NULL;
    yc_realtime *r=calloc(1,sizeof *r);
    if (!r) return NULL;
    uv_mutex_init(&r->lock);
    r->key=yc_strdup(key); r->model=yc_strdup(model); r->vocab=yc_strdup(vocab);
    r->type=type;
    if (type==DOUBAO) {
        char *sep=strchr(r->key,'|');
        if (!sep) { yc_realtime_free(r); return NULL; }
        *sep++=0;
        while (*sep==' ') sep++;
        char *end=r->key+strlen(r->key);
        while (end>r->key && end[-1]==' ') *--end=0;
        if (!*sep || !*r->key) { yc_realtime_free(r); return NULL; }
        r->token=yc_strdup(sep);
    }
    uuid_t uuid; uuid_generate_random(uuid); uuid_unparse_lower(uuid,r->id);
    if (type==ALI) yc_hex(uuid,16,r->id);
    return r;
}
bool yc_realtime_feed(yc_realtime *r,const void *bytes,size_t n) {
    if (!bytes || !n || n>24000 || n%2) return false;
    uv_mutex_lock(&r->lock);
    bool ok=!r->eof && !r->cancel && r->queue.len+n<=(512u<<10);
    if (ok) yc_buf_append(&r->queue,bytes,n);
    uv_mutex_unlock(&r->lock);
    return ok;
}
void yc_realtime_end(yc_realtime *r,bool cancel) {
    uv_mutex_lock(&r->lock);
    r->eof=true; r->cancel|=cancel;
    uv_mutex_unlock(&r->lock);
}
void yc_realtime_free(yc_realtime *r) {
    if (!r) return;
    uv_mutex_destroy(&r->lock);
    yc_buf_free(&r->queue); yc_buf_free(&r->confirmed);
    free(r->model); free(r->key); free(r->token); free(r->last); free(r->vocab); free(r);
}

static bool binary(yc_realtime *r,const void *data,size_t n,bool init,bool end) {
    uint8_t prefix[]={0x11,init ? 0x10 : end ? 0x22 : 0x20,init ? 0x10 : 0,0,
        (uint8_t)(n>>24),(uint8_t)(n>>16),(uint8_t)(n>>8),(uint8_t)n};
    yc_buf packet={0};
    yc_buf_append(&packet,(char *)prefix,sizeof prefix);
    if (n) yc_buf_append(&packet,data,n);
    bool ok=yc_ws_put(r->socket,packet.p,packet.len,true);
    yc_buf_free(&packet);
    return ok;
}

static bool begin(yc_realtime *r) {
    const char *urls[]={"wss://stt-rt.soniox.com/transcribe-websocket","wss://dashscope.aliyuncs.com/api-ws/v1/inference/",
        "wss://dashscope.aliyuncs.com/api-ws/v1/realtime","wss://openspeech.bytedance.com/api/v3/sauc/bigmodel_async"};
    char *auth=yc_printf("Bearer %s",r->key);
    const char *doubao[]={"X-Api-App-Key",r->key,"X-Api-Access-Key",r->token,"X-Api-Resource-Id",r->model,"X-Api-Connect-Id",r->id,NULL};
    const char *headers[]={r->type==SONIOX ? NULL : "Authorization",auth,NULL};
    const char *url=urls[r->type];
    char fixture[128];
    if (getenv("YCODE_SELFTEST") && getenv("RCODE_WS_TEST_PORT") && !strcmp(r->key,"fixture-secret")) {
        yc_snprintf(fixture,sizeof fixture,"ws://127.0.0.1:%d/%d",atoi(getenv("RCODE_WS_TEST_PORT")),r->type);
        url=fixture;
    }
    r->socket=yc_ws_connect(url,r->type==DOUBAO ? doubao : headers);
    free(auth);
    if (!r->socket) return false;
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o=yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d,o);
    if (r->type==SONIOX) {
        yyjson_mut_obj_add_str(d,o,"api_key",r->key);
        yyjson_mut_obj_add_str(d,o,"model",r->model);
        yyjson_mut_obj_add_str(d,o,"audio_format","pcm_s16le");
        yyjson_mut_obj_add_int(d,o,"sample_rate",16000);
        yyjson_mut_obj_add_int(d,o,"num_channels",1);
        if (r->vocab && *r->vocab) {
            yyjson_mut_val *context=yyjson_mut_obj_add_obj(d,o,"context"),*terms=yyjson_mut_obj_add_arr(d,context,"terms");
            char *p=yc_strdup(r->vocab),*t=p,*word;
            while ((word=strsep(&t,"\r\n,"))) if (*word) yyjson_mut_arr_add_strcpy(d,terms,word);
            free(p);
        }
        r->ready=true;
    } else if (r->type==ALI) {
        yyjson_mut_val *h=yyjson_mut_obj_add_obj(d,o,"header");
        yyjson_mut_obj_add_str(d,h,"action","run-task");
        yyjson_mut_obj_add_str(d,h,"task_id",r->id);
        yyjson_mut_obj_add_str(d,h,"streaming","duplex");
        yyjson_mut_val *body=yyjson_mut_obj_add_obj(d,o,"payload");
        yyjson_mut_obj_add_str(d,body,"task_group","audio");
        yyjson_mut_obj_add_str(d,body,"task","asr");
        yyjson_mut_obj_add_str(d,body,"function","recognition");
        yyjson_mut_obj_add_str(d,body,"model",r->model);
        yyjson_mut_obj_add_obj(d,body,"input");
        yyjson_mut_val *params=yyjson_mut_obj_add_obj(d,body,"parameters");
        yyjson_mut_obj_add_str(d,params,"format","pcm");
        yyjson_mut_obj_add_int(d,params,"sample_rate",16000);
        bool para=!strcmp(r->model,"paraformer-realtime-v2");
        yyjson_mut_obj_add_bool(d,params,"semantic_punctuation_enabled",!para);
        yyjson_mut_obj_add_int(d,params,"max_sentence_silence",800);
        if (para) {
            yyjson_mut_obj_add_bool(d,params,"disfluency_removal_enabled",true);
            yyjson_mut_obj_add_bool(d,params,"punctuation_prediction_enabled",true);
        }
    } else if (r->type==QWEN) {
        yyjson_mut_obj_add_str(d,o,"type","session.update");
        yyjson_mut_val *session=yyjson_mut_obj_add_obj(d,o,"session");
        yyjson_mut_arr_add_str(d,yyjson_mut_obj_add_arr(d,session,"modalities"),"text");
        yyjson_mut_obj_add_str(d,session,"input_audio_format","pcm");
        yyjson_mut_obj_add_int(d,session,"sample_rate",16000);
        yyjson_mut_obj_add_null(d,session,"turn_detection");
    } else {
        yyjson_mut_obj_add_str(d,yyjson_mut_obj_add_obj(d,o,"user"),"uid",r->id);
        yyjson_mut_val *audio=yyjson_mut_obj_add_obj(d,o,"audio"),*req=yyjson_mut_obj_add_obj(d,o,"request");
        yyjson_mut_obj_add_str(d,audio,"format","pcm");
        yyjson_mut_obj_add_str(d,audio,"codec","raw");
        yyjson_mut_obj_add_int(d,audio,"rate",16000);
        yyjson_mut_obj_add_int(d,audio,"bits",16);
        yyjson_mut_obj_add_int(d,audio,"channel",1);
        yyjson_mut_obj_add_str(d,req,"model_name","bigmodel");
        yyjson_mut_obj_add_bool(d,req,"enable_punc",true);
        yyjson_mut_obj_add_bool(d,req,"enable_ddc",true);
        yyjson_mut_obj_add_bool(d,req,"enable_nonstream",true);
        yyjson_mut_obj_add_bool(d,req,"show_utterances",true);
        yyjson_mut_obj_add_str(d,req,"result_type","full");
        r->ready=true;
    }
    size_t n=0;
    char *json=yyjson_mut_write(d,0,&n);
    bool ok=json && (r->type==DOUBAO ? binary(r,json,n,true,false) : yc_ws_put(r->socket,json,n,false));
    free(json); yyjson_mut_doc_free(d);
    return ok;
}

static bool send_audio(yc_realtime *r,const char *data,size_t n) {
    if (r->type==DOUBAO) return binary(r,data,n,false,n==0);
    if (r->type!=QWEN && n) return yc_ws_put(r->socket,data,n,true);
    char *json=NULL;
    if (r->type==QWEN && n) {
        char *encoded=yc_base64((const unsigned char *)data,n);
        json=yc_printf("{\"type\":\"input_audio_buffer.append\",\"audio\":\"%s\"}",encoded);
        free(encoded);
    } else if (r->type==QWEN) {
        const char *commit="{\"type\":\"input_audio_buffer.commit\"}";
        if (!yc_ws_put(r->socket,commit,strlen(commit),false)) return false;
        json=yc_strdup("{\"type\":\"session.finish\"}");
    } else if (r->type==ALI) json=yc_printf("{\"header\":{\"action\":\"finish-task\",\"task_id\":\"%s\",\"streaming\":\"duplex\"},\"payload\":{\"input\":{}}}",r->id);
    else json=yc_strdup("");
    bool ok=yc_ws_put(r->socket,json,strlen(json),false);
    free(json);
    return ok;
}
static yyjson_doc *doubao(yc_realtime *r,const uint8_t *p,size_t n) {
    if (n<8 || p[0]>>4!=1 || p[1]>>4!=9 || p[2]>>4!=1) return NULL;
    unsigned flags=p[1]&15;
    size_t off=(p[0]&15)*4+(flags&1 ? 4 : 0);
    if (off<4 || n<off+4) return NULL;
    size_t len=0;
    for (int i=0;i<4;i++) len=len*256+p[off++];
    if (len>n-off) return NULL;
    r->finished=flags==2 || flags==3 || flags==4;
    if (!(p[2]&15)) return yyjson_read((const char *)p+off,len,0);
    if ((p[2]&15)!=1) return NULL;
    z_stream z={0};
    if (inflateInit2(&z,15+16)!=Z_OK) return NULL;
    z.next_in=(uint8_t *)p+off; z.avail_in=(unsigned)len;
    z.next_out=malloc(1u<<20); z.avail_out=1u<<20;
    uint8_t *raw=z.next_out;
    yyjson_doc *doc=raw && inflate(&z,Z_FINISH)==Z_STREAM_END ? yyjson_read((const char *)raw,z.total_out,0) : NULL;
    free(raw); inflateEnd(&z);
    return doc;
}
static bool receive(yc_realtime *r,const char *bytes,size_t size) {
    yyjson_doc *d=r->type==DOUBAO ? doubao(r,(const uint8_t *)bytes,size) : yyjson_read(bytes,size,0);
    yyjson_val *o=yyjson_doc_get_root(d);
    if (!yyjson_is_obj(o)) { yyjson_doc_free(d); return false; }
    bool ok=true;
    if (r->type==SONIOX) {
        ok=!yyjson_obj_get(o,"error_code");
        yyjson_val *token; size_t i,n;
        yc_buf current={0};
        yyjson_arr_foreach(yyjson_obj_get(o,"tokens"),i,n,token) {
            const char *word=str(token,"text");
            if (*word && strcmp(word,"<end>") && strcmp(word,"<fin>"))
                yc_buf_puts(yyjson_get_bool(yyjson_obj_get(token,"is_final")) ? &r->confirmed : &current,word);
        }
        if (yyjson_obj_get(o,"tokens")) yc_replace(&r->last,current.p ? current.p : "");
        yc_buf_free(&current);
        r->finished=yyjson_get_bool(yyjson_obj_get(o,"finished"));
    } else if (r->type==ALI) {
        const char *event=str(yyjson_obj_get(o,"header"),"event");
        if (!strcmp(event,"task-started")) r->ready=true;
        if (!strcmp(event,"task-failed")) ok=false;
        if (!strcmp(event,"task-finished")) r->finished=true;
        yyjson_val *sentence=yyjson_obj_get(yyjson_obj_get(yyjson_obj_get(o,"payload"),"output"),"sentence");
        const char *text=str(sentence,"text");
        if (*text) {
            bool final=yyjson_get_bool(yyjson_obj_get(sentence,"sentence_end"));
            if (final) yc_buf_puts(&r->confirmed,text);
            yc_replace(&r->last,final ? "" : text);
        }
    } else if (r->type==QWEN) {
        const char *event=str(o,"type");
        if (!strcmp(event,"session.created") || !strcmp(event,"session.updated")) r->ready=true;
        if (!strcmp(event,"error") || strstr(event,".failed")) ok=false;
        if (!strcmp(event,"session.finished")) r->finished=true;
        if (strstr(event,"transcription.completed")) {
            yc_buf_puts(&r->confirmed,str(o,"transcript")); yc_replace(&r->last,"");
        } else if (strstr(event,"transcription.text")) {
            char *text=yc_printf("%s%s",str(o,"text"),str(o,"stash"));
            free(r->last); r->last=text;
        }
    } else {
        const char *text=str(yyjson_obj_get(o,"result"),"text");
        if (!*text) text=str(o,"text");
        if (*text) yc_replace(&r->last,text);
    }
    yyjson_doc_free(d);
    if (r->confirmed.len+(r->last ? strlen(r->last) : 0)>(128u<<10)) return false;
    return ok;
}
bool yc_realtime_run(yc_realtime *r,void (*emit)(void *,const char *,bool),void *user) {
    double deadline=yc_now()+300,drain=0;
    bool sent=false,ok=begin(r);
    while (ok && yc_now()<deadline) {
        char data[16000]; size_t n=0;
        uv_mutex_lock(&r->lock);
        bool cancelled=r->cancel;
        if (r->ready && !sent && r->queue.len) {
            n=r->queue.len>sizeof data ? sizeof data : r->queue.len;
            memcpy(data,r->queue.p,n);
            r->queue.len-=n;
            if (r->queue.len) memmove(r->queue.p,r->queue.p+n,r->queue.len);
        }
        bool eof=r->eof && !r->queue.len && r->ready;
        uv_mutex_unlock(&r->lock);
        if (cancelled) { ok=false; break; }
        if (n && !send_audio(r,data,n)) { ok=false; break; }
        if (eof && !sent) {
            if (!send_audio(r,"",0)) { ok=false; break; }
            sent=true; deadline=yc_now()+16;
        }
        char *bytes=NULL; size_t count=0;
        int received=yc_ws_read(r->socket,&bytes,&count);
        if (received<0) { ok=r->finished; break; }
        if (received) {
            ok=receive(r,bytes,count); free(bytes);
            if (!ok) break;
            if (r->finished && !sent) { ok=false; break; }
            if (r->finished && !drain) drain=yc_now()+.35;
            if (r->finished && (r->type==DOUBAO || r->type==SONIOX || (r->confirmed.len && (!r->last || !*r->last)))) break;
            char *partial=yc_printf("%s%s",r->confirmed.p ? r->confirmed.p : "",r->last ? r->last : "");
            if (*partial) emit(user,partial,false);
            free(partial);
        }
        if (drain && yc_now()>=drain) break;
    }
    if (r->socket) yc_ws_close(r->socket);
    if (!ok || !sent || !r->finished) return false;
    if (r->last && *r->last) yc_buf_puts(&r->confirmed,r->last);
    if (!r->confirmed.len) return false;
    emit(user,r->confirmed.p,true);
    return true;
}
