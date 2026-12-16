// 手机入口独立于本机管理页面。会话按环境限制 Cookie 路径，首次核对主机时不带凭据。
package main

import (
	"context"
	"crypto/tls"
	"embed"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log"
	"mime"
	"net"
	"net/http"
	"net/url"
	"os"
	"os/signal"
	"path"
	"runtime"
	"strings"
	"sync"
	"syscall"
	"time"
)

//go:embed web
var assets embed.FS

type object map[string]any
type webConfig struct {
	Origin      string `json:"origin"`
	Listen      string `json:"listen"`
	Cert        string `json:"cert,omitempty"`
	Key         string `json:"key,omitempty"`
	Proxy       bool   `json:"proxy"`
	Env         string `json:"env"`
	Label       string `json:"label"`
	Fingerprint string `json:"fingerprint"`
	Gateway     string `json:"gateway"`
}

func (cfg webConfig) validate() error {
	origin, e := url.Parse(cfg.Origin)
	if e != nil || origin.Scheme != "https" || origin.Hostname() == "" || origin.User != nil || cfg.Origin != "https://"+origin.Host || len(cfg.Origin) >= 300 {
		return errors.New("请填写 HTTPS 入口，只保留域名和端口")
	}
	host, port, e := net.SplitHostPort(cfg.Listen)
	ip := net.ParseIP(host)
	if e != nil || ip == nil || idOf(port) <= 0 || idOf(port) > 65535 {
		return errors.New("监听地址需要包含 IP 和端口")
	}
	if cfg.Proxy {
		if !ip.IsLoopback() || cfg.Cert != "" || cfg.Key != "" {
			return errors.New("HTTPS 反向代理只能回源到本机环回地址")
		}
	} else {
		if cfg.Cert == "" || cfg.Key == "" {
			return errors.New("直接访问需要受手机信任的 TLS 证书和私钥文件")
		}
		cert, e := tls.LoadX509KeyPair(cfg.Cert, cfg.Key)
		if e != nil {
			return errors.New("无法读取证书或私钥，请核对路径和权限")
		}
		if cert.Leaf == nil || cert.Leaf.VerifyHostname(origin.Hostname()) != nil {
			return errors.New("证书与访问域名不匹配")
		}
		if time.Now().Before(cert.Leaf.NotBefore) || time.Now().After(cert.Leaf.NotAfter) {
			return errors.New("证书不在有效期内")
		}
	}
	if !validID(cfg.Env) || len(cfg.Fingerprint) != 64 || len(cfg.Gateway) != 64 {
		return errIdentity
	}
	return nil
}

type gateway struct {
	cfg       webConfig
	dir       string
	mu        sync.Mutex
	limit     map[string]bucket
	locks     [64]sync.Mutex
	transfers chan struct{}
	requests  chan struct{}
}
type bucket struct {
	start time.Time
	n     int
}

func newGateway(dir string, cfg webConfig) *gateway {
	return &gateway{dir: dir, cfg: cfg, limit: make(map[string]bucket), transfers: make(chan struct{}, 3), requests: make(chan struct{}, 9)}
}
func (g *gateway) allow(key string, n int, duration time.Duration) bool {
	g.mu.Lock()
	defer g.mu.Unlock()
	now := time.Now()
	cur := g.limit[key]
	if now.Sub(cur.start) > duration {
		if len(g.limit) > 2048 {
			for k, v := range g.limit {
				if now.Sub(v.start) > time.Minute {
					delete(g.limit, k)
				}
			}
			if len(g.limit) > 2048 {
				return false
			}
		}
		cur = bucket{start: now}
	}
	cur.n++
	g.limit[key] = cur
	return cur.n <= n
}

