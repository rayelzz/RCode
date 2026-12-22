/* Plugins, the parts with no I/O: a description read strictly (core/plugin/plugdef.c), what it can do and when it is asked
 * about again, the marketplace's index, GitHub addresses; a plugin's language (ui/lang/pack.c); the toolbox's
 * own descriptions */
#include "unit.h"
#include "base/util.h"
#include "core/plugin/paneldef.h"
#include "core/plugin/plugdef.h"
#include "ui/lang/pack.h"
#include "ui/lang/tr.h"
#include "ui/tray/tool_menu.h"
#include <stdlib.h>
#include <string.h>

#define HEAD "{\"schema\":1,\"id\":\"acme/one\",\"version\":\"1.2.0\",\"name\":\"One\","

static bool reads(const char *json, const char *platform, const char *want, const char *about) {   /* want NULL: it holds */
    yc_plug p;
    const char *why = NULL;
    char at[80];
    bool ok = yc_plug_parse(json, strlen(json), platform, &p, &why, at);
    yc_plug_free(&p);
    if (!want) return ok;
    return !ok && why && !strcmp(why, want) && !strcmp(at, about);
}
static bool holds(const char *contributes) {
    char *j = yc_printf(HEAD "\"contributes\":%s}", contributes);
    bool ok = reads(j, NULL, NULL, NULL);
    free(j);
    return ok;
}
static bool rights_are(const char *contributes, int scripts, const char *want) {
    char *j = yc_printf(HEAD "\"contributes\":%s}", contributes);
    yc_plug p;
    const char *why = NULL;
    char at[80], *r = NULL;
    bool ok = yc_plug_parse(j, strlen(j), NULL, &p, &why, at);
    if (ok) r = yc_plug_rights(&p, scripts);
    ok = ok && !strcmp(r, want);
    if (!ok) fprintf(stderr, "rights: %s\n", r ? r : why ? why : "?");
    free(r); free(j);
    yc_plug_free(&p);
    return ok;
}
static bool hub(const char *text, const char *want, const char *want_ref, const char *want_sub) {
    char url[300], ref[128], sub[256];
    bool ok = yc_plug_github(text, url, sizeof url, ref, sizeof ref, sub, sizeof sub);
    return want ? ok && !strcmp(url, want) && !strcmp(ref, want_ref) && !strcmp(sub, want_sub) : !ok;
}

