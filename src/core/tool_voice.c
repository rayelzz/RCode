/* 本机语音使用已有离线识别器的命令行入口。一次识别独立运行，失败不影响工作台。 */
#ifdef __APPLE__
#include "core/tool_voice.h"
#include "base/util.h"
#include "base/sha256.h"
#include "os/proc.h"
#include "os/daemon.h"
#include "os/trash.h"
#include <yyjson.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <copyfile.h>
#include <removefile.h>

#define RUNTIME "sherpa-onnx-v1.12.35-osx-universal2-shared-no-tts"
#ifdef __arm64__
#define ARCHIVE "sherpa-onnx-v1.12.35-osx-arm64-shared-no-tts"
#define DIGEST "282442c711bb93364584f22f157f46da36ccbc0e82e53ba39533a8133d80bcff"
#else
#define ARCHIVE "sherpa-onnx-v1.12.35-osx-x64-shared-no-tts"
#define DIGEST "8a965997fa2753af4a72f92f39ff1678b8b316f1c29febf3ad8cef0b51d31a8d"
#endif
#define ENGINE "bin/sherpa-onnx-offline"
#define ONNX "lib/libonnxruntime.1.23.2.dylib"
#define CAPI "lib/libsherpa-onnx-c-api.dylib"
typedef struct { const char *key,*name,*dir,*weights; } model_spec;
static const model_spec models[]={
    {"senseVoiceSmall","sensevoice-small","sensevoice-small","sherpa-onnx-sense-voice-zh-en-ja-ko-yue-2024-07-17"},
    {"funASR","paraformer-zh-small","paraformer-zh-small","sherpa-onnx-paraformer-zh-small-2024-03-09"},
    {"qwen3ASR","mlx-community/Qwen3-ASR-0.6B-bf16","mlx-community--Qwen3-ASR-0.6B-bf16","sherpa-onnx-qwen3-asr-0.6B-int8-2026-03-25"},
    {"whisperLocal","whisperkit-medium","whisperkit-medium","medium"},
    {"whisperLocalLarge","whisperkit-large-v3","whisperkit-large-v3","large-v3"}
};
typedef struct { const char *name; int64_t size; const char *digest; } whisper_file;
#include "core/tool_whisper.inc"
static const char *simple[]={"model.int8.onnx","tokens.txt",NULL};
static const char *qwen[]={"conv_frontend.onnx","encoder.int8.onnx","decoder.int8.onnx","tokenizer/merges.txt",
    "tokenizer/tokenizer_config.json","tokenizer/vocab.json",NULL};

