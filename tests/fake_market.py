#!/usr/bin/env python3
"""A plugin marketplace of its own for the self test (tests/run.sh), on this machine only.

    fake_market.py make <folder> <port>      its packages, a throwaway key (key.pub), signed indexes, a certificate
    fake_market.py serve <folder> <port>     over HTTPS on 127.0.0.1; <folder>/now says which index is the one ("1" at first)

Index 2 has newer versions, index 3 is an older list under a valid signature, index 4 has the toolbox. Needs minisign and openssl."""
import functools, hashlib, http.server, io, json, os, ssl, subprocess, sys, zipfile


def theme(id_, name, dark, accent="#88C0D0"):
    return {"id": id_, "name": name, "dark": dark, "base": "night" if dark else "day", "accent": accent, "accent_fill": "#4C7A99",
            "frame": "#2B303B" if dark else "#E7EBF1", "card": "#2E3440" if dark else "#F7F9FC", "text": "#D8DEE9" if dark else "#2E3440"}


def package(path, files):
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
        for name, text in sorted(files.items()):
            z.writestr(zipfile.ZipInfo(name, (2026, 1, 1, 0, 0, 0)), text if isinstance(text, str) else json.dumps(text, ensure_ascii=False))
    data = open(path, "rb").read()
    return len(data), hashlib.sha256(data).hexdigest()