static void test_description(void) {
    CHECK(yc_plug_id_ok("acme/one") && yc_plug_id_ok("a-1/b-2-c"));
    CHECK(!yc_plug_id_ok(NULL) && !yc_plug_id_ok("") && !yc_plug_id_ok("one") && !yc_plug_id_ok("/one") && !yc_plug_id_ok("acme/") && !yc_plug_id_ok("a/b/c"));
    CHECK(!yc_plug_id_ok("Acme/one") && !yc_plug_id_ok("acme/-one") && !yc_plug_id_ok("acme/one-") && !yc_plug_id_ok("acme/o--e") && !yc_plug_id_ok("../one") && !yc_plug_id_ok("acme/o.e"));
    CHECK(yc_plug_path_ok("themes/a.json") && yc_plug_path_ok("a") && yc_plug_path_ok("\xe4\xb8\xbb\xe9\xa2\x98/a.json"));
    CHECK(!yc_plug_path_ok("") && !yc_plug_path_ok("/a") && !yc_plug_path_ok("a/") && !yc_plug_path_ok("a//b") && !yc_plug_path_ok("../a") && !yc_plug_path_ok("a/../b") && !yc_plug_path_ok("./a"));
    CHECK(!yc_plug_path_ok(".git/config") && !yc_plug_path_ok("a\\b") && !yc_plug_path_ok("c:/a") && !yc_plug_path_ok("a.") && !yc_plug_path_ok("a /b") && !yc_plug_path_ok("a\nb"));
    CHECK(!yc_plug_path_ok("con") && !yc_plug_path_ok("themes/NUL.json") && !yc_plug_path_ok("com1.txt") && yc_plug_path_ok("console.json") && yc_plug_path_ok("com.json"));

    CHECK(holds("{\"themes\":[\"themes/a.json\"]}"));
    CHECK(reads("{\"schema\":1,\"id\":\"acme/one\",\"version\":\"1.0.0\",\"name\":\"One\",/* a note */\"contributes\":{\"themes\":[\"a.json\"],},}", NULL, NULL, NULL));
    CHECK(reads("[]", NULL, "core-plugin-bad-json", "") && reads("{", NULL, "core-plugin-bad-json", "") && reads("", NULL, "core-plugin-bad-json", ""));
    CHECK(reads("{\"schema\":2}", NULL, "core-plugin-newer", ""));
    CHECK(reads("{\"schema\":1,\"id\":\"one\"}", NULL, "core-plugin-bad-field", "id"));
    CHECK(reads("{\"schema\":1,\"id\":\"a/b\",\"version\":\"1\"}", NULL, "core-plugin-bad-field", "version"));
    CHECK(reads("{\"schema\":1,\"id\":\"a/b\",\"version\":\"1.0.0\",\"contributes\":{\"themes\":[\"a.json\"]}}", NULL, "core-plugin-bad-field", "name"));
    CHECK(reads(HEAD "\"homepage\":\"javascript:alert(1)\",\"contributes\":{\"themes\":[\"a.json\"]}}", NULL, "core-plugin-bad-field", "homepage"));
    CHECK(reads(HEAD "\"platforms\":[\"windows\"],\"contributes\":{\"themes\":[\"a.json\"]}}", "macos", "core-plugin-platform", ""));
    CHECK(reads(HEAD "\"platforms\":[\"windows\"],\"contributes\":{\"themes\":[\"a.json\"]}}", "windows", NULL, NULL));
    CHECK(reads(HEAD "\"contributes\":{}}", NULL, "core-plugin-empty", "") && reads(HEAD "\"contributes\":3}", NULL, "core-plugin-empty", ""));
    CHECK(!holds("{\"themes\":[\"../a.json\"]}") && !holds("{\"themes\":[\"a.txt\"]}") && !holds("{\"themes\":[\"a.json\",\"a.json\"]}") && !holds("{\"themes\":\"a.json\"}") && !holds("{\"skills\":[\"a\\u0000b\"]}"));

    /* only what is known is kept, a text always one a language */
    yc_plug p;
    const char *why, *j = HEAD "\"evil\":{\"x\":1},\"description\":{\"en-US\":\"a\\nb\",\"zh-CN\":\"c\",\"no tag\":\"d\"},\"contributes\":{\"skills\":[\"skills/r\"],\"hooks\":[1]}}";
    char at[80];
    CHECK(yc_plug_parse(j, strlen(j), NULL, &p, &why, at));
    CHECK(p.json && !strcmp(p.json, "{\"schema\":1,\"id\":\"acme/one\",\"version\":\"1.2.0\",\"name\":{\"en-US\":\"One\"},\"description\":{\"en-US\":\"a b\",\"zh-CN\":\"c\"},\"contributes\":{\"skills\":[\"skills/r\"]}}"));
    CHECK(p.nfiles[YC_PLUG_SKILL] == 1 && !strcmp(p.files[YC_PLUG_SKILL][0], "skills/r"));
    yc_plug_free(&p);
}

