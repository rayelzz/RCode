package main

import (
	"bytes"
	"crypto/ed25519"
	"crypto/rand"
	"crypto/tls"
	"crypto/x509"
	"encoding/base64"
	"encoding/json"
	"io"
	"net/http"
	"net/http/httptest"
	"net/url"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"github.com/gorilla/websocket"
)

type webTest struct {
	*fixture
	g   *gateway
	srv *httptest.Server
}
type phone struct {
	*webTest
	cookie *http.Cookie
	sock   *websocket.Conn
	role   int
}

func testServer(t *testing.T) *webTest {
	t.Helper()
	f := setup(t)
	g := newGateway(f.dir, webConfig{Env: f.env, Gateway: f.web, Fingerprint: f.admin.ready.S3, Label: "验证 Linux"})
	server := httptest.NewTLSServer(g)
	t.Cleanup(server.Close)
	f.origin = server.URL
	g.cfg.Origin = server.URL
	f.enable(t)
	return &webTest{f, g, server}
}
func (p *phone) request(t *testing.T, method, op string, data any, status int) map[string]any {
	t.Helper()
	path := p.g.prefix() + "v1/" + op
	if strings.HasPrefix(op, "/") {
		path = op
	}
	b, err := json.Marshal(data)
	must(t, err)
	block, raw := data.([]byte)
	if raw {
		b = block
	}
	r, err := http.NewRequest(method, p.origin+path, bytes.NewReader(b))
	must(t, err)
	r.Header.Set("Content-Type", "application/json")
	if raw {
		r.Header.Set("Upload-Offset", "0")
		r.Header.Set("Content-Type", "application/octet-stream")
	}
	r.Header.Set("Origin", p.origin)
	r.Header.Set("X-RCode-Environment", p.env)
	r.Header.Set("X-RCode-Client", "1")
	if p.cookie != nil {
		r.AddCookie(p.cookie)
	}
	res, err := p.srv.Client().Do(r)
	must(t, err)
	defer res.Body.Close()
	for _, cookie := range res.Cookies() {
		if !cookie.HttpOnly || !cookie.Secure || cookie.SameSite != http.SameSiteStrictMode || cookie.Domain != "" || cookie.Path != p.g.prefix() {
			t.Fatal("设备 Cookie 范围错误")
		}
		p.cookie = cookie
	}
	body, e := io.ReadAll(res.Body)
	must(t, e)
	if status != res.StatusCode {
		t.Fatalf("%s 得到 %d，预期 %d，%.100s", path, res.StatusCode, status, body)
	}
	var obj map[string]any
	if len(body) > 0 && body[0] == '{' {
		must(t, json.Unmarshal(body, &obj))
	}
	return obj
}

