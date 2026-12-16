/* 模拟麦克风每次给出一段音频。第一段返回临时结果后才会发出第二段。 */
#include "core/tool_stream.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

static int phase;
static bool cancel;
static void partial(void *user,const char *text,bool done) {
    yc_speech_stream *stream=user;
    if (phase==0) {
        assert(!done && !strcmp(text,"one"));
        phase++;
        if (cancel) { yc_speech_end(stream,true); return; }
        assert(yc_speech_feed(stream,"\x03\x04",2));
        yc_speech_end(stream,false);
    } else {
        assert(phase==1 && done && !strcmp(text,"one two"));
        phase++;
    }
}

int main(int argc,char **argv) {
    assert(argc==2 && getenv("YCODE_SELFTEST"));
    for (int i=0;i<2;i++) {
        phase=0; cancel=i==1;
        yc_speech_stream *stream=yc_speech_open("fixture-project",cancel ? "Bearer fake" : "AIza-test","chirp_3","cmn-Hans-CN",atoi(argv[1]));
        assert(stream && !yc_speech_feed(stream,"x",1) && yc_speech_feed(stream,"\x01\x02",2));
        bool ok=yc_speech_run(stream,partial,stream);
        assert(ok!=cancel && phase==(cancel ? 1 : 2));
        yc_speech_free(stream);
    }
    puts("双向 gRPC 流、首段临时结果、最终结果、两种鉴权与取消均通过");
}
