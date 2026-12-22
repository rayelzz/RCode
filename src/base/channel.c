/* 在窗口、后台和辅助进程读取任何配置前核对目录，测试仍可使用独立临时目录。 */
#include "base/channel.h"
#include "base/util.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef _WIN32
#include <strings.h>
#include <sys/stat.h>

static bool other_profile(const char *path) {
    for (const char *s = path; *s; ) {
        size_t n = strcspn(s, "/");
        if (n == 2 && !strncmp(s, "..", 2)) return true;
        if ((n == 6 && !strncasecmp(s, ".rcode", n)) ||
            (n == 10 && (!strncasecmp(s, ".rcode-dev", n) || !strncasecmp(s, ".rcode-c99", n)))) {
            if (n != sizeof(RCODE_HOME_NAME)-1 || strncasecmp(s, RCODE_HOME_NAME, n)) return true;
        }
        s += n;
        if (*s) s++;
    }
    return false;
}

static bool isolated(const char *path) {
    if (!path || !*path) return true;
    if (*path != '/' || other_profile(path)) return false;
    char *existing = yc_strdup(path), *real = NULL;
    while (*existing && !(real = realpath(existing, NULL))) {
        struct stat st;
        if (!lstat(existing, &st)) break; /* 无法解析的链接 */
        char *slash = strrchr(existing, '/');
        if (!slash || slash == existing) break;
        *slash = 0;
    }
    bool ok = real && !other_profile(real);
    free(real);
    free(existing);
    return ok;
}
#endif

bool yc_channel_init(void) {
    /* 只兼容旧启动脚本的已知选项，不从旧环境导入数据目录、凭据或服务身份。 */
    static const char *const options[] = {
        "WORKTREES_DIR", "NO_TRAY", "LINK", "LANG", "DARK", "WINDOW", "NO_ENV_CACHE",
        "PROBE", "UPDATE", "UPDATE_NO_APPLY", "SYSTEM_FONTS", "CJK_FONT", "CJK_FACE"
    };
    for (size_t i = 0; i < sizeof options / sizeof *options; i++) {
        char old[48], key[48];
        yc_snprintf(old, sizeof old, "YCODE_%s", options[i]);
        yc_snprintf(key, sizeof key, "RCODE_%s", options[i]);
        const char *value = getenv(old);
        if (!value || getenv(key)) continue;
#ifdef _WIN32
        if (_putenv_s(key, value)) return false;
#else
        if (setenv(key, value, 0)) return false;
#endif
    }
#ifndef _WIN32
    char *dir = yc_data_dir();
    char *tmp = yc_printf("%s/tmp", dir);
    bool ok = isolated(dir) && isolated(tmp) && isolated(getenv("RCODE_LOCAL_DATA")) &&
              isolated(getenv("RCODE_WORKTREES_DIR"));
    const char *const paths[] = {"state.sqlite","visuals","run","remote","remote.key","remote.sqlite","toolbox","toolbox/data","update","usage.db","core.log"};
    for (size_t i = 0; ok && i < sizeof paths / sizeof *paths; i++) {
        char *path = yc_printf("%s/%s",dir,paths[i]);
        ok = isolated(path);
        free(path);
    }
    if (ok) {
        yc_mkdirs(dir);
        ok = yc_mkdirs(tmp) && !setenv("TMPDIR", tmp, 1);
    }
    free(dir);
    free(tmp);
    if (!ok) {
        fprintf(stderr, RCODE_APP_NAME " 无法使用指定的数据目录，请核对版本及目录权限。\n");
        return false;
    }
#else
    char *dir = yc_data_dir();
    bool ok = *dir && yc_windows_channel_path(dir) &&
              yc_windows_channel_path(getenv("RCODE_LOCAL_DATA")) &&
              yc_windows_channel_path(getenv("RCODE_WORKTREES_DIR"));
    const char *const paths[] = {
        "state.sqlite", "state.sqlite-wal", "state.sqlite-shm", "visuals", "run",
        "run/core.lock", "run/core.pid", "run/core.token", "remote", "remote.key",
        "remote.sqlite", "remote.sqlite-wal", "remote.sqlite-shm", "toolbox",
        "update", "usage.db", "usage.db-wal", "usage.db-shm", "core.log", "tmp"
    };
    for (size_t i = 0; ok && i < sizeof paths / sizeof *paths; i++) {
        char *path = yc_printf("%s/%s",dir,paths[i]);
        ok = yc_windows_channel_path(path);
        free(path);
    }
    free(dir);
    if (!ok || !yc_windows_product_running()) {
        fputs(RCODE_APP_NAME " cannot open this data folder or is being installed.\n", stderr);
        return false;
    }
#endif
    return true;
}