static void test_rights(void) {
    CHECK(rights_are("{\"themes\":[\"a.json\"],\"languages\":[\"b.json\"]}", 0, ""));
    CHECK(rights_are("{\"skills\":[\"skills/review\"]}", 2, "skill\treview\nscript\t2\n"));
    /* the whole command line, its settings too, a word that would read as two in quotes, nothing that shows as something else */
    CHECK(rights_are("{\"mcpServers\":[{\"name\":\"n\",\"command\":\"node\",\"args\":[\"${pluginDir}/s.js\",\"a b\",\"\",\"say \\\"x\\\"\"],\"env\":{\"NODE_OPTIONS\":\"--require x\",\"K\":\"v\"}}]}", 0,
                     "run\t\"NODE_OPTIONS=--require x\" K=v node ./s.js \"a b\" \"\" \"say \\\"x\\\"\"\n"));
    CHECK(rights_are("{\"mcpServers\":[{\"name\":\"n\",\"command\":\"node\",\"args\":[\"a\\u202eb\\nc\",\"\\u200b\"]}]}", 0, "run\tnode \"a?b c\" ?\n"));
    CHECK(rights_are("{\"mcpServers\":[{\"name\":\"n\",\"url\":\"https://mcp.example.com:8443/x?y\"},{\"name\":\"m\",\"url\":\"http://localhost:3000/mcp\"}]}", 0, "net\tmcp.example.com:8443\nnet\tlocalhost:3000\n"));
    /* an address whose host is not what it looks like, one in the clear, RCode's own service's name */
    CHECK(!holds("{\"mcpServers\":[{\"name\":\"n\",\"url\":\"http://example.com/\"}]}") && !holds("{\"mcpServers\":[{\"name\":\"n\",\"url\":\"http://127.0.0.1.evil.com/\"}]}"));
    CHECK(!holds("{\"mcpServers\":[{\"name\":\"n\",\"url\":\"http://localhost:80@evil.com/\"}]}") && !holds("{\"mcpServers\":[{\"name\":\"n\",\"url\":\"https://good.com\\\\@evil.com/\"}]}"));
    CHECK(!holds("{\"mcpServers\":[{\"name\":\"rcode_threads\",\"command\":\"x\"}]}"));
    CHECK(!holds("{\"mcpServers\":[{\"name\":\"rcode\",\"command\":\"x\"}]}") && !holds("{\"mcpServers\":[{\"name\":\"n\",\"command\":\"x\"},{\"name\":\"n\",\"command\":\"y\"}]}"));

    CHECK(!yc_plug_rights_grew("", "") && !yc_plug_rights_grew(NULL, "") && yc_plug_rights_grew("", "skill\ta\n") && yc_plug_rights_grew(NULL, "skill\ta\n"));
    CHECK(!yc_plug_rights_grew("skill\ta\nrun\tx y\n", "run\tx y\n") && yc_plug_rights_grew("run\tx y\n", "run\tx y z\n") && yc_plug_rights_grew("run\tx y z\n", "run\tx y\n"));
    CHECK(!yc_plug_rights_grew("skill\ta\nscript\t1\n", "skill\ta\nscript\t9\n") && yc_plug_rights_grew("skill\ta\n", "skill\ta\nscript\t1\n"));
}

#define SHA "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#define OFFER(id, more) "{\"id\":\"" id "\",\"version\":\"1.0.0\",\"name\":\"N\",\"url\":\"https://x.test/a.zip\",\"size\":10,\"sha256\":\"" SHA "\"" more "}"

static void test_market(void) {
    yc_plug_index x;
    static const char J[] = "{\"schema\":1,\"serial\":7,\"plugins\":[" OFFER("a/one", ",\"rights\":[\"skill\\tr\",\"bad\",\"\\tx\",\"net\\th\\nrun\\tx\"],\"has\":{\"skills\":[\"r\"],\"commands\":[{\"en-US\":\"Add\"},3],\"other\":[\"q\"]},\"colors\":[\"#112233\",\"#445566\",\"#778899\"]") ","
        OFFER("a/one", "") "," OFFER("a/later", ",\"rcode\":\"9.0.0\"") "," OFFER("a/other", ",\"platforms\":[\"windows\"]") "," OFFER("A/bad", "") ","
        "{\"id\":\"a/http\",\"version\":\"1.0.0\",\"name\":\"N\",\"url\":\"http://x.test/a.zip\",\"size\":10,\"sha256\":\"" SHA "\"},"
        "{\"id\":\"a/nohash\",\"version\":\"1.0.0\",\"name\":\"N\",\"url\":\"https://x.test/a.zip\",\"size\":10,\"sha256\":\"12\"},3,null]}";
    CHECK(yc_plug_index_parse(J, sizeof J - 1, "macos", "0.1.1", &x));
    CHECK(x.serial == 7 && x.n == 3);
    const yc_plug_offer *o = yc_plug_offer_of(&x, "a/one");
    CHECK(o && o->fits && o->size == 10 && !strcmp(o->rights, "skill\tr\n") && !strcmp(o->url, "https://x.test/a.zip"));   /* (a line made of two: left out, so refused later) */
    o = yc_plug_offer_of(&x, "a/later");
    CHECK(o && !o->fits && yc_plug_offer_of(&x, "a/other") && !yc_plug_offer_of(&x, "a/other")->fits && !yc_plug_offer_of(&x, "a/http") && !yc_plug_offer_of(&x, NULL));
    CHECK(strstr(x.json, "\"colors\":[\"#112233\"") && strstr(x.json, "\"has\":{\"skills\":[\"r\"],\"commands\":[{\"title\":{\"en-US\":\"Add\"}}]}") && !strstr(x.json, "\"other\""));
    yc_plug_index_free(&x);
    CHECK(!yc_plug_index_parse("{\"schema\":2,\"plugins\":[]}", 25, NULL, "1.0.0", &x) && !yc_plug_index_parse("", 0, NULL, "1.0.0", &x));
    CHECK(yc_plug_index_parse("{\"schema\":1,\"plugins\":[]}", 25, NULL, "1.0.0", &x) && x.n == 0 && !strcmp(x.json, "[]"));
    yc_plug_index_free(&x);

    size_t n = 0;
    CHECK(yc_plug_signed_split("a\nb\nc\nd\n{}", 10, &n) && n == 8);
    CHECK(!yc_plug_signed_split("a\nb\nc\nd\n", 8, &n) && !yc_plug_signed_split("a\nb\nc", 5, &n) && !yc_plug_signed_split("", 0, &n));

    CHECK(hub("https://github.com/acme/one", "https://github.com/acme/one.git", "", "") && hub("github.com/acme/one.git", "https://github.com/acme/one.git", "", ""));
    CHECK(hub("https://github.com/acme/one/tree/v1.0/plugins/a/", "https://github.com/acme/one.git", "v1.0", "plugins/a") && hub("https://github.com/acme/one/", "https://github.com/acme/one.git", "", ""));
    CHECK(hub("https://evil.com/acme/one", NULL, 0, 0) && hub("https://github.com/acme", NULL, 0, 0) && hub("https://github.com/-x/one", NULL, 0, 0) && hub("https://github.com/acme/one/tree/-x", NULL, 0, 0));
    CHECK(hub("https://github.com/acme/one/tree/main/../..", NULL, 0, 0) && hub("https://github.com/acme/one/issues/3", NULL, 0, 0) && hub("https://github.com/acme/$(x)", NULL, 0, 0) && hub(NULL, NULL, 0, 0));
}

