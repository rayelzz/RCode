/* The interface in another language, from a plugin's file (core/plugin/): messages by their ids, those it has not shown in
 * the built-in language it is based on. Pure and strict (fuzz_langpack): a message that would not show right (a variable the
 * interface does not give it, a placeable not closed) is left out and counted, the others are used.
 *
 *   {"tag": "ja-JP", "name": "日本語", "base": "en-US", "plural": "other",
 *    "messages": {"common-cancel": "キャンセル", "files-count": "{ $n } 個のファイル"}}
 *
 * A message is written as in the interface's own files (src/ui/lang/locales/en-US, which has every id): { $name } a variable,
 * { $n -> [one] .. *[other] .. } a choice. plural, which numbers are which: "other" (one form), "one" (1; the default),
 * "zero-one" (0 and 1), "slavic" (one, few, many). */
#ifndef YC_TR_PACK_H
#define YC_TR_PACK_H

#include <stdbool.h>
#include <stddef.h>

#define YC_TR_PACK_MAX (512u << 10)      /* a larger file is not read */
#define YC_TR_PACK_MESSAGE 2048          /* a message's text; a longer one is left out */

typedef struct yc_tr_pack yc_tr_pack;

/* NULL: not a language file. used: messages taken; bad: messages left out (a variable, a brace), unknown: ids there are none of */
yc_tr_pack *yc_tr_pack_parse(const char *json, size_t n, int *used, int *bad, int *unknown);
void yc_tr_pack_free(yc_tr_pack *p);
const char *yc_tr_pack_tag(const yc_tr_pack *p);
int yc_tr_pack_base(const yc_tr_pack *p);                       /* YC_TR_* */
const char *yc_tr_pack_text(const yc_tr_pack *p, int id);       /* its pattern (tr.c's), NULL none */
const char *yc_tr_pack_plural(const yc_tr_pack *p, long long n);   /* "one", "few", "many", "other" */

void yc_tr_use(const yc_tr_pack *p);     /* tr.c: over the language in use; NULL none. p stays the caller's, while used */

#endif