func security(w http.ResponseWriter) {
	h := w.Header()
	h.Set("X-Content-Type-Options", "nosniff")
	h.Set("Referrer-Policy", "no-referrer")
	h.Set("Cache-Control", "no-store")
	h.Set("X-Frame-Options", "DENY")
	h.Set("Cross-Origin-Resource-Policy", "same-origin")
	h.Set("Permissions-Policy", "geolocation=(), microphone=(), camera=(self)")
	h.Set("Content-Security-Policy", "default-src 'none'; base-uri 'none'; frame-ancestors 'none'; frame-src 'self'; form-action 'none'; script-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data: blob:; font-src 'self'; manifest-src 'self'; connect-src 'self'; worker-src 'self'; object-src 'none'")
}
func answer(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json; charset=utf-8")
	w.WriteHeader(status)
	json.NewEncoder(w).Encode(v)
}
func reject(w http.ResponseWriter, code int, what string) { answer(w, code, object{"error": what}) }
func parse(w http.ResponseWriter, r *http.Request, target any) bool {
	typ, _, _ := mime.ParseMediaType(r.Header.Get("Content-Type"))
	if typ != "application/json" {
		reject(w, 415, "需要 JSON 请求")
		return false
	}
	dec := json.NewDecoder(http.MaxBytesReader(w, r.Body, 128<<10))
	dec.DisallowUnknownFields()
	if dec.Decode(target) != nil || dec.Decode(&struct{}{}) != io.EOF {
		reject(w, 400, "参数错误")
		return false
	}
	return true
}
func asset(w http.ResponseWriter, filename string) {
	data, e := assets.ReadFile("web/" + filename)
	if e != nil {
		reject(w, 404, "资源不存在")
		return
	}
	// 图标随页面首帧到达，避免移动端频繁更新选择器时反复请求外部 SVG。
	if filename == "index.html" {
		icons, err := assets.ReadFile("web/vendor/picker-icons.svg")
		if err == nil {
			data = []byte(strings.Replace(string(data), "<!--picker-icons-->", string(icons), 1))
		}
	}
	typ := mime.TypeByExtension(path.Ext(filename))
	if typ == "" {
		typ = "application/octet-stream"
	}
	w.Header().Set("Content-Type", typ)
	w.Write(data)
}
func (g *gateway) prefix() string { return "/e/" + g.cfg.Env + "/" }
func (g *gateway) cookie(w http.ResponseWriter, value string, forget bool) {
	c := &http.Cookie{Name: "__Secure-rcode-" + g.cfg.Env, Value: value, Path: g.prefix(), Secure: true, HttpOnly: true, SameSite: http.SameSiteStrictMode, MaxAge: 30 * 86400}
	if forget {
		c.MaxAge = -1
	}
	http.SetCookie(w, c)
}
func (g *gateway) check(w http.ResponseWriter, r *http.Request, kind string) (*core, string) {
	cookie, err := r.Cookie("__Secure-rcode-" + g.cfg.Env)
	if err != nil || len(cookie.Value) != 64 {
		reject(w, 401, "请重新配对")
		return nil, ""
	}
	c, e := connect(g.dir, kind, cookie.Value, g.cfg.Env, g.cfg.Origin)
	if e != nil {
		if errors.Is(e, unauthorized) {
			reject(w, 401, "授权无效或已撤销")
		} else {
			reject(w, 503, "工作主机离线")
		}
		return nil, ""
	}
	if c.ready.S3 != g.cfg.Fingerprint {
		c.Close()
		reject(w, 409, "环境身份已变更")
		return nil, ""
	}
	return c, cookie.Value
}