static void test_langpack(void) {
    int used, bad, unknown;
    static const char J[] = "{\"tag\":\"ru-RU\",\"name\":\"R\",\"base\":\"en-US\",\"plural\":\"slavic\",\"messages\":{"
        "\"common-cancel\":\"C\",\"settings-version\":\"V { $version }\",\"picker-files\":\"{ $n -> [one] { $n } a [few] { $n } b *[other] { $n } c }\","
        "\"settings-title\":\"{ $nothing }\",\"common-rename\":\"{ $n\",\"no-such-message\":\"x\",\"common-remove\":3}}";
    yc_tr_pack *p = yc_tr_pack_parse(J, sizeof J - 1, &used, &bad, &unknown);
    CHECK(p != NULL);
    if (!p) return;
    CHECK(used == 3 && unknown == 1 && bad >= 2 && !strcmp(yc_tr_pack_tag(p), "ru-RU") && yc_tr_pack_base(p) == YC_TR_EN_US);
    yc_tr_set_locale(YC_TR_EN_US);
    unsigned was = yc_tr_revision();
    yc_tr_use(p);
    CHECK(yc_tr_revision() != was);
    char b[64];
    CHECK(!strcmp(TR(common_cancel), "C") && !strcmp(TR(settings_title), "Settings") && !strcmp(TRF(b, sizeof b, settings_version, TS("version", "1.2")), "V 1.2"));
    CHECK(!strcmp(TRF(b, sizeof b, picker_files, TN("n", 21)), "21 a") && !strcmp(TRF(b, sizeof b, picker_files, TN("n", 3)), "3 b") && !strcmp(TRF(b, sizeof b, picker_files, TN("n", 12)), "12 c"));
    yc_tr_use(NULL);
    CHECK(!strcmp(TR(common_cancel), "Cancel"));
    yc_tr_pack_free(p);
    CHECK(!yc_tr_pack_parse("{}", 2, &used, &bad, &unknown) && !yc_tr_pack_parse("[]", 2, &used, &bad, &unknown) && !yc_tr_pack_parse("", 0, &used, &bad, &unknown));
}

