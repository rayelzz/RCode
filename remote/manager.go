// 短时本机管理页。一次性密钥只在地址片段中出现，和手机站点没有共享监听或 Cookie。
package main

import (
	"context"
	"crypto/subtle"
	"errors"
	"fmt"
	"net"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"sync"
	"time"
)

type manager struct {
	dir, address, mode, env string
	mu                      sync.Mutex
	nonce, session          string
	last                    time.Time
}

func (m *manager) operation(ctx context.Context, v control) (any, error) {
	switch v.Op {
	case "list":
		list, e := routes(m.dir)
		if e != nil {
			return nil, e
		}
		windows := map[string]windowState{}
		for _, r := range list {
			if state, e := contact(m.dir, r.Env, "status", ""); e == nil {
				windows[r.Env] = state
			}
		}
		return object{"mode": m.mode, "env": m.env, "routes": list, "aliases": aliases(), "windows": windows, "version": version}, nil
	case "probe", "connect":
		r := v.Route
		if !r.valid() {
			return nil, errors.New("请输入 SSH 别名或用户@主机")
		}
		if r.Env != "" {
			prev, e := loadRoute(m.dir, r.Env)
			if e != nil {
				return nil, e
			}
			r.Fingerprint = prev.Fingerprint
		}
		if v.Op == "probe" {
			return r.probe(ctx)
		}
		return r.start(ctx, v.Mode, v.Source)
	case "local":
		return object{"ok": true}, openLocal(m.dir)
	case "disconnect", "retry", "focus":
		return contact(m.dir, v.Env, v.Op, "")
	case "remove":
		if _, e := loadRoute(m.dir, v.Env); e != nil {
			return nil, e
		}
		if _, e := contact(m.dir, v.Env, "status", ""); e == nil {
			return nil, errors.New("请先断开这个环境的窗口")
		}
		if e := os.Remove(private(m.dir, "routes", v.Env+".json")); e != nil {
			return nil, e
		}
		// 用户明确移除环境才清理本机窗口缓存，不操作目标主机。
		if e := os.RemoveAll(windowDir(m.dir, v.Env)); e != nil {
			return nil, e
		}
		return object{"ok": true}, recent(m.dir)
	case "open":
		if v.Path != "" && (!filepath.IsAbs(v.Path) || len(v.Path) >= 4096) {
			return nil, errors.New("请选择主机目录")
		}
		return object{"ok": true}, openWindow(m.dir, v.Env, v.Path)
	case "rename":
		r, e := loadRoute(m.dir, v.Env)
		if e != nil {
			return nil, e
		}
		r.Label = strings.TrimSpace(v.Label)
		if r.Label == "" || strings.ContainsAny(r.Label, "\r\n") {
			return nil, errors.New("请输入主机名称")
		}
		return r, saveRoute(m.dir, r)
	}
	if v.Env == "" {
		if v.Op == "folders" || v.Op == "stop" {
			return nil, invalid
		}
		return hostOperation(ctx, m.dir, v)
	}
	r, e := loadRoute(m.dir, v.Env)
	if e != nil {
		return nil, e
	}
	return r.control(ctx, v)
}
func (m *manager) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	security(w)
	if r.Host != m.address || (r.Header.Get("Origin") != "" && r.Header.Get("Origin") != "http://"+m.address) {
		reject(w, 403, "只允许本机访问")
		return
	}
	if r.Method == "GET" {
		switch r.URL.Path {
		case "/":
			asset(w, "manage.html")
		case "/manage.js", "/manage.css", "/icon.svg":
			asset(w, r.URL.Path[1:])
		default:
			reject(w, 404, "未知页面")
		}
		return
	}
	if r.Method != "POST" || r.Header.Get("Origin") != "http://"+m.address {
		reject(w, 403, "来源不匹配")
		return
	}
	key := strings.TrimPrefix(r.Header.Get("Authorization"), "Bearer ")
	m.mu.Lock()
	now := time.Now()
	if r.URL.Path == "/enter" && m.nonce != "" && now.Sub(m.last) < 90*time.Second && subtle.ConstantTimeCompare([]byte(m.nonce), []byte(key)) == 1 {
		m.nonce = ""
		m.session = random(32)
		token := m.session
		m.last = now
		m.mu.Unlock()
		answer(w, 200, object{"token": token})
		return
	}
	valid := m.session != "" && now.Sub(m.last) < 20*time.Minute && subtle.ConstantTimeCompare([]byte(key), []byte(m.session)) == 1
	if valid {
		m.last = now
	}
	m.mu.Unlock()
	if !valid || r.URL.Path != "/control" {
		reject(w, 401, "管理页面已失效，请从桌面重新打开")
		return
	}
	var v control
	if !parse(w, r, &v) {
		return
	}
	ctx, cancel := context.WithTimeout(r.Context(), 170*time.Second)
	defer cancel()
	out, e := m.operation(ctx, v)
	if e != nil {
		reject(w, 400, e.Error())
		return
	}
	answer(w, 200, out)
}

func manage(dir, mode string, noOpen bool) error {
	l, e := net.Listen("tcp", "127.0.0.1:0")
	if e != nil {
		return e
	}
	defer l.Close()
	m := &manager{dir: dir, mode: mode, env: os.Getenv("RCODE_REMOTE_ENV"), address: l.Addr().String(), nonce: random(32), last: time.Now()}
	link := "http://" + m.address + "/#" + m.nonce
	s := server(m)
	s.WriteTimeout = 180 * time.Second
	if !noOpen {
		opener := "xdg-open"
		if runtime.GOOS == "darwin" {
			opener = "/usr/bin/open"
		}
		c := exec.Command(opener, link)
		if e = c.Start(); e != nil {
			return e
		}
		c.Process.Release()
	} else {
		fmt.Println(link)
	}
	go func() {
		tick := time.NewTicker(20 * time.Second)
		defer tick.Stop()
		for range tick.C {
			m.mu.Lock()
			expired := time.Since(m.last) > 20*time.Minute || m.nonce != "" && time.Since(m.last) > 90*time.Second
			m.mu.Unlock()
			if expired {
				s.Close()
				return
			}
		}
	}()
	if e = s.Serve(l); e != http.ErrServerClosed {
		return e
	}
	return nil
}