func (g *gateway) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	security(w)
	if "https://"+r.Host != g.cfg.Origin || g.cfg.Proxy && r.Header.Get("X-Forwarded-Proto") != "https" || !g.cfg.Proxy && r.TLS == nil {
		reject(w, 421, "入口或证书配置不匹配")
		return
	}
	if origin := r.Header.Get("Origin"); origin != "" && origin != g.cfg.Origin {
		reject(w, 403, "来源不匹配")
		return
	}
	pathname := r.URL.Path
	if r.Method == "GET" {
		switch pathname {
		case "/":
			asset(w, "index.html")
			return
		case "/app.js", "/usage.js", "/usage.css", "/slide.js", "/gestures.js", "/slide-glass.js", "/mobile.js", "/visual.js", "/chat-visual.js", "/chat-work.js", "/chat-work.css", "/chat.js", "/workspace.js", "/navigation.js", "/conversation.js", "/composer-picker.js", "/composer-picker.css", "/vendor/picker-icons.svg", "/chat-files.js", "/chat-images.js", "/markdown.js", "/preferences.js", "/wallpaper.js", "/wallpaper.css", "/wallpaper-light.svg", "/wallpaper-dark.svg", "/mobile.css", "/style.css", "/icon.svg", "/icon.png", "/app.webmanifest", "/vendor/xterm.js", "/vendor/addon-fit.js", "/vendor/xterm.css":
			asset(w, pathname[1:])
			return
		case "/.well-known/rcode/environment":
			answer(w, 200, object{"environment": g.cfg.Env, "fingerprint": g.cfg.Fingerprint, "label": g.cfg.Label, "protocol": 1, "version": version, "proxy": g.cfg.Proxy})
			return
		}
	}
	if r.Header.Get("Origin") != g.cfg.Origin && r.Method != "GET" {
		reject(w, 403, "来源不匹配")
		return
	}
	if site := r.Header.Get("Sec-Fetch-Site"); site != "" && site != "same-origin" {
		reject(w, 403, "只能从本机页面操作")
		return
	}
	if pathname == g.prefix()+"v1/stream" && r.Method == "GET" {
		if r.Header.Get("Origin") != g.cfg.Origin || r.Header.Get("Sec-WebSocket-Protocol") != "rcode.v1" {
			reject(w, 403, "请刷新网页")
			return
		}
		g.stream(w, r)
		return
	}
	if !g.visualFrame(r) && (r.Header.Get("X-RCode-Environment") != g.cfg.Env || r.Header.Get("X-RCode-Client") != "1") {
		reject(w, 409, "环境或版本不匹配，请刷新")
		return
	}
	select {
	case g.requests <- struct{}{}:
		defer func() { <-g.requests }()
	default:
		reject(w, 429, "连接繁忙，请稍候")
		return
	}
	if (pathname == "/v1/pair/claim" || pathname == "/v1/pair/complete") && r.Method == "POST" {
		g.pair(w, r)
		return
	}
	op, ok := strings.CutPrefix(pathname, g.prefix()+"v1/")
	if !ok {
		reject(w, 404, "未知入口")
		return
	}
	if g.visualFrame(r) || op == "threads" || op == "projects" || strings.HasPrefix(op, "threads/") && strings.HasSuffix(op, "/items") || strings.HasSuffix(op, "/changes") {
		g.snapshot(w, r, op)
		return
	}
	c, token := g.check(w, r, "check")
	if c == nil {
		return
	}
	defer c.Close()
	c.SetDeadline(time.Now().Add(8 * time.Second))
	ready := c.ready
	switch {
	case op == "session" && r.Method == "GET":
		g.cookie(w, token, false)
		answer(w, 200, session(ready))
	case op == "session" && r.Method == "DELETE":
		_, e := c.request(command("logout"))
		if e != nil {
			reject(w, 503, "注销未确认")
			return
		}
		g.cookie(w, "", true)
		answer(w, 200, object{"ok": true})
	case op == "activity" && r.Method == "POST":
		if e := c.send(command("touch")); e != nil {
			reject(w, 503, "主机未响应")
			return
		}
		g.cookie(w, token, false)
		answer(w, 200, object{"ok": true})
	case strings.HasPrefix(op, "requests/") && r.Method == "GET":
		id := strings.TrimPrefix(op, "requests/")
		if !validID(id) {
			reject(w, 400, "请求号无效")
			return
		}
		ack, err := c.request(msg{Kind: CMD_REMOTE, S1: "status", S2: id})
		if err != nil {
			reject(w, 503, "暂时无法核对")
			return
		}
		answer(w, 200, remoteEvent(ack))
	case strings.HasPrefix(op, "workspaces/") && r.Method == "GET":
		g.workspace(w, r, c, op)
	case strings.HasPrefix(op, "threads/") && strings.HasSuffix(op, "/attachment") && r.Method == "GET":
		g.messageFile(w, r, c, op)
	case op == "uploads" || strings.HasPrefix(op, "uploads/"):
		g.upload(w, r, c, op)
	default:
		reject(w, 404, "不支持该操作")
	}
}

func session(r msg) object {
	return object{"environment": r.S2, "fingerprint": r.S3, "device": r.S4, "project": number(r.Project), "role": r.I1, "epoch": decimal(r.Ver), "revision": decimal(r.Base), "maxUpload": maxUpload, "platform": runtime.GOOS, "terminalView": r.Seq == 1 || r.I1 == 2}
}