static void test_toolbox(void) {   /* packaging/plugins/toolbox (macOS's, a plugin of its own) reads as one; packaging/windows/toolbox.json (built in there) names what the interface has */
    size_t n = 0;
    char *text = yc_read_file(RCODE_SOURCE_DIR "/packaging/plugins/toolbox/rcode-plugin.json", 1 << 20, &n);
    yc_plug p;
    const char *why = NULL;
    char at[80];
    CHECK(text && yc_plug_parse(text, n, "macos", &p, &why, at) && !strcmp(p.id, "rcode/toolbox") && p.program.command);
    if (text) yc_plug_free(&p);
    CHECK(text && !yc_plug_parse(text, n, "windows", &p, &why, at));
    if (text) yc_plug_free(&p);
    free(text);
    size_t names = 0;
    text = yc_read_file(RCODE_SOURCE_DIR "/packaging/windows/toolbox.json", 1 << 20, &n);
    for (const char *s = text; s && (s = strstr(s, "itle\": \"")) != NULL; s += 8) {
        char id[96];
        yc_snprintf(id, sizeof id, "%.*s", (int)strcspn(s + 8, "\""), s + 8);
        CHECK(yc_tr_find(id) >= 0);
        names++;
    }
    CHECK(names > 5);
    free(text);
#ifdef _WIN32
    CHECK(tool_command_at(TOOL_IN_MENU, 0) && tool_command_at(TOOL_IN_PALETTE, 0) && !tool_command_at(TOOL_IN_MENU, TOOL_COMMANDS));
#endif
}

#define PROG "\"program\":{\"command\":\"python3\",\"args\":[\"${pluginDir}/main.py\"]"

static bool whole(const char *rest, const char *want, const char *about) {   /* the fields after the name */
    char *j = yc_printf(HEAD "%s}", rest);
    bool ok = reads(j, NULL, want, about);
    free(j);
    return ok;
}

static void test_program(void) {
    CHECK(yc_plug_name_ok("add") && yc_plug_name_ok("add_2-b") && !yc_plug_name_ok(NULL) && !yc_plug_name_ok("") && !yc_plug_name_ok("a b") && !yc_plug_name_ok("a#b"));
    CHECK(whole(PROG "}", NULL, NULL));   /* a program alone is something */
    CHECK(whole(PROG "},\"contributes\":{\"commands\":[{\"id\":\"add\",\"title\":\"Add\"}],\"panels\":[{\"id\":\"list\",\"title\":\"List\"}]}", NULL, NULL));
    CHECK(whole("\"contributes\":{\"commands\":[{\"id\":\"add\",\"title\":\"Add\"}]}", "core-plugin-bad-field", "program"));   /* nothing to do it */
    CHECK(whole("\"contributes\":{\"panels\":[{\"id\":\"list\",\"title\":\"List\"}]}", "core-plugin-bad-field", "program"));
    CHECK(whole("\"program\":{\"args\":[]}", "core-plugin-bad-field", "program"));
    CHECK(whole(PROG ",\"uses\":[\"camera\"]}", "core-plugin-bad-field", "program"));   /* not known here: said, not left out */
    CHECK(whole(PROG "},\"contributes\":{\"commands\":[{\"id\":\"a\",\"title\":\"A\"},{\"id\":\"a\",\"title\":\"B\"}]}", "core-plugin-bad-field", "commands"));
    CHECK(whole(PROG "},\"contributes\":{\"commands\":[{\"id\":\"a\"}]}", "core-plugin-bad-field", "commands"));
    CHECK(whole(PROG "},\"contributes\":{\"panels\":[{\"id\":\"a\",\"title\":\"A\",\"place\":\"sky\"}]}", "core-plugin-bad-field", "panels"));

    const char *j = HEAD PROG ",\"background\":true,\"uses\":[\"selection\",\"ai\",\"ai\"],\"other\":1},"
        "\"contributes\":{\"commands\":[{\"id\":\"add\",\"title\":{\"en-US\":\"Add\",\"zh-CN\":\"\xe5\x8a\xa0\"},\"icon\":\"plus\",\"menu\":true,\"composer\":false,\"palette\":false,\"other\":2}],"
        "\"panels\":[{\"id\":\"list\",\"title\":\"List\"},{\"id\":\"set\",\"title\":\"Set\",\"place\":\"settings\"}]}}";
    yc_plug p;
    const char *why = NULL;
    char at[80];
    CHECK(yc_plug_parse(j, strlen(j), NULL, &p, &why, at));
    CHECK(p.program.command && !strcmp(p.program.command, "python3") && p.program.nargs == 1 && p.background && p.uses == (YC_PLUG_USE_AI | YC_PLUG_USE_SELECTION));
    CHECK(p.ncommands == 1 && !strcmp(p.commands[0], "add") && p.npanels == 2 && !strcmp(p.panels[1], "set"));
    CHECK(strstr(p.json, "\"menu\":true") && strstr(p.json, "\"palette\":false") && !strstr(p.json, "composer") && !strstr(p.json, "other") && strstr(p.json, "\"place\":\"tab\""));
    char *r = yc_plug_rights(&p, 0);
    CHECK(!strcmp(r, "run\tpython3 ./main.py\nbackground\t1\nuses\tai\nuses\tselection\n"));
    CHECK(yc_plug_rights_grew("run\tpython3 ./main.py\n", r) && !yc_plug_rights_grew(r, "run\tpython3 ./main.py\n"));
    free(r);
    yc_plug_free(&p);
}