static const model_spec *spec(const char *key) {
    for (size_t i=0;i<sizeof models/sizeof *models;i++) if (!strcmp(key,models[i].key)) return &models[i];
    return NULL;
}
static bool check(const char *path,const char *expected) {
    FILE *file=fopen(path,"rb");
    if (!file) return false;
    yc_sha256 sha;
    yc_sha256_init(&sha);
    unsigned char data[65536],digest[32];
    size_t n;
    while ((n=fread(data,1,sizeof data,file))!=0) {
        if (yc_cancel_is_set(yc_run_limits_now().cancel)) { fclose(file); return false; }
        yc_sha256_add(&sha,data,n);
    }
    bool ok=feof(file)!=0;
    fclose(file);
    yc_sha256_done(&sha,digest);
    char hex[65];
    yc_hex(digest,sizeof digest,hex);
    return ok && !strcmp(hex,expected);
}
static bool present(const char *dir,const char *file) {
    char *path=yc_printf("%s/%s",dir,file);
    struct stat s;
    bool ok=!lstat(path,&s) && S_ISREG(s.st_mode) && s.st_size>(strstr(file,".onnx") ? 1000000 : 0);
    free(path);
    return ok;
}
static bool weights(const model_spec *model,const char *dir) {
    const char **names=model==models+2 ? qwen : simple;
    for (int i=0;names[i];i++) if (!present(dir,names[i])) return false;
    return true;
}
static bool runtime_ready(const char *dir) {
    return present(dir,ENGINE) && present(dir,ONNX) && present(dir,CAPI);
}
static bool download(const char *url,const char *path) {
    char *args[]={"/usr/bin/curl","-q","--proto","=https","--fail","--silent","--location","--connect-timeout","12",
        "--max-time","850","--retry","1","--output",(char *)path,(char *)url,NULL};
    return !yc_run(NULL,args,NULL,NULL,0);
}
/* 下载、导入和检测使用同一份目录清单。旧版准备好的目录可直接离线复用。 */
static bool whisper_files(const model_spec *model,const char *root,const char *from,bool prepare) {
    const whisper_file *list=model==models+3 ? medium_files : large_files;
    for (const whisper_file *f=list;f->name;f++) {
        bool token=!strncmp(f->name,"tokenizer",9);
        char *repo=token ? yc_printf("openai/whisper-%s",model->weights) : yc_strdup("argmaxinc/whisperkit-coreml");
        char *file=token ? yc_strdup(f->name) : yc_printf("openai_whisper-%s/%s",model->weights,f->name);
        char *path=yc_printf("%s/models/%s/%s",root,repo,file);
        bool ok=true;
        if (prepare) {
            char *slash=strrchr(path,'/');
            *slash=0;
            ok=yc_mkdirs(path);
            *slash='/';
            if (ok && from) {
                char *src=yc_printf("%s/models/%s/%s",from,repo,file);
                ok=!copyfile(src,path,NULL,COPYFILE_DATA|COPYFILE_EXCL|COPYFILE_NOFOLLOW_SRC|COPYFILE_CLONE);
                free(src);
            } else if (ok) {
                const char *rev=token ? (model==models+3 ? MEDIUM_TOKENIZER_REV : LARGE_TOKENIZER_REV) : WHISPER_REV;
                char *url=yc_printf("https://huggingface.co/%s/resolve/%s/%s?download=true",repo,rev,file);
                ok=download(url,path);
                free(url);
            }
        }
        struct stat st;
        ok=ok && !lstat(path,&st) && S_ISREG(st.st_mode) && st.st_size==f->size && (!prepare || check(path,f->digest));
        free(repo); free(file); free(path);
        if (!ok) return false;
    }
    return true;
}
static bool install_runtime(const char *base,const char *final) {
    if (runtime_ready(final)) return true;
    if (yc_file_exists(final) || !yc_mkdirs(base)) return false;
    char *tmp=yc_printf("%s/.engine-XXXXXX",base);
    if (!mkdtemp(tmp)) { free(tmp); return false; }
    char *archive=yc_printf("%s/engine.tar.bz2",tmp);
    char *source=yc_printf("%s/%s",tmp,ARCHIVE),*link=yc_printf("%s/lib/libonnxruntime.dylib",source);
    char *args[]={"/usr/bin/tar","-xf",archive,"-C",tmp,ARCHIVE "/" ENGINE,ARCHIVE "/" ONNX,ARCHIVE "/" CAPI,NULL};
    bool ok=download("https://github.com/k2-fsa/sherpa-onnx/releases/download/v1.12.35/" ARCHIVE ".tar.bz2",archive) &&
        check(archive,DIGEST) && !yc_run(tmp,args,NULL,NULL,0) && runtime_ready(source) &&
        !symlink("libonnxruntime.1.23.2.dylib",link) && !renamex_np(source,final,RENAME_EXCL);
    removefile(tmp,NULL,REMOVEFILE_RECURSIVE);
    free(source); free(link); free(archive); free(tmp);
    return ok;
}
static bool fetch(const model_spec *model,const char *folder,const char *output) {
    const char **names=model==models+2 ? qwen : simple;
    if (folder && (!yc_path_absolute(folder) || !weights(model,folder))) return false;
    for (int i=0;names[i];i++) {
        char *dest=yc_printf("%s/%s",output,names[i]);
        bool ok;
        if (folder) {
            char *src=yc_printf("%s/%s",folder,names[i]);
            ok=!copyfile(src,dest,NULL,COPYFILE_DATA|COPYFILE_EXCL|COPYFILE_NOFOLLOW_SRC);
            free(src);
        } else {
            char *url;
            if (names==qwen) url=i<3 ?
                yc_printf("https://modelscope.cn/models/zengshuishui/Qwen3-ASR-onnx/resolve/master/model_0.6B/%s",names[i]) :
                yc_printf("https://modelscope.cn/models/Qwen/Qwen3-ASR-0.6B/resolve/master/%s",names[i]+10);
            else url=yc_printf("https://huggingface.co/csukuangfj/%s/resolve/main/%s",model->weights,names[i]);
            ok=download(url,dest);
            free(url);
            if (ok && model==models+1)
                ok=check(dest,i ? "4b2d964e18b9cf139b473003b6698fb2ed9a2a5ec55b93daa677b28f578897aa" :
                    "3ef6c19369b912f7caf3cef8e545c5ccd1a33d9d7ec792a46668dc41c4b229ec");
        }
        free(dest);
        if (!ok) return false;
    }
    return weights(model,output);
}