func (g *gateway) pair(w http.ResponseWriter, r *http.Request) {
	addr, _, _ := net.SplitHostPort(r.RemoteAddr)
	claim := strings.HasSuffix(r.URL.Path, "/claim")
	if claim && !g.allow("claim/"+addr, 18, time.Minute) || !claim && !g.allow("complete/"+addr, 150, time.Minute) {
		reject(w, 429, "核对次数过多，请稍后再试")
		return
	}
	var v struct{ Secret, Ticket, Name string }
	if !parse(w, r, &v) {
		return
	}
	m := command("complete")
	m.S2 = v.Ticket
	if claim {
		m = command("claim")
		m.S2 = v.Secret
		m.S3 = strings.TrimSpace(v.Name)
		if m.S3 == "" || len(m.S3) > 128 || strings.ContainsAny(m.S3, "\r\n\x00") {
			reject(w, 400, "请填写设备名称")
			return
		}
	}
	if len(m.S2) != 64 {
		reject(w, 400, "邀请信息无效")
		return
	}
	c, e := connect(g.dir, "pair", g.cfg.Gateway, g.cfg.Env, g.cfg.Origin)
	if e != nil {
		reject(w, 503, "主机不在线或尚未开放手机访问")
		return
	}
	defer c.Close()
	c.SetDeadline(time.Now().Add(5 * time.Second))
	got, e := c.request(m)
	if e != nil {
		reject(w, 503, "主机未响应")
		return
	}
	switch got.S1 {
	case "claimed":
		answer(w, 200, object{"status": "claimed", "ticket": got.S2, "code": got.S3, "role": got.I1, "allProjects": got.Project == 0, "expires": got.Ver})
	case "paired":
		g.cookie(w, got.S2, false)
		answer(w, 200, object{"status": "paired", "role": got.I1})
	case "waiting":
		answer(w, 200, object{"status": "waiting"})
	case "used":
		reject(w, 409, "邀请已使用或已被新邀请替换")
	case "expired":
		reject(w, 410, "邀请已过期，请重新生成")
	case "rejected":
		reject(w, 403, "主机已拒绝这次配对")
	default:
		reject(w, 403, "无法完成配对")
	}
}

func server(handler http.Handler) *http.Server {
	return &http.Server{Handler: handler, ReadHeaderTimeout: 5 * time.Second, ReadTimeout: 40 * time.Second, WriteTimeout: 40 * time.Second, IdleTimeout: 60 * time.Second, MaxHeaderBytes: 16384, ErrorLog: log.New(io.Discard, "", 0)}
}

func gatewayControl(dir string) string { return strings.TrimSuffix(endpoint(dir), ".sock") + ".web" }
func gatewayCommand(dir, op string) (string, error) {
	c, e := net.DialTimeout("unix", gatewayControl(dir), time.Second)
	if e != nil {
		return "", e
	}
	defer c.Close()
	c.SetDeadline(time.Now().Add(3 * time.Second))
	if _, e = c.Write([]byte(op)); e != nil {
		return "", e
	}
	b, e := io.ReadAll(io.LimitReader(c, 256))
	return string(b), e
}

func serveGateway(dir string) error {
	var cfg webConfig
	if e := loadJSON(private(dir, "gateway.json"), &cfg); e != nil {
		return e
	}
	if e := cfg.validate(); e != nil {
		return e
	}
	gate, e := lock(private(dir, "gateway.lock"))
	if e != nil {
		return errors.New("手机入口已在运行")
	}
	defer gate.Close()
	listener, e := net.Listen("tcp", cfg.Listen)
	if e != nil {
		return e
	}
	defer listener.Close()
	if !cfg.Proxy {
		listener = tls.NewListener(listener, &tls.Config{MinVersion: tls.VersionTLS12, GetCertificate: func(_ *tls.ClientHelloInfo) (*tls.Certificate, error) {
			cert, e := tls.LoadX509KeyPair(cfg.Cert, cfg.Key)
			return &cert, e
		}})
	}
	g := newGateway(dir, cfg)
	broker, e := connect(dir, "pair", cfg.Gateway, cfg.Env, cfg.Origin)
	if e != nil {
		return e
	}
	defer broker.Close()
	if broker.ready.S3 != cfg.Fingerprint {
		return errIdentity
	}
	ctl, e := localListen(gatewayControl(dir))
	if e != nil {
		return e
	}
	defer ctl.Close()
	ctx, cancel := signal.NotifyContext(context.Background(), os.Interrupt, syscall.SIGTERM)
	defer cancel()
	go func() {
		for {
			c, e := ctl.Accept()
			if e != nil {
				return
			}
			c.SetDeadline(time.Now().Add(time.Second))
			var b [32]byte
			n, _ := c.Read(b[:])
			if string(b[:n]) == "stop" {
				cancel()
			}
			fmt.Fprint(c, cfg.Env)
			c.Close()
		}
	}()
	s := server(g)
	go func() { <-ctx.Done(); s.Close() }()
	go g.sweep(ctx)
	if e = s.Serve(listener); e != http.ErrServerClosed {
		return e
	}
	return nil
}
