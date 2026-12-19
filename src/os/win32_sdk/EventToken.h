/* Windows SDK spells this header EventToken.h. The same WinRT ABI declaration
 * is shipped by MinGW-w64 as eventtoken.h on case-sensitive cross hosts. */
#ifndef RCODE_MINGW_EVENTTOKEN_H
#define RCODE_MINGW_EVENTTOKEN_H
/* 在大小写不敏感的文件系统上跳过当前目录，避免再次包含自身。 */
#include_next <eventtoken.h>
#endif
