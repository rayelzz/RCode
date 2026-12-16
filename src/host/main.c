/* 和桌面共用数据目录、单写者锁以及 Agent 生命周期。 */
#include "proto/link.h"
#include "os/html_preview.h"
#include "base/channel.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

int main(int argc, char **argv) {
#if defined(__APPLE__) || defined(__linux__)
    if ((argc == 4 || argc == 5) && !strcmp(argv[1], "--html-preview"))
        return yc_html_preview(atoi(argv[2]), argv[3], argc == 5 ? argv[4] : NULL);
#endif
    if (argc == 2 && !strcmp(argv[1], "--version")) {
        puts("rcode-host " YCODE_VERSION_TEXT);
        return 0;
    }
    if (argc != 2 || (strcmp(argv[1], "serve") && strcmp(argv[1], "--core"))) {
        fprintf(stderr, "用法  rcode-host serve | --version\n");
        return 2;
    }
    umask(0077);
    return yc_channel_init() ? yc_core_serve() : 2;
}