static bool panel(const char *json, const char *want) {   /* want NULL: refused */
    size_t n = 0;
    char *s = yc_panel_read(json, strlen(json), &n);
    bool ok = want ? s && n == strlen(s) && !strcmp(s, want) : !s && !n;
    if (!ok) fprintf(stderr, "panel: %s\n", s ? s : "(refused)");
    free(s);
    return ok;
}

static void test_panel(void) {
    CHECK(panel("", NULL) && panel("[]", NULL) && panel("{}", NULL) && panel("{\"children\":{}}", NULL) && panel("{\"children\":[", NULL));
    CHECK(panel("{\"title\":\"To\\ndo\",\"other\":1,\"children\":[]}", "{\"title\":\"To do\",\"children\":[]}"));
    CHECK(panel("{\"children\":[{\"type\":\"text\",\"text\":\"a\\nb\",\"tone\":\"muted\",\"html\":\"x\"},{\"type\":\"web\",\"url\":\"x\"},7]}",
                "{\"children\":[{\"type\":\"text\",\"text\":\"a\\nb\",\"tone\":\"muted\"}]}"));   /* what is not known: left out */
    CHECK(panel("{\"children\":[{\"type\":\"row\",\"title\":\"A\",\"children\":[{\"type\":\"switch\",\"value\":true,\"do\":\"set\",\"with\":{\"k\":[1]}}]}]}",
                "{\"children\":[{\"type\":\"row\",\"title\":\"A\",\"children\":[{\"type\":\"switch\",\"value\":true,\"do\":\"set\",\"with\":\"{\\\"k\\\":[1]}\"}]}]}"));
    CHECK(panel("{\"children\":[{\"type\":\"button\",\"title\":\"A\",\"do\":\"a b\"},{\"type\":\"button\",\"title\":\"B\",\"do\":\"b\",\"with\":[1]}]}",
                "{\"children\":[{\"type\":\"button\",\"title\":\"A\"},{\"type\":\"button\",\"title\":\"B\"}]}"));   /* shown, does nothing */
    CHECK(panel("{\"children\":[{\"type\":\"select\",\"value\":\"a\",\"options\":[{\"value\":\"a\",\"title\":\"A\"},{\"divider\":true},{},1]},{\"type\":\"progress\",\"value\":7}]}",
                "{\"children\":[{\"type\":\"select\",\"value\":\"a\",\"options\":[{\"value\":\"a\",\"title\":\"A\"},{\"divider\":true}]},{\"type\":\"progress\",\"value\":1.0}]}"));
    yc_buf b = { 0 };
    yc_buf_puts(&b, "{\"children\":[{\"type\":\"list\",\"children\":[");
    for (int i = 0; i < YC_PANEL_NODES + 10; i++) yc_buf_puts(&b, i ? ",{\"type\":\"item\"}" : "{\"type\":\"item\"}");
    yc_buf_puts(&b, "]}]}");
    size_t n = 0;
    char *s = yc_panel_read(b.p, b.len, &n);
    CHECK(s && strstr(s, "\"cut\":true"));   /* too many: the first ones, and it says so */
    free(s);
    b.len = 0;
    for (int i = 0; i < 40; i++) yc_buf_puts(&b, i ? "[{\"type\":\"line\",\"children\":" : "{\"children\":");
    yc_buf_puts(&b, "[]");
    for (int i = 1; i < 40; i++) yc_buf_puts(&b, "}]");
    yc_buf_puts(&b, "}");
    s = yc_panel_read(b.p, b.len, &n);
    CHECK(s && strstr(s, "\"cut\":true"));
    free(s);
    yc_buf_free(&b);
}

void test_plugin(void) {
    test_program();
    test_panel();
    test_description();
    test_rights();
    test_market();
    test_langpack();
    test_toolbox();
}