bool yc_voice_ready(const char *root,const char *key) {
    const model_spec *m=spec(key);
    if (!m) return false;
    if (m>=models+3) {
        char *folder=yc_printf("%s/toolbox/data/LocalModels/%s/%s",root,key,m->dir);
        bool ok=whisper_files(m,folder,NULL,false);
        free(folder); return ok;
    }
    char *run=yc_printf("%s/toolbox/data/LocalRuntimes/%s",root,RUNTIME);
    char *dir=yc_printf("%s/toolbox/data/LocalModels/%s/%s/%s",root,key,m->dir,m->weights);
    bool ok=runtime_ready(run) && weights(m,dir);
    free(run); free(dir);
    return ok;
}

bool yc_voice_prepare(const char *root,const char *key,const char *folder) {
    const model_spec *m=spec(key);
    if (!m) return false;
    if (folder && !yc_path_absolute(folder)) return false;
    if (yc_voice_ready(root,key)) return !folder;
    char *base=yc_printf("%s/toolbox/data/LocalModels",root);
    char *dest=yc_printf("%s/%s",base,key),*tmp=yc_printf("%s/.import-XXXXXX",base);
    char *runs=yc_printf("%s/toolbox/data/LocalRuntimes",root),*run=yc_printf("%s/%s",runs,RUNTIME);
    char *path=yc_printf("%s/%s",dest,m->dir),*existing=yc_printf("%s/%s",path,m->weights);
    bool ok=false;
    if (yc_file_exists(dest)) {
        if (m<models+3 && !folder && weights(m,existing)) ok=install_runtime(runs,run);
        goto done;
    }
    if (!yc_mkdirs(base) || !mkdtemp(tmp)) goto done;
    char *dir=yc_printf("%s/%s/%s",tmp,m->dir,m->weights);
    char *sub=yc_printf("%s/tokenizer",dir),*link=yc_printf("%s/%s/%s",tmp,m->dir,RUNTIME);
    char *record=yc_printf("%s/prepared.json",tmp);
    if (m>=models+3) {
        char *folderPath=yc_printf("%s/%s",tmp,m->dir);
        ok=whisper_files(m,folderPath,folder,true);
        free(folderPath);
    } else ok=yc_mkdirs(m==models+2 ? sub : dir) && fetch(m,folder,dir) && install_runtime(runs,run) && !symlink(run,link);
    if (ok) {
        yyjson_mut_doc *d=yyjson_mut_doc_new(NULL);
        yyjson_mut_val *o=yyjson_mut_obj(d);
        yyjson_mut_doc_set_root(d,o);
        yyjson_mut_obj_add_str(d,o,"model",key);
        yyjson_mut_obj_add_str(d,o,"modelIdentifier",m->name);
        yyjson_mut_obj_add_str(d,o,"storagePath",path);
        if (m<models+3) yyjson_mut_obj_add_str(d,o,"runtimePath",run);
        yyjson_mut_obj_add_str(d,o,"source",folder ? "local" : m==models+2 ? "modelScope" : "huggingFace");
        yyjson_mut_obj_add_real(d,o,"preparedAt",yc_now()-978307200.0);
        char *json=yyjson_mut_write(d,0,NULL);
        ok=json && yc_write_atomic(record,json,strlen(json)) && !yc_cancel_is_set(yc_run_limits_now().cancel) &&
            !renamex_np(tmp,dest,RENAME_EXCL);
        yyjson_mut_doc_free(d); free(json);
    }
    if (!ok) removefile(tmp,NULL,REMOVEFILE_RECURSIVE);
    free(dir); free(sub); free(record); free(link);
done:
    free(base); free(dest); free(tmp); free(path); free(existing); free(runs); free(run);
    return ok;
}

