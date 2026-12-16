#ifndef RCODE_TOOL_ARCHIVE_H
#define RCODE_TOOL_ARCHIVE_H
#include <sqlite3.h>
#include <stdbool.h>
int yc_import_notes(sqlite3 *db,const char *paths,int *skipped);
char *yc_export_notes(sqlite3 *db,const char *path,const char *format);
#endif
