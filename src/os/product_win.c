/* Windows DEV product guards. The workbench and NSIS use the same per-user,
 * per-product startup gate: shared for running work; exclusive for maintenance. */
#ifdef _WIN32
#include "base/channel.h"
#include "os/win32.h"
#include <shlobj.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define WIDE_I(s) L##s
#define WIDE(s) WIDE_I(s)
#define PATH_CAP 32768

static bool equal_part(const wchar_t *s, int n, const wchar_t *word) {
    return (size_t)n == wcslen(word) && CompareStringOrdinal(s, n, word, n, TRUE) == CSTR_EQUAL;
}

static bool safe_parts(const wchar_t *p) {
    for (; *p; ) {
        while (*p == L'\\' || *p == L'/') ++p;
        if (!*p) break;
        int n = (int)wcscspn(p, L"\\/");
        if (p[n-1] == L'.' || p[n-1] == L' ' || wcspbrk(p, L":*?")) return false;
        if ((equal_part(p,n,L".rcode") || equal_part(p,n,L".rcode-dev") || equal_part(p,n,L".rcode-c99")) &&
            !equal_part(p,n,WIDE(RCODE_HOME_NAME))) return false;
        p += n;
    }
    return true;
}

static bool has_drive(const wchar_t *p) {
    return p && ((p[0] >= L'A' && p[0] <= L'Z') || (p[0] >= L'a' && p[0] <= L'z')) &&
        p[1] == L':' && (p[2] == L'\\' || p[2] == L'/');
}

bool yc_windows_channel_path(const char *path) {
    if (!path || !*path) return true;
    wchar_t *input = yc_wide(path);
    wchar_t *full = calloc(PATH_CAP, sizeof *full);
    wchar_t *final = calloc(PATH_CAP, sizeof *final);
    bool ok = false;
    if (!full || !final || !has_drive(input) || !safe_parts(input+3)) goto done;
    DWORD n = GetFullPathNameW(input, PATH_CAP, full, NULL);
    if (!n || n >= PATH_CAP || !has_drive(full) || !safe_parts(full+3)) goto done;
    /* Do not follow junctions, symbolic links or other redirections in product
     * paths. Also ask the handle for the normalized long name (8.3 aliases). */
    for (wchar_t *p = full + 3; ; ++p) {
        if (*p && *p != L'\\') continue;
        wchar_t tail = *p;
        *p = 0;
        DWORD a = GetFileAttributesW(full);
        if (a == INVALID_FILE_ATTRIBUTES) {
            DWORD e = GetLastError();
            if (e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND) goto done;
            break; /* the existing parent was validated above */
        }
        if ((a & FILE_ATTRIBUTE_REPARSE_POINT) || (tail && !(a & FILE_ATTRIBUTE_DIRECTORY))) goto done;
        HANDLE h = CreateFileW(full, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (h == INVALID_HANDLE_VALUE) goto done;
        BY_HANDLE_FILE_INFORMATION info;
        bool regular = GetFileInformationByHandle(h, &info) &&
            !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
            ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || info.nNumberOfLinks == 1);
        DWORD m = GetFinalPathNameByHandleW(h, final, PATH_CAP, FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
        CloseHandle(h);
        if (!regular || m < 7 || m >= PATH_CAP || wcsncmp(final, L"\\\\?\\", 4) || !has_drive(final+4) || !safe_parts(final+7)) goto done;
        if (!tail) break;
        *p = tail;
    }
    ok = true;
done:
    free(final);
    free(full);
    free(input);
    return ok;
}

/* 仅当前用户安装的同渠道程序能原地更新，便携包和复制出来的目录不参与。 */
bool yc_windows_installed(void) {
    wchar_t root[MAX_PATH+1], exe[MAX_PATH+100], expected[MAX_PATH+100], marker[MAX_PATH+100];
    DWORD got=GetModuleFileNameW(NULL,exe,ARRAYSIZE(exe));
    if (!got || got>=ARRAYSIZE(exe) ||
        FAILED(SHGetFolderPathW(NULL,CSIDL_LOCAL_APPDATA,NULL,SHGFP_TYPE_CURRENT,root)) ||
        swprintf(expected,ARRAYSIZE(expected),L"%ls\\Programs\\%ls\\%ls.exe",root,WIDE(RCODE_WIN_FOLDER),WIDE(RCODE_WIN_STEM))<0 ||
        swprintf(marker,ARRAYSIZE(marker),L"%ls\\Programs\\%ls\\.rcode-product",root,WIDE(RCODE_WIN_FOLDER))<0 ||
        CompareStringOrdinal(exe,-1,expected,-1,TRUE)!=CSTR_EQUAL) return false;
    char *name=yc_utf8(exe), *tag=yc_utf8(marker);
    bool ok=name && tag && yc_windows_channel_path(name) && yc_windows_channel_path(tag);
    free(name); free(tag);
    if (!ok) return false;
    HANDLE h=CreateFileW(marker,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,NULL);
    if (h==INVALID_HANDLE_VALUE) return false;
    char id[sizeof RCODE_BUNDLE_ID];
    DWORD count=0;
    ok=ReadFile(h,id,sizeof id,&count,NULL) && count==sizeof id-1 && !memcmp(id,RCODE_BUNDLE_ID,count);
    CloseHandle(h);
    return ok;
}

static HANDLE acquire_lease(DWORD flags) {
    wchar_t root[MAX_PATH+1], path[MAX_PATH+80];
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_LOCAL_APPDATA, NULL, SHGFP_TYPE_CURRENT, root))) return NULL;
    if (swprintf(path, sizeof path / sizeof *path, L"%ls\\%ls.maintenance.lock", root, WIDE(RCODE_WIN_STEM)) < 0) return NULL;
    char *utf8 = yc_utf8(path);
    bool valid = utf8 && yc_windows_channel_path(utf8);
    free(utf8);
    if (!valid) return NULL;
    HANDLE h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) return NULL;
    BY_HANDLE_FILE_INFORMATION f;
    OVERLAPPED at = {0};
    if (!GetFileInformationByHandle(h,&f) || (f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        !LockFileEx(h, flags | LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &at)) {
        CloseHandle(h);
        return NULL;
    }
    return h;
}

