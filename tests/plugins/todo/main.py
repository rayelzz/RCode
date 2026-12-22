#!/usr/bin/env python3
"""A plugin with a program (docs/plugins.md), as tests/run.sh's "plugin-program" uses it: a to-do list with a panel of its
own, settings, commands and a model asked. An MCP server on stdin and stdout, a JSON message a line. What it keeps is in
$RCODE_PLUGIN_DATA. "crash" ends it badly; a file "fail" there: it ends at every start; "said" there: what RCode told it."""
import json, os, sys

DATA = os.environ["RCODE_PLUGIN_DATA"]
FILE = os.path.join(DATA, "todo.json")
ZH = False
waiting = {}   # our requests by id: what is done with the answer
asked = 0

if os.path.exists(os.path.join(DATA, "fail")):
    print("cannot start: the file \"fail\" is there", file=sys.stderr)
    sys.exit(3)

try:
    with open(FILE, encoding="utf-8") as f:
        S = json.load(f)
except (OSError, ValueError):
    S = {"items": [], "set": {}}


def t(en, zh):
    return zh if ZH else en


def keep():
    tmp = FILE + ".tmp"
    with open(tmp, "w", encoding="utf-8") as f:
        json.dump(S, f, ensure_ascii=False)
    os.replace(tmp, FILE)


def send(m):
    sys.stdout.write(json.dumps({"jsonrpc": "2.0", **m}, ensure_ascii=False) + "\n")
    sys.stdout.flush()


def ask(method, params, then=None):
    global asked
    asked += 1
    waiting[asked] = then
    send({"id": asked, "method": method, "params": params})


def said(what, value):
    with open(os.path.join(DATA, "said"), "a", encoding="utf-8") as f:
        f.write(json.dumps({what: value}, ensure_ascii=False) + "\n")


def left():
    return [i for i in S["items"] if not i.get("done")]


def list_panel():
    items = [{"type": "item", "title": i["text"], "detail": i.get("note", ""), "checked": bool(i.get("done")), "do": "check", "with": {"n": n},
              "children": [{"type": "button", "icon": "trash-2", "title": t("Delete", "删除"), "do": "delete", "with": {"n": n}}]}
             for n, i in enumerate(S["items"])]
    n = len(left())
    return {"title": t("To-do list", "待办清单"), "children": [
        {"type": "line", "children": [
            {"type": "input", "id": "new", "placeholder": t("What is to be done? Enter adds it", "要做什么？回车加入"), "do": "add", "clear": True},
            {"type": "button", "title": t("Add", "加入"), "style": "primary", "icon": "", "do": "add"}]},
        {"type": "list", "children": items} if items else
        {"type": "empty", "icon": "list-checks", "title": t("Nothing to do", "没有要做的事"), "text": t("What you add shows here.", "加入的事会出现在这里。")},
        {"type": "progress", "value": (len(items) - n) / len(items) if items else 0},
        {"type": "line", "children": [
            {"type": "text", "text": t("%d of %d left" % (n, len(items)), "%d 件，还剩 %d 件" % (len(items), n)), "tone": "muted"},
            {"type": "button", "title": t("Remove the done ones", "清掉做完的"), "do": "clear", "style": "danger", "disabled": n == len(items),
             "confirm": t("The ones that are done are removed from the list.", "做完的会从清单里删除。")}]}]}


def settings_panel():
    s = S["set"]
    return {"title": t("To-do list", "待办清单"), "children": [
        {"type": "section", "title": t("General", "通用"), "children": [
            {"type": "row", "title": t("Sort", "排序"), "description": t("Where a new one goes.", "新加的放在哪里。"), "children": [
                {"type": "select", "value": s.get("sort", "end"), "do": "set", "with": {"key": "sort"}, "options": [
                    {"value": "end", "title": t("At the end", "放在最后")}, {"value": "top", "title": t("At the top", "放在最前")}]}]},
            {"type": "row", "title": t("Done ones", "做完的"), "description": t("Kept in the list, crossed off.", "留在清单里。"), "children": [
                {"type": "switch", "value": bool(s.get("keep", True)), "do": "set", "with": {"key": "keep"}}]},
            {"type": "row", "title": t("Name of the list", "清单名"), "children": [
                {"type": "input", "id": "name", "value": s.get("name", ""), "placeholder": t("My list", "我的清单"), "do": "set", "with": {"key": "name"}}]},
            {"type": "row", "title": t("Shortcut", "快捷键"), "description": t("Adds the text that is selected.", "加入选中的文字。"), "children": [
                {"type": "shortcut", "value": s.get("key", "tap:cmd+alt+t"), "do": "set", "with": {"key": "key"}}]}]},
        {"type": "section", "title": t("Model", "模型"), "children": [
            {"type": "row", "title": t("What to do first", "先做哪件"), "description": t("Asked with the list.", "带着清单去问。"), "children": [
                {"type": "model", "of": "text", "provider": (s.get("model") or {}).get("provider", ""), "model": (s.get("model") or {}).get("model", ""),
                 "do": "set", "with": {"key": "model"}, "options": [{"value": "", "title": t("The one for translations", "与翻译相同"), "checked": not s.get("model")}]}]},
            {"type": "row", "title": t("Instructions", "说明"), "children": [
                {"type": "input", "id": "how", "lines": 3, "value": s.get("how", ""), "placeholder": t("One line, no more", "一行就够"), "do": "set", "with": {"key": "how"}}]},
            {"type": "note", "text": t("The list is only on this computer.", "清单只保存在这台电脑上。")}]}]}


