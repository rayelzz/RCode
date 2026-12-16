/* 单次识别子进程。直接读取旧版已编译的三个 Core ML 模型，不加载 Swift 工具箱。 */
#import <Foundation/Foundation.h>
#import <CoreML/CoreML.h>
#import <AVFoundation/AVFoundation.h>
#include "os/tools.h"

static MLModel *loadModel(NSURL *folder,NSString *name,MLModelConfiguration *cfg) {
    NSURL *url=[folder URLByAppendingPathComponent:[name stringByAppendingPathExtension:@"mlmodelc"]];
    return [MLModel modelWithContentsOfURL:url configuration:cfg error:NULL];
}
static MLMultiArray *input(MLModel *model,NSString *key) {
    MLMultiArrayConstraint *type=model.modelDescription.inputDescriptionsByName[key].multiArrayConstraint;
    if (!type || (type.dataType!=MLMultiArrayDataTypeFloat16 && type.dataType!=MLMultiArrayDataTypeInt32)) return nil;
    MLMultiArray *data=[[MLMultiArray alloc] initWithShape:type.shape dataType:type.dataType error:NULL];
    if (data) memset(data.dataPointer,0,data.count*(type.dataType==MLMultiArrayDataTypeInt32 ? 4 : 2));
    return data;
}
static id<MLFeatureProvider> predict(MLModel *model,NSDictionary *fields) {
    MLDictionaryFeatureProvider *provider=[[MLDictionaryFeatureProvider alloc] initWithDictionary:fields error:NULL];
    return provider ? [model predictionFromFeatures:provider error:NULL] : nil;
}
static MLMultiArray *output(id<MLFeatureProvider> values,NSString *key) {
    return [values featureValueForName:key].multiArrayValue;
}
/* Whisper 的词片映射回字节后再整体解 UTF-8，中文字符可能横跨多个词片。 */
static NSArray<NSData *> *tokens(NSURL *url) {
    NSData *data=[NSData dataWithContentsOfURL:url];
    NSDictionary *json=data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:NULL] : nil;
    NSDictionary *vocab=json[@"model"][@"vocab"];
    /* 部分分词表把结束符 50257 只放在特殊词片里。实际参与拼接的是前 50257 个词片。 */
    if (![vocab isKindOfClass:NSDictionary.class] || (vocab.count!=50257 && vocab.count!=50258)) return nil;
    unsigned char bytes[512]={0};
    int extra=256;
    for (int i=0;i<256;i++) {
        bool raw=(i>=33 && i<=126) || (i>=161 && i<=172) || i>=174;
        bytes[raw ? i : extra++]=(unsigned char)i;
    }
    NSMutableArray *lookup=[NSMutableArray arrayWithCapacity:vocab.count];
    for (int i=0;i<50257;i++) [lookup addObject:NSData.data];
    for (NSString *token in vocab) {
        NSUInteger index=[vocab[token] unsignedIntegerValue];
        if (index==50257) continue;
        if (index>=lookup.count) return nil;
        NSMutableData *piece=[NSMutableData dataWithLength:token.length];
        for (NSUInteger i=0;i<token.length;i++) {
            unichar value=[token characterAtIndex:i];
            if (value>=512) return nil;
            ((unsigned char *)piece.mutableBytes)[i]=bytes[value];
        }
        lookup[index]=piece;
    }
    return lookup;
}
static bool update(MLMultiArray *cache,MLMultiArray *slice,int step) {
    if (!slice || slice.dataType!=MLMultiArrayDataTypeFloat16 || cache.dataType!=slice.dataType ||
        slice.shape.count!=4 || cache.shape.count!=4 || slice.count!=cache.shape[1].intValue ||
        step>=cache.shape[3].intValue) return false;
    int stride=cache.strides[1].intValue,row=slice.strides[1].intValue;
    uint16_t *to=(uint16_t *)cache.dataPointer+step*cache.strides[3].intValue;
    const uint16_t *from=slice.dataPointer;
    for (int i=0;i<slice.count;i++) to[i*stride]=from[i*row];
    return true;
}
static int best(MLMultiArray *logits,int start,int end) {
    if (logits.dataType!=MLMultiArrayDataTypeFloat16 || logits.count<end) return -1;
    const _Float16 *p=logits.dataPointer;
    int stride=logits.strides.lastObject.intValue;
    float max=-INFINITY;
    int index=-1;
    for (int i=start;i<end;i++) if (p[i*stride]>max) { max=p[i*stride]; index=i; }
    return index;
}
static NSString *decode(MLModel *decoder,MLMultiArray *features,NSArray<NSData *> *pieces) {
    MLMultiArray *ids=input(decoder,@"input_ids"),*length=input(decoder,@"cache_length");
    MLMultiArray *keys=input(decoder,@"key_cache"),*values=input(decoder,@"value_cache");
    MLMultiArray *mask=input(decoder,@"kv_cache_update_mask"),*padding=input(decoder,@"decoder_key_padding_mask");
    if (!features || !ids || !length || !keys || !values || mask.count!=448 || padding.count!=448) return nil;
    for (int i=0;i<448;i++) padding[i]=@(-10000);
    NSDictionary *fields=@{@"input_ids":ids,@"cache_length":length,@"key_cache":keys,@"value_cache":values,
        @"kv_cache_update_mask":mask,@"decoder_key_padding_mask":padding,@"encoder_output_embeds":features};
    NSMutableData *text=[NSMutableData data];
    int token=50258;
    for (int i=0;i<448;i++) @autoreleasepool {
        ids[0]=@(token); length[0]=@(i); padding[i]=@0;
        if (i) mask[i-1]=@0;
        mask[i]=@1;
        id<MLFeatureProvider> prediction=predict(decoder,fields);
        MLMultiArray *logits=output(prediction,@"logits");
        if (logits.count!=51865 && logits.count!=51866) return nil;
        int shift=logits.count==51866;
        /* 先识别语言，再指定原语转写和不输出时间戳。Large v3 增加了一种语言。 */
        if (i==0) token=best(logits,50259,50358+shift);
        else if (i==1) token=50359+shift;
        else if (i==2) token=50363+shift;
        else {
            token=best(logits,0,50258);
            if (token==50257) break;
            if (token<0) return nil;
            [text appendData:pieces[token]];
        }
        if (token<0 || !update(keys,output(prediction,@"key_cache_updates"),i) ||
            !update(values,output(prediction,@"value_cache_updates"),i)) return nil;
    }
    return [[NSString alloc] initWithData:text encoding:NSUTF8StringEncoding];
}
char *yc_tools_whisper(const char *root,const char *variant,const char *file) {
    @autoreleasepool {
        NSString *name=[NSString stringWithUTF8String:variant];
        if (![@[@"medium",@"large-v3"] containsObject:name]) return NULL;
        NSURL *base=[NSURL fileURLWithPath:[NSString stringWithUTF8String:root]];
        NSURL *folder=[base URLByAppendingPathComponent:[@"models/argmaxinc/whisperkit-coreml/openai_whisper-" stringByAppendingString:name]];
        NSURL *tokenizer=[base URLByAppendingPathComponent:[NSString stringWithFormat:@"models/openai/whisper-%@/tokenizer.json",name]];
        NSURL *wave=[NSURL fileURLWithPath:[NSString stringWithUTF8String:file]];
        AVAudioFile *audio=[[AVAudioFile alloc] initForReading:wave error:NULL];
        if (!audio || audio.processingFormat.sampleRate!=16000 || audio.processingFormat.channelCount!=1 || !audio.length) return NULL;
        NSArray *pieces=tokens(tokenizer);
        if (!pieces) return NULL;
        MLModelConfiguration *cfg=[MLModelConfiguration new];
        cfg.computeUnits=MLComputeUnitsCPUAndGPU;
        MLModel *mel=loadModel(folder,@"MelSpectrogram",cfg);
        MLModel *encoder=loadModel(folder,@"AudioEncoder",cfg);
        MLModel *decoder=loadModel(folder,@"TextDecoder",cfg);
        if (!mel || !encoder || !decoder) return NULL;
        NSMutableString *result=[NSMutableString string];
        while (audio.framePosition<audio.length) @autoreleasepool {
            AVAudioPCMBuffer *samples=[[AVAudioPCMBuffer alloc] initWithPCMFormat:audio.processingFormat frameCapacity:480000];
            if (![audio readIntoBuffer:samples error:NULL] || !samples.frameLength || !samples.floatChannelData) return NULL;
            float *src=samples.floatChannelData[0];
            int count=(int)samples.frameLength;
            /* 超过 30 秒时在最后五秒中找一段低音量间隙断开。 */
            if (audio.framePosition<audio.length && count==480000) {
                double quiet=INFINITY;
                for (int i=400000;i<=479200;i+=800) {
                    double power=0;
                    for (int k=i;k<i+800;k++) power+=src[k]*src[k];
                    if (power<=quiet) { quiet=power; count=i+400; }
                }
                audio.framePosition-=480000-count;
            }
            MLMultiArray *pcm=input(mel,@"audio");
            if (pcm.count!=480000 || pcm.dataType!=MLMultiArrayDataTypeFloat16) return NULL;
            _Float16 *dst=pcm.dataPointer;
            float peak=0;
            for (int i=0;i<count;i++) { dst[i]=src[i]; peak=fmaxf(peak,fabsf(src[i])); }
            if (peak<.002f) continue;
            MLMultiArray *spectrogram=output(predict(mel,@{@"audio":pcm}),@"melspectrogram_features");
            if (!spectrogram) return NULL;
            MLMultiArray *features=output(predict(encoder,@{@"melspectrogram_features":spectrogram}),@"encoder_output_embeds");
            NSString *line=decode(decoder,features,pieces);
            if (!line) return NULL;
            [result appendString:line];
        }
        NSString *text=[result stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
        return text.length && [text lengthOfBytesUsingEncoding:NSUTF8StringEncoding]<=128u*1024 ? strdup(text.UTF8String) : NULL;
    }
}
