/* Google Cloud Speech V2 的有界双向流。复用现有 Protobuf 读取器，处理跨帧和粘包。 */
#ifdef __APPLE__
#include "core/tool_stream.h"
#include "base/util.h"
#include "base/pb.h"
#include <curl/curl.h>
#include <uv.h>
#include <stdlib.h>
#include <string.h>

struct yc_speech_stream {
    uv_mutex_t lock;
    yc_buf incoming,outgoing;
    char *url;
    struct curl_slist *headers;
    bool eof,cancel,paused,final,local;
    int status;
    void (*partial)(void *,const char *,bool);
    void *user;
};

static void put(yc_buf *b,size_t n) {
    while (n>=128) { char c=(char)((n&127)|128); yc_buf_append(b,&c,1); n>>=7; }
    char c=(char)n;
    yc_buf_append(b,&c,1);
}
static void bytes(yc_buf *b,int key,const char *data,size_t n) {
    put(b,(size_t)key*8+2); put(b,n); yc_buf_append(b,data,n);
}
static void frame(yc_buf *b,yc_buf *payload) {
    size_t n=payload->len;
    char header[5]={0,(char)(n>>24),(char)(n>>16),(char)(n>>8),(char)n};
    yc_buf_append(b,header,5); yc_buf_append(b,payload->p,n);
    yc_buf_free(payload);
}
static void consume(yc_buf *b,size_t n) {
    b->len-=n;
    if (b->len) memmove(b->p,b->p+n,b->len);
}
static void add_header(yc_speech_stream *s,const char *h) { s->headers=curl_slist_append(s->headers,h); }

yc_speech_stream *yc_speech_open(const char *project,const char *token,const char *model,const char *lang,int port) {
    if (!project || !*project || strlen(project)>128 || strspn(project,"abcdefghijklmnopqrstuvwxyz0123456789-")!=strlen(project) ||
        !token || !*token || strpbrk(token,"\r\n") || !model || !*model || !lang) return NULL;
    yc_speech_stream *s=calloc(1,sizeof *s);
    if (!s) return NULL;
    uv_mutex_init(&s->lock);
    s->status=-1;
    bool us=!strcmp(model,"chirp_3");
    const char *location=us ? "us" : "global";
    const char *route="/google.cloud.speech.v2.Speech/StreamingRecognize";
    s->local=port>0 && port<65536 && getenv("YCODE_SELFTEST") && !strcmp(project,"fixture-project");
    s->url=s->local ? yc_printf("http://127.0.0.1:%d%s",port,route) : yc_printf("https://%sspeech.googleapis.com%s",us ? "us-" : "",route);
    add_header(s,"content-type: application/grpc");
    add_header(s,"te: trailers");
    add_header(s,"expect:");
    char *auth=!strncmp(token,"AIza",4) ? yc_printf("x-goog-api-key: %s",token) :
        yc_printf("authorization: Bearer %s",strncasecmp(token,"Bearer ",7) ? token : token+7);
    add_header(s,auth); free(auth);
    char *header=yc_printf("x-goog-request-params: recognizer=projects%%2F%s%%2Flocations%%2F%s%%2Frecognizers%%2F_",project,location);
    add_header(s,header); free(header);
    char *recognizer=yc_printf("projects/%s/locations/%s/recognizers/_",project,location);
    yc_buf cfg={0},stream={0},request={0};
    /* ExplicitDecodingConfig 编码 LINEAR16，16 kHz，单声道。 */
    bytes(&cfg,8,"\x08\x01\x10\x80\x7d\x18\x01",7);
    bytes(&cfg,9,model,strlen(model)); bytes(&cfg,10,lang,strlen(lang));
    bytes(&stream,1,cfg.p,cfg.len); bytes(&stream,2,"\x10\x01",2);
    bytes(&request,3,recognizer,strlen(recognizer)); bytes(&request,6,stream.p,stream.len);
    frame(&s->outgoing,&request);
    yc_buf_free(&cfg); yc_buf_free(&stream); free(recognizer);
    return s;
}

bool yc_speech_feed(yc_speech_stream *s,const void *audio,size_t n) {
    if (!s || !audio || !n || (n&1) || n>24000) return false;
    uv_mutex_lock(&s->lock);
    bool ok=!s->cancel && !s->eof && s->outgoing.len+n<=(512u<<10);
    if (ok) {
        yc_buf b={0}; bytes(&b,5,audio,n); frame(&s->outgoing,&b);
    }
    uv_mutex_unlock(&s->lock);
    return ok;
}