bool yc_voice_remove(const char *root,const char *key) {
    if (!spec(key)) return false;
    char *dir=yc_printf("%s/toolbox/data/LocalModels/%s",root,key),why[512];
    bool ok=!yc_trash(dir,why,sizeof why);
    free(dir);
    return ok;
}

char *yc_voice_decode(const char *root,const char *key,const char *wave) {
    const model_spec *m=spec(key);
    if (!m || !wave || !yc_voice_ready(root,key)) return NULL;
    if (m>=models+3) {
        char *exe=yc_self_exe(),*result=NULL;
        char *folder=yc_printf("%s/toolbox/data/LocalModels/%s/%s",root,key,m->dir);
        char *args[]={exe,"--tool-whisper",folder,(char *)m->weights,(char *)wave,NULL};
        if (!exe || yc_run(NULL,args,NULL,&result,128u<<10)) { free(result); result=NULL; }
        free(folder); free(exe);
        return result;
    }
    char *run=yc_printf("%s/toolbox/data/LocalRuntimes/" RUNTIME "/" ENGINE,root);
    char *dir=yc_printf("%s/toolbox/data/LocalModels/%s/%s/%s",root,key,m->dir,m->weights);
    char *args[16]={run,"--print-args=false","--num-threads=3","--provider=cpu"};
    int n=4;
    if (m==models+2) {
        args[n++]=yc_printf("--qwen3-asr-conv-frontend=%s/conv_frontend.onnx",dir);
        args[n++]=yc_printf("--qwen3-asr-encoder=%s/encoder.int8.onnx",dir);
        args[n++]=yc_printf("--qwen3-asr-decoder=%s/decoder.int8.onnx",dir);
        args[n++]=yc_printf("--qwen3-asr-tokenizer=%s/tokenizer",dir);
        args[n++]=yc_strdup("--qwen3-asr-max-total-len=1500");
        args[n++]=yc_strdup("--qwen3-asr-max-new-tokens=512");
        args[n++]=yc_strdup("--qwen3-asr-temperature=0");
    } else {
        args[n++]=yc_printf("--tokens=%s/tokens.txt",dir);
        args[n++]=yc_printf(m==models ? "--sense-voice-model=%s/model.int8.onnx" : "--paraformer=%s/model.int8.onnx",dir);
        if (m==models) {
            args[n++]=yc_strdup("--sense-voice-language=auto");
            args[n++]=yc_strdup("--sense-voice-use-itn=true");
        }
    }
    args[n]=(char *)wave;
    char *out=NULL,*text=NULL;
    if (!yc_run(dir,args,NULL,&out,4u<<20) && out) {
        yyjson_doc *doc=yyjson_read(out,strlen(out),0);
        const char *value=yyjson_get_str(yyjson_obj_get(yyjson_doc_get_root(doc),"text"));
        if (value && *value && strlen(value)<=(128u<<10)) text=yc_strdup(value);
        yyjson_doc_free(doc);
    }
    free(out); free(dir); free(run);
    for (int i=4;i<n;i++) free(args[i]);
    return text;
}
#endif