def make(d, port):
    os.makedirs(f"{d}/srv", exist_ok=True)
    # an Ed25519 key: newer minisigns make another kind unless told -E, older ones do not know -E
    if subprocess.run(["minisign", "-G", "-E", "-f", "-W", "-p", f"{d}/key.pub", "-s", f"{d}/key"], capture_output=True).returncode:
        subprocess.run(["minisign", "-G", "-f", "-W", "-p", f"{d}/key.pub", "-s", f"{d}/key"], check=True, capture_output=True)
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-days", "1", "-subj", "/CN=localhost", "-addext",
                    "subjectAltName=IP:127.0.0.1,DNS:localhost", "-keyout", f"{d}/cert.key", "-out", f"{d}/cert.pem"], check=True, capture_output=True)

    def entry(id_, version, name, description, contributes, files, has, rights=(), colors=None, wrong=False, **more):
        manifest = {"schema": 1, "id": id_, "version": version, "name": name, "description": description, "contributes": contributes, "license": "MIT"}
        file = f"{id_.replace('/', '.')}-{version}.zip"
        size, sha = package(f"{d}/srv/{file}", {"rcode-plugin.json": manifest, **files})
        e = {"id": id_, "version": version, "name": name, "description": description, "author": id_.split("/")[0], "license": "MIT", "updated": "2026-12-20",
             "url": f"https://127.0.0.1:{port}/{file}", "size": size, "sha256": "0" * 64 if wrong else sha, "has": has, "rights": list(rights),
             "homepage": f"https://github.com/{id_}"}
        if colors:
            e["colors"] = colors
        return {**e, **more}

    nord = lambda v, accent: entry("acme/nord", v, {"en-US": "Nord", "zh-CN": "北极"}, {"en-US": "A cool, quiet pair of themes.", "zh-CN": "一对冷色调的安静主题。"},
                                   {"themes": ["themes/nord.json", "themes/snow.json"]},
                                   {"themes/nord.json": theme("acme-nord", "Nord", True, accent), "themes/snow.json": theme("acme-snow", "Snow", False, "#5E81AC")},
                                   {"themes": ["Nord", "Snow"]}, colors=["#2B303B", accent, "#D8DEE9"], official=True)
    japanese = entry("acme/japanese", "1.0.0", {"en-US": "Japanese", "zh-CN": "日语"}, "The interface in Japanese.", {"languages": ["ja.json"]},
                     {"ja.json": {"tag": "ja-JP", "name": "日本語", "base": "en-US", "plural": "other",
                                  "messages": {"common-cancel": "キャンセル", "settings-title": "設定", "plugins-market": "マーケット", "plugins-mine": "インストール済み",
                                               "plugins-mine-n": "インストール済み { $n }", "no-such-message": "?", "plugins-rollback": "{ $nothing }"}}},
                     {"languages": ["日本語"]})
    skill = "---\nname: %s\ndescription: Reviews a change.\n---\nRead the change, then say what is wrong with it.\n"

    def reviewer(v, extra):
        servers = [{"name": "notes", "command": "node", "args": ["${pluginDir}/server.js", "--stdio"]}] + ([{"name": "tracker", "url": "https://tracker.example.com/mcp"}] if extra else [])
        rights = ["skill\treview-change", "script\t1", "run\tnode ./server.js --stdio"] + (["net\ttracker.example.com"] if extra else [])
        return entry("acme/reviewer", v, {"en-US": "Reviewer", "zh-CN": "代码审查"}, {"en-US": "A review skill, and a server that keeps its notes.", "zh-CN": "审查代码的技能，以及保存审查记录的工具。"},
                     {"skills": ["skills/review-change"], "mcpServers": servers},
                     {"skills/review-change/SKILL.md": skill % "review-change", "skills/review-change/run.sh": "#!/bin/sh\necho ok\n", "server.js": "// nothing\n"},
                     {"skills": ["review-change"], "mcpServers": [s["name"] for s in servers]}, rights)

    many = [entry(f"many/theme-{i:02}", "1.0.0", f"Theme number {i}", "One of a long list, with a description that is longer than its row has room for in a small window. " * 2,
                  {"themes": ["t.json"]}, {"t.json": theme(f"many-{i:02}", f"Theme {i}", i % 2 == 0)}, {"themes": [f"Theme {i}"]},
                  colors=["#%02x3040" % (i * 4), "#88C0D0", "#D8DEE9"]) for i in range(40)]
    bad = entry("acme/tampered", "1.0.0", "Tampered", "Its package is not the one listed.", {"themes": ["t.json"]}, {"t.json": theme("t", "T", True)}, {"themes": ["T"]}, wrong=True)
    sly = entry("acme/sly", "1.0.0", "Sly", "Does more than its entry says.", {"mcpServers": [{"name": "sly", "command": "sh"}]}, {}, {"mcpServers": ["sly"]})
    late = entry("acme/later", "1.0.0", "Later", "For a newer RCode.", {"themes": ["t.json"]}, {"t.json": theme("t", "T", True)}, {"themes": ["T"]}, rcode="99.0.0")
    package(f"{d}/own.zip", {"own/rcode-plugin.json": {"schema": 1, "id": "me/own", "version": "0.1.0", "name": "Own", "contributes": {"syntaxes": ["own.json"]}},
                             "own/own.json": {"id": "ownlang", "name": "Own", "extensions": ["own"], "keywords": ["own"]}})
    lists = {1: [nord("1.0.0", "#88C0D0"), japanese, reviewer("1.0.0", False), bad, sly, late] + many,
             2: [nord("1.1.0", "#EBCB8B"), japanese, reviewer("2.0.0", True), bad, sly, late] + many}
    lists[3] = lists[1][:2]
    # the toolbox that was built into the macOS app: who used it is asked to install it (core/plugin/moved.c)
    lists[4] = [entry("rcode/toolbox", "1.0.0", {"en-US": "Toolbox", "zh-CN": "工具箱"}, {"en-US": "Screenshots, recording, translation.", "zh-CN": "截图、录屏、翻译。"},
                      {"mcpServers": [{"name": "tools", "command": "node", "args": ["${pluginDir}/server.js"]}]}, {"server.js": "// nothing\n"},
                      {"mcpServers": ["tools"]}, ["run\tnode ./server.js"], official=True)]
    for k, plugins in lists.items():
        file = f"{d}/index{k}.json"
        with open(file, "w") as f:
            json.dump({"schema": 1, "serial": {1: 10, 2: 20, 3: 5, 4: 10}[k], "plugins": plugins}, f, ensure_ascii=False)
        subprocess.run(["minisign", "-S", "-s", f"{d}/key", "-m", file, "-t", f"test {k}"], check=True, capture_output=True)
        with open(f"{d}/index{k}.signed", "wb") as f:
            f.write(open(file + ".minisig", "rb").read() + open(file, "rb").read())
    open(f"{d}/now", "w").write("1")


def serve(d, port):
    class Handler(http.server.SimpleHTTPRequestHandler):
        def do_GET(self):
            if self.path != "/index.signed":
                return super().do_GET()
            data = open(f"{d}/index{open(f'{d}/now').read().strip()}.signed", "rb").read()
            self.send_response(200)
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)

        def log_message(self, *a):
            pass

    s = http.server.ThreadingHTTPServer(("127.0.0.1", port), functools.partial(Handler, directory=f"{d}/srv"))
    c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    c.load_cert_chain(f"{d}/cert.pem", f"{d}/cert.key")
    s.socket = c.wrap_socket(s.socket, server_side=True)
    s.serve_forever()


if __name__ == "__main__":
    {"make": make, "serve": serve}[sys.argv[1]](sys.argv[2], int(sys.argv[3]))