void yc_speech_end(yc_speech_stream *s,bool cancel) {
    if (!s) return;
    uv_mutex_lock(&s->lock);
    s->eof=true; s->cancel|=cancel;
    uv_mutex_unlock(&s->lock);
}
static size_t read_audio(char *dst,size_t size,size_t count,void *u) {
    yc_speech_stream *s=u;
    uv_mutex_lock(&s->lock);
    size_t n=size*count;
    if (n>s->outgoing.len) n=s->outgoing.len;
    if (n) { memcpy(dst,s->outgoing.p,n); consume(&s->outgoing,n); }
    else if (!s->eof) { s->paused=true; n=CURL_READFUNC_PAUSE; }
    uv_mutex_unlock(&s->lock);
    return n;
}
static size_t headers(char *buf,size_t size,size_t count,void *u) {
    size_t n=size*count;
    yc_speech_stream *s=u;
    if (n>=13 && !strncasecmp(buf,"grpc-status:",12)) {
        char *line=yc_strndup(buf+12,n-12);
        s->status=atoi(line);
        free(line);
    }
    return n;
}
static bool receive(yc_speech_stream *s,const void *data,size_t len) {
    yc_pb_reader rd=yc_pb_of(data,len);
    yc_pb_field f;
    while (yc_pb_next(&rd,&f)) if (f.number==6 && f.wire==YC_PB_BYTES) {
        const unsigned char *alt,*text;
        size_t a,n;
        uint64_t done=0;
        yc_pb_varint(f.data,f.len,2,&done);
        if (!yc_pb_bytes(f.data,f.len,1,&alt,&a) || !yc_pb_bytes(alt,a,1,&text,&n) || !n || n>(128u<<10) || memchr(text,0,n)) continue;
        char *value=yc_strndup((const char *)text,n);
        s->partial(s->user,value,done!=0);
        s->final|=done!=0;
        free(value);
    }
    return !rd.broken;
}
static size_t write_reply(char *src,size_t size,size_t count,void *u) {
    yc_speech_stream *s=u;
    size_t n=size*count;
    yc_buf *b=&s->incoming;
    if (b->len+n>(1u<<20)) return 0;
    yc_buf_append(b,src,n);
    while (b->len>=5) {
        unsigned char *p=(unsigned char *)b->p;
        size_t len=((size_t)p[1]<<24)|((size_t)p[2]<<16)|((size_t)p[3]<<8)|p[4];
        if (p[0] || len>(1u<<20)-5) return 0;
        if (b->len<len+5) break;
        if (!receive(s,p+5,len)) return 0;
        consume(b,len+5);
    }
    return n;
}

bool yc_speech_run(yc_speech_stream *s,void (*partial)(void *,const char *,bool),void *user) {
    CURL *easy=curl_easy_init();
    CURLM *multi=curl_multi_init();
    if (!easy || !multi) { if (easy) curl_easy_cleanup(easy); if (multi) curl_multi_cleanup(multi); return false; }
    s->partial=partial; s->user=user;
    curl_easy_setopt(easy,CURLOPT_URL,s->url);
    curl_easy_setopt(easy,CURLOPT_HTTP_VERSION,s->local ? CURL_HTTP_VERSION_2_PRIOR_KNOWLEDGE : CURL_HTTP_VERSION_2TLS);
    curl_easy_setopt(easy,CURLOPT_HTTPHEADER,s->headers);
    curl_easy_setopt(easy,CURLOPT_POST,1L);
    curl_easy_setopt(easy,CURLOPT_READFUNCTION,read_audio);
    curl_easy_setopt(easy,CURLOPT_READDATA,s);
    curl_easy_setopt(easy,CURLOPT_WRITEFUNCTION,write_reply);
    curl_easy_setopt(easy,CURLOPT_WRITEDATA,s);
    curl_easy_setopt(easy,CURLOPT_HEADERFUNCTION,headers);
    curl_easy_setopt(easy,CURLOPT_HEADERDATA,s);
    curl_easy_setopt(easy,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(easy,CURLOPT_TIMEOUT,300L);
    curl_easy_setopt(easy,CURLOPT_CONNECTTIMEOUT,10L);
    if (s->local) curl_easy_setopt(easy,CURLOPT_NOPROXY,"*");
    int running=1;
    bool ok=false;
    if (curl_multi_add_handle(multi,easy)!=CURLM_OK) running=0;
    while (running) {
        uv_mutex_lock(&s->lock);
        bool cancelled=s->cancel,resume=s->paused && (s->outgoing.len || s->eof);
        uv_mutex_unlock(&s->lock);
        if (cancelled) break;
        if (resume) { s->paused=false; curl_easy_pause(easy,CURLPAUSE_CONT); }
        if (curl_multi_perform(multi,&running)!=CURLM_OK) break;
        if (running && curl_multi_poll(multi,NULL,0,25,NULL)!=CURLM_OK) break;
    }
    int unread;
    CURLMsg *result=curl_multi_info_read(multi,&unread);
    long http=0;
    curl_easy_getinfo(easy,CURLINFO_RESPONSE_CODE,&http);
    ok=result && result->msg==CURLMSG_DONE && result->data.result==CURLE_OK && http==200 &&
       s->status==0 && !s->incoming.len && s->final;
    curl_multi_remove_handle(multi,easy);
    curl_multi_cleanup(multi); curl_easy_cleanup(easy);
    return ok;
}
void yc_speech_free(yc_speech_stream *s) {
    if (!s) return;
    uv_mutex_destroy(&s->lock);
    yc_buf_free(&s->incoming); yc_buf_free(&s->outgoing);
    curl_slist_free_all(s->headers); free(s->url); free(s);
}
#endif
