/* 专用翻译与通用文本任务分别调度。只从工具箱已选的专用档案读取凭据。 */
#ifdef __APPLE__
#include "core/core_internal.h"
#include "core/sched.h"
#include "core/tool_translate.h"
#include "base/sha256.h"
#include "os/daemon.h"
#include "os/proc.h"
#include <stdio.h>
#include <CommonCrypto/CommonDigest.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <uuid/uuid.h>

enum { DEEPL,GOOGLE,MICROSOFT,BAIDU,YOUDAO,TENCENT,VOLC };
static const char *types[]={"deepl","google","microsoft","baidu","youdao","tencent","volcengine"};
typedef struct {
    int64_t id;
    int type;
    char *key,*text,*cfg,*result;
    const char *source,*target;
} translation;

static const char *language(const char *tag,int type) {
    static const char *names[][8]={
        {"zh-Hans","ZH-HANS","zh-CN","zh-Hans","zh","zh-CHS","zh","zh"},
        {"zh-Hant","ZH-HANT","zh-TW","zh-Hant","cht","zh-CHT","zh-TW","zh-Hant"},
        {"en","EN-US","en","en","en","en","en","en"},
        {"ja","JA","ja","ja","jp","ja","ja","ja"},
        {"ko","KO","ko","ko","kor","ko","ko","ko"},
        {"es","ES","es","es","spa","es","es","es"},
        {"fr","FR","fr","fr","fra","fr","fr","fr"},
        {"de","DE","de","de","de","de","de","de"},
        {"ru","RU","ru","ru","ru","ru","ru","ru"},
        {"it","IT","it","it","it","it","it","it"},
        {"pt","PT-BR","pt","pt","pt","pt","pt","pt"}
    };
    for (size_t i=0;i<sizeof names/sizeof *names;i++) if (!strcmp(tag,names[i][0])) return names[i][type+1];
    return NULL;
}
static void digest(const char *str,char hex[65]) {
    unsigned char bytes[32];
    yc_sha256_of(str,strlen(str),bytes);
    yc_hex(bytes,32,hex);
}
static char *escape(const char *s) {
    yc_buf out={0};
    const char *hex="0123456789ABCDEF";
    for (const unsigned char *p=(const unsigned char *)s;*p;p++) {
        unsigned char c=*p;
        if ((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') || strchr("-_.~",c))
            yc_buf_append(&out,(const char *)p,1);
        else yc_buf_append(&out,(char[]){'%',hex[c>>4],hex[c&15]},3);
    }
    return yc_buf_take(&out);
}
static char *short_input(const char *s) {
    int count=0;
    for (const unsigned char *p=(const unsigned char *)s;*p;p++) if ((*p&0xc0)!=0x80) count++;
    if (count<=20) return yc_strdup(s);
    int index=0;
    const char *left=s,*right=s;
    for (const char *p=s;*p;p++) if ((*p&0xc0)!=0x80) {
        if (index==10) left=p;
        if (index==count-10) right=p;
        index++;
    }
    return yc_printf("%.*s%d%s",(int)(left-s),s,count,right);
}
static char *form(translation *j,const char *key,const char *secret,const char *stamp) {
    uuid_t uuid;
    uuid_string_t salt;
    uuid_generate_random(uuid); uuid_unparse_lower(uuid,salt);
    bool baidu=j->type==BAIDU;
    char *input=baidu ? yc_strdup(j->text) : short_input(j->text);
    char *plain=yc_printf("%s%s%s%s%s",key,input,salt,baidu ? "" : stamp,secret);
    char sig[65];
    if (baidu) {
        /* 百度旧接口的签名字段固定为 MD5。 */
        unsigned char md[16];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        CC_MD5(plain,(CC_LONG)strlen(plain),md);
#pragma clang diagnostic pop
        yc_hex(md,16,sig);
    } else digest(plain,sig);
    char *q=escape(j->text),*app=escape(key);
    char *body=yc_printf("q=%s&from=%s&to=%s&%s=%s&salt=%s&sign=%s%s%s",q,j->source ? j->source : "auto",j->target,baidu ? "appid" : "appKey",
        app,salt,sig,baidu ? "" : "&signType=v3&curtime=",baidu ? "" : stamp);
    free(q); free(app); free(input); free(plain);
    return body;
}
static char *json(translation *j) {
    yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
    yyjson_mut_val *o=yyjson_mut_obj(d);
    yyjson_mut_doc_set_root(d,o);
    if (j->type==MICROSOFT) {
        yyjson_mut_val *arr=yyjson_mut_arr(d);
        yyjson_mut_arr_append(arr,o);
        yyjson_mut_doc_set_root(d,arr);
        yyjson_mut_obj_add_str(d,o,"Text",j->text);
    } else if (j->type==TENCENT) {
        yyjson_mut_obj_add_str(d,o,"SourceText",j->text);
        yyjson_mut_obj_add_str(d,o,"Source",j->source ? j->source : "auto");
        yyjson_mut_obj_add_str(d,o,"Target",j->target);
        yyjson_mut_obj_add_int(d,o,"ProjectId",0);
    } else {
        const char *field=j->type==DEEPL ? "text" : j->type==GOOGLE ? "q" : "TextList";
        yyjson_mut_arr_add_str(d,yyjson_mut_obj_add_arr(d,o,field),j->text);
        yyjson_mut_obj_add_str(d,o,j->type==DEEPL ? "target_lang" : j->type==GOOGLE ? "target" : "TargetLanguage",j->target);
        if (j->source) {
            if (j->type==DEEPL) yyjson_mut_obj_add_strn(d,o,"source_lang",j->source,strcspn(j->source,"-"));
            else yyjson_mut_obj_add_str(d,o,j->type==GOOGLE ? "source" : "SourceLanguage",j->source);
        }
        if (j->type==GOOGLE) yyjson_mut_obj_add_str(d,o,"format","text");
    }
    char *body=yyjson_mut_write(d,0,NULL);
    yyjson_mut_doc_free(d);
    return body;
}

#define QUERY "Action=TranslateText&Version=2020-06-01"
static int sign_headers(bool tc,char **h,const char *key,const char *secret,const char *region,const char *body,const char *stamp,time_t now) {
    char payload[65],hash[65],sig[65],date[40],day[40];
    digest(body,payload);
    struct tm t;
    gmtime_r(&now,&t);
    strftime(day,sizeof day,tc ? "%Y-%m-%d" : "%Y%m%d",&t);
    strftime(date,sizeof date,"%Y%m%dT%H%M%SZ",&t);
    const char *headers=tc ? "content-type;host;x-tc-action" : "content-type;host;x-content-sha256;x-date";
    const char *algo=tc ? "TC3-HMAC-SHA256" : "HMAC-SHA256";
    char *canonical=tc ? yc_printf("POST\n/\n\ncontent-type:application/json; charset=utf-8\nhost:tmt.tencentcloudapi.com\n"
        "x-tc-action:texttranslate\n\n%s\n%s",headers,payload) :
        yc_printf("POST\n/\n" QUERY "\ncontent-type:application/json\nhost:translate.volcengineapi.com\n"
        "x-content-sha256:%s\nx-date:%s\n\n%s\n%s",payload,date,headers,payload);
    digest(canonical,hash);
    char *scope=tc ? yc_printf("%s/tmt/tc3_request",day) : yc_printf("%s/%s/translate/request",day,region);
    char *request=yc_printf("%s\n%s\n%s\n%s",algo,tc ? stamp : date,scope,hash);
    char *seed=yc_printf("%s%s",tc ? "TC3" : "",secret);
    unsigned char bytes[32];
    yc_hmac_sha256(seed,strlen(seed),day,strlen(day),bytes);
    if (!tc) yc_hmac_sha256(bytes,32,region,strlen(region),bytes);
    const char *service=tc ? "tmt" : "translate",*last=tc ? "tc3_request" : "request";
    yc_hmac_sha256(bytes,32,service,strlen(service),bytes);
    yc_hmac_sha256(bytes,32,last,strlen(last),bytes);
    yc_hmac_sha256(bytes,32,request,strlen(request),bytes);
    yc_hex(bytes,32,sig);
    int n=0;
    h[n++]=yc_printf("Authorization: %s Credential=%s/%s, SignedHeaders=%s, Signature=%s",algo,key,scope,headers,sig);
    if (tc) {
        h[n++]=yc_strdup("X-TC-Action: TextTranslate");
        h[n++]=yc_strdup("X-TC-Version: 2018-03-21");
        h[n++]=yc_printf("X-TC-Timestamp: %s",stamp);
        h[n++]=yc_printf("X-TC-Region: %s",region);
    } else {
        h[n++]=yc_printf("X-Date: %s",date);
        h[n++]=yc_printf("X-Content-Sha256: %s",payload);
    }
    free(canonical); free(scope); free(request); free(seed);
    return n;
}

static char *extract(int type,yyjson_val *o) {
    if (type==TENCENT) return yc_strdup(yc_jstr(yyjson_obj_get(o,"Response"),"TargetText"));
    if (type==GOOGLE) o=yyjson_obj_get(o,"data");
    if (type==MICROSOFT) o=yyjson_arr_get_first(o);
    const char *key=type==BAIDU ? "trans_result" : type==YOUDAO ? "translation" : type==VOLC ? "TranslationList" : "translations";
    const char *field=type==BAIDU ? "dst" : type==GOOGLE ? "translatedText" : type==VOLC ? "Translation" : "text";
    yyjson_val *part;
    size_t i,n;
    yc_buf result={0};
    yyjson_arr_foreach(yyjson_obj_get(o,key),i,n,part) {
        const char *v=type==YOUDAO ? yyjson_get_str(part) : yc_jstr(part,field);
        if (!v) continue;
        if (result.len) yc_buf_puts(&result,"\n");
        yc_buf_puts(&result,v);
    }
    if (result.len) return yc_buf_take(&result);
    yc_buf_free(&result);
    return NULL;
}

static void run(void *u) {
    translation *j=u;
    char *fields[3]={NULL},*start=j->key;
    for (int i=0;i<3 && start;i++) {
        while (*start==' ') start++;
        fields[i]=start;
        char *sep=strchr(start,'|');
        if (sep) *sep++=0;
        char *end=start+strlen(start);
        while (end>start && end[-1]==' ') *--end=0;
        start=sep;
    }
    const char *key=fields[0],*secret=fields[1],*region=fields[2];
    if (!key || !*key || (j->type>=BAIDU && (!secret || !*secret))) return;
    time_t now=time(NULL);
    char stamp[40];
    yc_snprintf(stamp,sizeof stamp,"%lld",(long long)now);
    bool urlencoded=j->type==BAIDU || j->type==YOUDAO;
    char *body=urlencoded ? form(j,key,secret,stamp) : json(j);
    char *h[8]={0},*url=NULL;
    h[0]=yc_strdup(urlencoded ? "Content-Type: application/x-www-form-urlencoded" :
        j->type==TENCENT ? "Content-Type: application/json; charset=utf-8" : "Content-Type: application/json");
    if (j->type==DEEPL) {
        size_t n=strlen(key);
        url=yc_printf("https://api%s.deepl.com/v2/translate",n>=3 && !strcmp(key+n-3,":fx") ? "-free" : "");
        h[1]=yc_printf("Authorization: DeepL-Auth-Key %s",key);
    } else if (j->type==GOOGLE) {
        url=yc_strdup("https://translation.googleapis.com/language/translate/v2");
        h[1]=yc_printf("X-goog-api-key: %s",key);
    } else if (j->type==MICROSOFT) {
        url=yc_printf("https://api.cognitive.microsofttranslator.com/translate?api-version=3.0&to=%s%s%s",j->target,
            j->source ? "&from=" : "",j->source ? j->source : "");
        h[1]=yc_printf("Ocp-Apim-Subscription-Key: %s",key);
        if (secret && *secret) h[2]=yc_printf("Ocp-Apim-Subscription-Region: %s",secret);
    } else if (urlencoded) url=yc_strdup(j->type==BAIDU ? "https://fanyi-api.baidu.com/api/trans/vip/translate" :
        "https://openapi.youdao.com/api");
    else {
        bool tc=j->type==TENCENT;
        url=yc_strdup(tc ? "https://tmt.tencentcloudapi.com/" : "https://translate.volcengineapi.com/?" QUERY);
        if (!region || !*region) region=tc ? "ap-guangzhou" : "cn-north-1";
        sign_headers(tc,h+1,key,secret,region,body,stamp,now);
    }
    char *raw=NULL,*err=NULL;
    size_t n=0;
    int code=yc_curl_req(j->cfg,url,NULL,"POST",(const char *const *)h,body,&raw,&n,&err);
    if (code==200 && raw) {
        yyjson_doc *doc=yyjson_read(raw,n,0);
        j->result=extract(j->type,yyjson_doc_get_root(doc));
        yyjson_doc_free(doc);
    }
    free(url); free(body); free(raw); free(err);
    for (int i=0;h[i];i++) free(h[i]);
}
static void after(void *u,bool ran) {
    translation *j=u;
    bool ok=ran && j->result && *j->result && strlen(j->result)<=(128u<<10);
    yc_tool_reply(j->id,ok ? j->result : NULL,ok ? NULL : YC_T("core-tools-translation"));
    free(j->key); free(j->cfg); free(j->text); free(j->result); free(j);
}
void yc_service_translate(int64_t id,const char *input,const char *source,const char *target) {
    char profile[128];
    const yc_agent *a=yc_setting_str("toolbox.trProfile",profile,sizeof profile) ? yc_agent_find(profile) : NULL;
    if (!a || a->disabled || !a->key || yc_profile_type(a->wire)!=YC_MODEL_TRANSLATION) goto invalid;
    int type=0;
    while (type<7 && strcmp(a->wire+10,types[type])) type++;
    if (type==7 || !language(target,type)) goto invalid;
    char *missing=NULL,*key=yc_agent_expand(a->key,&missing);
    if (!key || !*key || missing || strpbrk(key,"\r\n")) { free(missing); free(key); goto invalid; }
    translation *j=calloc(1,sizeof *j);
    if (!j) abort();
    j->id=id; j->type=type; j->text=yc_strdup(input); j->key=key; j->target=language(target,type);
    j->source=language(source,type);
    j->cfg=yc_printf("%s/curl-%u-tool-tr%lld.cfg",CORE.data_dir,(unsigned)uv_os_getpid(),(long long)id);
    char task[64];
    yc_snprintf(task,sizeof task,"service-tr-%lld",(long long)id);
    yc_sched(&(yc_task_opts){.lane=YC_LANE_NET,.key=task,.seconds=45},run,after,j);
    return;
invalid:
    yc_tool_reply(id,NULL,YC_T("core-tools-translation"));
}
typedef struct {
    int64_t id;
    int status;
    char *input,*source,*target,*result;
} system_translation;

static void system_run(void *u) {
    system_translation *j=u;
    char *exe=yc_self_exe(),*slash=exe ? strrchr(exe,'/') : NULL;
    if (!slash) { free(exe); return; }
    *slash=0;
    char *path=yc_printf("%s/../Helpers/RCodeTranslation",exe);
    free(exe);
    /* 匿名文件没有可访问的路径。原文不进入命令行、环境变量或应用历史。 */
    FILE *in=tmpfile();
    if (in && fputs(j->input,in)>=0 && !fseek(in,0,SEEK_SET)) {
        char fd[48];
        yc_snprintf(fd,sizeof fd,"/dev/fd/%d",fileno(in));
        char *args[]={path,j->source,j->target,NULL};
        j->status=yc_run_stdin(NULL,args,fd,&j->result,128u<<10);
    }
    if (in) fclose(in);
    free(path);
}
static void system_after(void *u,bool ran) {
    system_translation *j=u;
    bool ok=ran && !j->status && j->result && *j->result;
    const char *why=j->status==2 ? YC_T("core-tools-language-pack") :
        j->status==3 ? YC_T("core-tools-language-pair") : j->status==5 ? YC_T("core-tools-language-os") : YC_T("core-tools-language-failed");
    yc_tool_reply(j->id,ok ? j->result : NULL,ok ? NULL : why);
    free(j->input); free(j->source); free(j->target); free(j->result); free(j);
}
void yc_system_translate(int64_t id,const char *input,const char *source,const char *target) {
    system_translation *j=calloc(1,sizeof *j);
    if (!j) abort();
    j->id=id; j->input=yc_strdup(input); j->source=yc_strdup(source); j->target=yc_strdup(target);
    char task[64];
    yc_snprintf(task,sizeof task,"service-tr-%lld",(long long)id);
    yc_sched(&(yc_task_opts){.lane=YC_LANE_IO,.key=task,.seconds=35},system_run,system_after,j);
}
void yc_service_cancel(int64_t id) {
    char task[64];
    yc_snprintf(task,sizeof task,"service-tr-%lld",(long long)id);
    yc_sched_cancel_key(task);
}
#endif