bool yc_windows_product_running(void) {
    static HANDLE lease;  /* released by the OS even if the process crashes */
    if (!lease) lease = acquire_lease(0);
    return lease != NULL;
}

/* A separate explicit uninstall choice. The root is the system profile, never
 * an environment override or an argument. Preflight the complete tree; during
 * deletion recheck each entry, and do not traverse reparse points. */
static bool profile_entries(wchar_t *path, size_t len, unsigned depth, bool remove_it) {
    if (depth > 64 || len + 4 >= PATH_CAP) return false;
    DWORD attr = GetFileAttributesW(path);
    if (attr == INVALID_FILE_ATTRIBUTES) return false;
    if (attr & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_READONLY)) return false;
    if (!(attr & FILE_ATTRIBUTE_DIRECTORY)) {
        HANDLE file = CreateFileW(path, FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
        if (file == INVALID_HANDLE_VALUE) return false;
        BY_HANDLE_FILE_INFORMATION f;
        bool ok = GetFileInformationByHandle(file, &f) &&
                  !(f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && f.nNumberOfLinks == 1;
        CloseHandle(file);
        return ok && (!remove_it || DeleteFileW(path));
    }
    wcscpy(path + len, L"\\*");
    WIN32_FIND_DATAW entry;
    HANDLE ls = FindFirstFileW(path, &entry);
    path[len] = 0;
    if (ls == INVALID_HANDLE_VALUE) {
        return GetLastError() == ERROR_FILE_NOT_FOUND && (!remove_it || RemoveDirectoryW(path));
    }
    bool ok = true;
    do {
        const wchar_t *name = entry.cFileName;
        if (!wcscmp(name,L".") || !wcscmp(name,L"..")) continue;
        size_t n = wcslen(name);
        if (len + 1 + n >= PATH_CAP) { ok = false; break; }
        path[len] = L'\\';
        wcscpy(path + len + 1, name);
        ok = profile_entries(path,len+1+n,depth+1,remove_it);
        path[len] = 0;
    } while (ok && FindNextFileW(ls,&entry));
    if (ok && GetLastError() != ERROR_NO_MORE_FILES) ok = false;
    FindClose(ls);
    return ok && (!remove_it || RemoveDirectoryW(path));
}

int yc_windows_forget_profile(void) {
#ifdef RCODE_RELEASE
    return 2;
#else
    wchar_t root[MAX_PATH+1];
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_PROFILE, NULL, SHGFP_TYPE_CURRENT, root))) return 2;
    HANDLE lease = acquire_lease(LOCKFILE_EXCLUSIVE_LOCK);
    if (!lease) return 2;
    wchar_t *path = calloc(PATH_CAP,sizeof *path);
    if (!path) { CloseHandle(lease); return 2; }
    int n = swprintf(path,PATH_CAP,L"%ls\\%ls",root,WIDE(RCODE_HOME_NAME));
    char *p = yc_utf8(path);
    bool ok = n > 0 && p && yc_windows_channel_path(p);
    free(p);
    DWORD a = GetFileAttributesW(path);
    if (ok && a == INVALID_FILE_ATTRIBUTES) {
        DWORD e = GetLastError();
        if (e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND) ok = false;
    } else if (ok) {
        ok = (a & FILE_ATTRIBUTE_DIRECTORY) && profile_entries(path,(size_t)n,0,false) &&
             profile_entries(path,(size_t)n,0,true);
    }
    free(path);
    CloseHandle(lease);
    return ok ? 0 : 2;
#endif
}
#endif