def changed(*panels):
    keep()
    for p in panels or ("list",):
        send({"method": "notifications/resources/updated", "params": {"uri": "panel://" + p}})


def tool(name, a, meta):
    """Its answer's text ("" none); an exception: said as an error"""
    global S
    if name == "add":
        text = (a.get("text") or a.get("value") or (a.get("fields") or {}).get("new") or "").strip()
        if not text:
            raise ValueError(t("nothing to add", "没有内容"))
        item = {"text": text[:300]}
        if a.get("text"):
            item["note"] = t("From a selection", "来自选中的文字")
        S["items"].insert(0 if S["set"].get("sort") == "top" else len(S["items"]), item)
        changed()
        return "" if meta.get("rcode/panel") else t("Added", "已加入")
    if name == "check":
        S["items"][a["n"]]["done"] = bool(a["value"])
        changed()
    elif name == "delete":
        del S["items"][a["n"]]
        changed()
    elif name == "clear":
        S["items"] = left()
        changed()
    elif name == "set":
        S["set"][a["key"]] = a.get("value")
        changed("settings", "list")
    elif name == "count":
        return t("%d left" % len(left()), "还剩 %d 件" % len(left()))
    elif name == "draft":
        ask("rcode/draft", {"text": "\n".join("- [%s] %s" % ("x" if i.get("done") else " ", i["text"]) for i in S["items"]), "target": meta.get("rcode/target")})
    elif name == "ask":
        def answered(m):
            text = m["result"]["content"]["text"] if "result" in m else m["error"]["message"]
            said("model", text)
            ask("rcode/toast", {"text": text, "tone": "success" if "result" in m else "danger"})
        ask("sampling/createMessage", {"systemPrompt": "Name the most urgent one.", "maxTokens": 200, "messages": [
            {"role": "user", "content": {"type": "text", "text": "<text>\n%s\n</text>" % "; ".join(i["text"] for i in left())}}],
            "_meta": {"rcode/model": S["set"].get("model")}}, answered)
        ask("rcode/providers", {}, lambda m: said("providers", "result" in m))   # (not asked for in the description: refused)
    elif name == "show":
        ask("rcode/open", {"panel": "list", "target": meta.get("rcode/target")})
    elif name == "crash":
        print("something went wrong", file=sys.stderr)
        sys.stderr.flush()
        os._exit(7)
    else:
        raise ValueError("no such tool: " + name)
    return ""


def language(tag):
    global ZH
    ZH = str(tag).startswith("zh")


for line in sys.stdin:
    try:
        m = json.loads(line)
    except ValueError:
        continue
    method, params, mid = m.get("method"), m.get("params") or {}, m.get("id")
    if method is None:   # an answer to one of ours
        then = waiting.pop(mid, None)
        if then:
            then(m)
        continue
    if method == "initialize":
        rc = params.get("capabilities", {}).get("experimental", {}).get("rcode", {})
        language(rc.get("language", ""))
        said("start", rc)
        send({"id": mid, "result": {"protocolVersion": params.get("protocolVersion"), "capabilities": {"tools": {"listChanged": True}, "resources": {"subscribe": True}},
                                    "serverInfo": {"name": "todo", "version": "1.0.0"}}})
    elif method == "tools/list":
        send({"id": mid, "result": {"tools": [{"name": "add", "inputSchema": {"type": "object"}, "_meta": {"rcode/shortcut": "⌥⌘T"}},
                                              {"name": "count", "inputSchema": {"type": "object"}}]}})
    elif method == "resources/read":
        panel = {"panel://list": list_panel, "panel://settings": settings_panel}[params["uri"]]()
        send({"id": mid, "result": {"contents": [{"uri": params["uri"], "mimeType": "application/json", "text": json.dumps(panel, ensure_ascii=False)}]}})
    elif method == "tools/call":
        try:
            text = tool(params["name"], params.get("arguments") or {}, params.get("_meta") or {})
            send({"id": mid, "result": {"content": [{"type": "text", "text": text}] if text else []}})
        except (ValueError, KeyError, IndexError, TypeError) as e:
            send({"id": mid, "result": {"content": [{"type": "text", "text": str(e)}], "isError": True}})
    elif method == "notifications/rcode/settings":
        language(params.get("language", ""))
        said("settings", params)
        send({"method": "notifications/resources/updated", "params": {"uri": "panel://list"}})
        send({"method": "notifications/resources/updated", "params": {"uri": "panel://settings"}})
    elif method == "notifications/rcode/selection":
        said("selection", params.get("text"))
    elif mid is not None:
        send({"id": mid, "error": {"code": -32601, "message": "no such method"}})