func (f *webTest) login(t *testing.T, role int) *phone {
	t.Helper()
	p := &phone{webTest: f, role: role}
	invite := p.admin.control(t, "invite", "", "", role, f.project)
	claim := p.request(t, "POST", "/v1/pair/claim", object{"secret": invite.S2, "name": "测试手机"}, 200)
	p.request(t, "POST", "/v1/pair/claim", object{"secret": invite.S2, "name": "第二台手机"}, 409)
	pending := p.admin.control(t, "pending", "", "", 0, 0)
	expect(t, pending.S4, claim["code"].(string))
	expect(t, p.admin.control(t, "decide", pending.S2, "", 1, 0).S1, "ok")
	result := p.request(t, "POST", "/v1/pair/complete", object{"ticket": claim["ticket"]}, 200)
	if result["status"] != "paired" || p.cookie == nil {
		t.Fatal("配对未签发独立会话")
	}
	p.request(t, "GET", "session", nil, 200)
	return p
}
func (p *phone) dial(t *testing.T) {
	t.Helper()
	pool := x509.NewCertPool()
	pool.AddCert(p.srv.Certificate())
	d := websocket.Dialer{TLSClientConfig: &tls.Config{RootCAs: pool}, Subprotocols: []string{"rcode.v1"}}
	u, _ := url.Parse(p.origin)
	c, _, err := d.Dial("wss://"+u.Host+p.g.prefix()+"v1/stream", http.Header{"Origin": []string{p.origin}, "Cookie": []string{p.cookie.Name + "=" + p.cookie.Value}})
	must(t, err)
	p.sock = c
	t.Cleanup(func() { c.Close() })
	hello := p.until(t, "hello", nil)
	if hello["environment"] != p.env || int(hello["role"].(float64)) != p.role {
		t.Fatal("错误的主机身份")
	}
	p.until(t, "ready", nil)
}
func (p *phone) send(t *testing.T, o object) { t.Helper(); must(t, p.sock.WriteJSON(o)) }
func (p *phone) until(t *testing.T, op string, match func(object) bool) object {
	t.Helper()
	p.sock.SetReadDeadline(time.Now().Add(7 * time.Second))
	var tail []string
	for {
		var m object
		if e := p.sock.ReadJSON(&m); e != nil {
			t.Fatalf("等待 %s，收到 %v，%v", op, tail, e)
		}
		tail = append(tail, m["op"].(string))
		if len(tail) > 18 {
			tail = tail[1:]
		}
		if m["op"] == op && (match == nil || match(m)) {
			return m
		}
	}
}
func TestWebAccess(t *testing.T) {
	f := testServer(t)
	guest := &phone{webTest: f}
	guest.request(t, "GET", "session", nil, 401)
	guest.request(t, "GET", "threads", nil, 401)
	p := f.login(t, 1)
	p.dial(t)
	p.send(t, object{"op": "new", "project": number(f.project), "agent": "mock", "text": "quick", "id": random(16)})
	if p.until(t, "ack", nil)["status"] != "denied" {
		t.Fatal("只读设备能写入")
	}
	p.request(t, "POST", "uploads", object{}, 403)
	p.send(t, object{"op": "term.open", "root": number(f.root), "generation": 1, "cols": 80, "rows": 24, "id": random(16)})
	if p.until(t, "ack", nil)["status"] != "denied" {
		t.Fatal("只读设备能打开终端")
	}
	for _, origin := range []string{"https://other.invalid", ""} {
		r, _ := http.NewRequest("DELETE", p.origin+p.g.prefix()+"v1/session", nil)
		r.AddCookie(p.cookie)
		r.Header.Set("Origin", origin)
		res, e := p.srv.Client().Do(r)
		must(t, e)
		res.Body.Close()
		if res.StatusCode != 403 {
			t.Fatal("未校验请求来源")
		}
	}
	p.request(t, "DELETE", "session", nil, 200)
	p.request(t, "GET", "threads", nil, 401)
	p.sock.SetReadDeadline(time.Now().Add(2 * time.Second))
	for {
		if _, _, err := p.sock.ReadMessage(); err != nil {
			if !websocket.IsCloseError(err, 4001) {
				t.Fatal("撤销未主动断开", err)
			}
			break
		}
	}
}
func TestWebTurnFileAndUpload(t *testing.T) {
	f := testServer(t)
	p, q := f.login(t, 2), f.login(t, 2)
	p.dial(t)
	base := "workspaces/" + number(f.root) + "/files"
	must(t, os.WriteFile(filepath.Join(f.dir, "project", "readme.txt"), []byte("项目内容"), 0600))
	must(t, os.Symlink(filepath.Join(f.dir, "remote.key"), filepath.Join(f.dir, "project", "link")))
	list := p.request(t, "GET", base, nil, 200)["entries"].([]any)
	if len(list) != 1 {
		t.Fatalf("链接未排除 %d", len(list))
	}
	fileID := list[0].(map[string]any)["id"].(string)
	if p.request(t, "GET", base+"/"+fileID, nil, 200)["text"] != "项目内容" {
		t.Fatal("文件预览错误")
	}
	q.request(t, "GET", base+"/"+fileID, nil, 403)
	p.request(t, "GET", base+"/"+fileID+"0", nil, 403)
	data, err := assets.ReadFile("web/icon.png")
	must(t, err)
	u := p.request(t, "POST", "uploads", object{"root": number(f.root), "size": len(data), "name": "上传.png", "sha256": sum(data)}, 201)
	id := u["id"].(string)
	q.request(t, "GET", "uploads/"+id, nil, 404)
	p.request(t, "PUT", "uploads/"+id, data, 200)
	p.request(t, "PUT", "uploads/"+id, data, 409)
	p.request(t, "POST", "uploads/"+id+"/finish", object{}, 200)
	p.request(t, "POST", "uploads/"+id+"/finish", object{}, 200)
	req := random(16)
	p.send(t, object{"op": "new", "id": req, "agent": "mock", "project": number(f.project), "files": []string{id, id}, "text": "quick mobile"})
	r := p.until(t, "ack", func(m object) bool { return m["id"] == req })
	if r["status"] != "accepted" {
		t.Fatal(r)
	}
	thread := r["thread"].(string)
	p.send(t, object{"op": "watch", "thread": thread})
	p.until(t, "index", nil)
	p.send(t, object{"op": "page", "thread": thread, "page": 0})
	page := p.until(t, "page", nil)
	user := page["items"].([]any)[0].(map[string]any)
	files, _ := user["attachments"].([]any)
	if len(files) != 1 {
		t.Fatal("用户消息缺少附件或附件重复")
	}
	image := files[0].(map[string]any)
	if image["name"] != "上传.png" || image["image"] != true || !validID(image["id"].(string)) {
		t.Fatal("图片附件信息错误")
	}
	baseFile := "threads/" + thread + "/attachment?attachment=" + image["id"].(string) + "&seq="
	seq := int64(user["seq"].(float64))
	if q.request(t, "GET", baseFile+number(seq), nil, 200)["image"] != "data:image/png;base64,"+base64.StdEncoding.EncodeToString(data) {
		t.Fatal("另一台已授权设备未能读取原图")
	}
	q.request(t, "GET", baseFile+number(seq+1), nil, 403)
	p.sock.Close()
	p.dial(t)
	if p.request(t, "GET", "requests/"+req, nil, 200)["thread"] != thread {
		t.Fatal("回执未恢复")
	}
	q.request(t, "GET", "threads/"+thread+"/items?page=0", nil, 200)
	p.request(t, "GET", "projects", nil, 200)
	p.request(t, "GET", "threads", nil, 200)
}
func TestManifestAndBounds(t *testing.T) {
	key, pk, e := ed25519.GenerateKey(rand.Reader)
	must(t, e)
	b, _ := json.Marshal(release{Version: version, Channel: channel, Revision: revision, Files: map[string]artifact{"linux-arm64": {SHA: sum([]byte("ok")), Size: 2}}})
	sig := ed25519.Sign(pk, b)
	keyText := base64.StdEncoding.EncodeToString(key)
	_, e = verifyManifest(b, sig, keyText, "linux-arm64")
	must(t, e)
	b[1] ^= 1
	if _, e = verifyManifest(b, sig, keyText, "linux-arm64"); e == nil {
		t.Fatal("接受了篡改的签名清单")
	}
	for _, address := range []string{"-o", "dev@server;exit", "x y", "x\n", "dev@host$(id)"} {
		if (Route{Address: address}).valid() {
			t.Fatalf("接受了不合法的别名 %q", address)
		}
	}
	var w bytes.Buffer
	original := msg{Kind: CMD_ATTACH_IMAGE, Blob: bytes.Repeat([]byte("abc"), 200000)}.encode()
	must(t, writePacket(&w, original))
	b, e = readPacket(&w)
	must(t, e)
	if !bytes.Equal(b, original) {
		t.Fatal("分片不完整")
	}
}
