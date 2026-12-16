// 每个环境的窗口只有一个本机入口。窗口状态和待核对记录留在这台电脑，工作主机令牌留在 SSH 的另一端。
package main

import (
	"context"
	"crypto/subtle"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"sync"
	"time"
)

type pending struct {
	Thread      int64
	Project     int64
	Kind        int
	Text, Files string
	Serial      uint64
}
type window struct {
	dir           string
	route         Route
	token, device string
	ui            *core
	mu            sync.Mutex
	child         *exec.Cmd
	active        bool
	attention     string
	state         string
	retry         bool
	synced        int64
	pending       map[string]pending
	cancel        context.CancelFunc
}
type windowState struct {
	Online bool   `json:"online"`
	Label  string `json:"label"`
	Detail string `json:"detail"`
	Last   int64  `json:"last"`
	Error  string `json:"error,omitempty"`
}

func windowDir(dir, env string) string { return private(dir, "windows", env) }
func controller(dir string) string     { return strings.TrimSuffix(endpoint(dir), ".sock") + ".ctl" }

func contact(dir, env, op, path string) (windowState, error) {
	var state windowState
	if !validID(env) {
		return state, errIdentity
	}
	conn, e := net.DialTimeout("unix", controller(windowDir(dir, env)), time.Second)
	if e != nil {
		return state, e
	}
	defer conn.Close()
	conn.SetDeadline(time.Now().Add(3 * time.Second))
	if e = json.NewEncoder(conn).Encode([]string{op, path}); e != nil {
		return state, e
	}
	e = json.NewDecoder(conn).Decode(&state)
	if e == nil && state.Error != "" {
		e = errors.New(state.Error)
	}
	return state, e
}

func localListen(name string) (net.Listener, error) {
	if e := os.MkdirAll(filepath.Dir(name), 0700); e != nil {
		return nil, e
	}
	if st, e := os.Lstat(name); e == nil {
		if st.Mode()&os.ModeSocket == 0 {
			return nil, errors.New("本地端点被占用")
		}
		if err := os.Remove(name); err != nil {
			return nil, err
		}
	}
	l, e := net.Listen("unix", name)
	if e == nil {
		e = os.Chmod(name, 0600)
	}
	return l, e
}

func (w *window) manage(l net.Listener) {
	for {
		c, e := l.Accept()
		if e != nil {
			return
		}
		c.SetDeadline(time.Now().Add(2 * time.Second))
		var req [2]string
		if json.NewDecoder(io.LimitReader(c, 8192)).Decode(&req) != nil {
			c.Close()
			continue
		}
		w.mu.Lock()
		state := windowState{Online: w.active, Label: w.route.Label, Detail: w.state, Last: w.synced}
		ui := w.ui
		switch req[0] {
		case "disconnect":
			if ui != nil {
				ui.send(msg{Kind: EV_BYE})
			}
		case "retry":
			w.retry = true
			if w.cancel != nil {
				w.cancel()
			}
		case "focus", "project":
			if req[0] == "project" && !filepath.IsAbs(req[1]) {
				state.Error = "需要主机上的完整路径"
				break
			}
			if ui != nil && w.active {
				if req[0] == "project" {
					ui.send(msg{Kind: EV_REMOTE, S1: "trust", S2: req[1]})
				}
				ui.send(msg{Kind: EV_RAISE})
			} else if req[0] == "project" {
				w.attention = req[1]
			}
		}
		w.mu.Unlock()
		json.NewEncoder(c).Encode(state)
		c.Close()
	}
}

func desktop(dir string, r Route, exe, project string) error {
	if old, e := contact(dir, r.Env, "focus", ""); e == nil && old.Label != "" {
		if project != "" {
			_, e = contact(dir, r.Env, "project", project)
		}
		return e
	}
	path := windowDir(dir, r.Env)
	gate, e := lock(filepath.Join(path, "run", "window.lock"))
	if e != nil {
		return errors.New("此环境的窗口已打开")
	}
	defer gate.Close()
	token := random(32)
	if e = writePrivate(filepath.Join(path, "run", "core.token"), []byte(token)); e != nil {
		return e
	}
	file := filepath.Join(path, "device")
	data, err := os.ReadFile(file)
	if os.IsNotExist(err) {
		data = []byte(random(16))
		if e = writePrivate(file, data); e != nil {
			return e
		}
	}
	if !validID(string(data)) {
		return errIdentity
	}
	w := &window{dir: path, route: r, token: token, device: string(data), attention: project, pending: map[string]pending{}}
	if e = loadJSON(filepath.Join(path, "pending.json"), &w.pending); e != nil && !os.IsNotExist(e) {
		return errors.New("无法读取待核对记录")
	}
	l, e := localListen(endpoint(path))
	if e != nil {
		return e
	}
	defer l.Close()
	ctl, e := localListen(controller(path))
	if e != nil {
		return e
	}
	defer ctl.Close()
	w.child = exec.Command(exe)
	w.child.Env = append(os.Environ(), "RCODE_DATA_DIR="+path, "RCODE_LOCAL_DATA="+dir, "RCODE_REMOTE_ENV="+r.Env,
		"RCODE_REMOTE_LABEL="+r.Label, "RCODE_REMOTE_MANAGER="+executable(), "YCODE_LINK=socket", "YCODE_NO_TRAY=1")
	w.child.Stdout, w.child.Stderr = os.Stdout, os.Stderr
	if e = w.child.Start(); e != nil {
		return e
	}
	go w.manage(ctl)
	done := make(chan struct{})
	go func() { defer close(done); w.accept(l) }()
	err = w.child.Wait()
	l.Close()
	w.mu.Lock()
	if w.cancel != nil {
		w.cancel()
	}
	if w.ui != nil {
		w.ui.Close()
	}
	w.mu.Unlock()
	select {
	case <-done:
	case <-time.After(2 * time.Second):
	}
	return err
}

func (w *window) accept(l net.Listener) {
	delay := time.Duration(0)
	for {
		conn, e := l.Accept()
		if e != nil {
			return
		}
		conn.SetReadDeadline(time.Now().Add(6 * time.Second))
		h, e := readMsg(conn)
		if e != nil || h.Kind != CMD_HELLO || subtle.ConstantTimeCompare([]byte(h.S1), []byte(w.token)) != 1 {
			conn.Close()
			continue
		}
		conn.SetReadDeadline(time.Time{})
		c := &core{Conn: conn}
		ctx, cancel := context.WithCancel(context.Background())
		w.mu.Lock()
		w.ui = c
		w.cancel = cancel
		interactive := delay == 0 || w.retry
		w.retry = false
		w.state = "正在核对工作主机"
		w.mu.Unlock()
		if !interactive {
			select {
			case <-ctx.Done():
			case <-time.After(delay):
			}
		}
		e = w.stream(ctx, c, interactive)
		cancel()
		w.mu.Lock()
		if w.active {
			delay = 0
		}
		w.active = false
		w.ui = nil
		w.cancel = nil
		w.state = "连接中断，正在重连"
		if errors.Is(e, errIdentity) || errors.Is(e, incompatible) {
			w.state = e.Error()
			c.send(msg{Kind: EV_TOAST, I1: 2, S1: e.Error()})
		}
		w.mu.Unlock()
		c.Close()
		if delay == 0 {
			delay = 500 * time.Millisecond
		} else {
			delay = min(15*time.Second, 2*delay)
		}
	}
}

type shellKey struct {
	root int64
	slot int
}
type lease struct {
	gen      int
	key, seq uint64
	waiting  bool
	input    []msg
}
type exchange struct {
	w       *window
	ui      *core
	p       *peer
	guards  map[int64]string
	shells  map[shellKey]*lease
	saves   map[string]msg
	uploads chan struct{}
	tools   *core
}

func (w *window) stream(ctx context.Context, ui *core, interactive bool) error {
	ctx, cancel := context.WithCancel(ctx)
	defer cancel()
	p, e := w.route.openPeer(ctx, w.device, "bridge", interactive)
	if e != nil {
		return e
	}
	defer p.close()
	x := exchange{w: w, ui: ui, p: p, guards: map[int64]string{}, shells: map[shellKey]*lease{}, saves: map[string]msg{}, uploads: make(chan struct{}, 3)}
	defer func() {
		if x.tools != nil {
			x.tools.Close()
		}
	}()
	commands := make(chan msg, 32)
	events := make(chan msg, 32)
	defer func() {
		for _, unsure := range x.saves {
			ui.send(unsure)
		}
	}()
	go func() {
		defer close(commands)
		for {
			m, e := ui.next()
			if e != nil {
				return
			}
			select {
			case commands <- m:
			case <-ctx.Done():
				return
			}
		}
	}()
	go func() {
		defer close(events)
		for {
			b, e := readPacket(p.out)
			if e != nil {
				return
			}
			m, e := decode(b)
			if e != nil || m.Kind <= EV_NONE || m.Kind >= EV_KINDS {
				return
			}
			select {
			case events <- m:
			case <-ctx.Done():
				return
			}
		}
	}()
	timeout := time.NewTimer(25 * time.Second)
	defer timeout.Stop()
	for {
		select {
		case <-ctx.Done():
			return ctx.Err()
		case <-timeout.C:
			return errOffline
		case m, ok := <-commands:
			if !ok {
				return io.EOF
			}
			if e := x.outgoing(ctx, m); e != nil {
				return e
			}
		case m, ok := <-events:
			if !ok {
				return errOffline
			}
			timeout.Reset(35 * time.Second)
			if e := x.incoming(m); e != nil {
				return e
			}
		}
	}
}

func (x *exchange) send(m msg) error { return writePacket(x.p.in, m.encode()) }
func fileKey(m msg) string           { return number(m.Thread) + "\n" + m.S1 }
func (x *exchange) savePending() error {
	return saveJSON(filepath.Join(x.w.dir, "pending.json"), x.w.pending)
}
func (x *exchange) recover(p pending, reason string) error {
	if p.Kind == CMD_FORK {
		x.ui.send(msg{Kind: EV_FORKED, Thread: p.Thread, Ver: p.Serial, S1: reason})
	} else if p.Text != "" {
		x.ui.send(msg{Kind: EV_REMOTE, S1: "draft", S2: p.Text, S3: p.Files, Project: p.Project, Thread: p.Thread})
	}
	return x.ui.send(msg{Kind: EV_TOAST, I1: 2, S1: reason})
}
func (x *exchange) incoming(m msg) error {
	w := x.w
	switch m.Kind {
	case EV_HELLO:
		if m.I1 != protocolVersion {
			return incompatible
		}
		if data, e := os.ReadFile(filepath.Join(w.dir, "window.json")); e == nil {
			if e = x.ui.send(msg{Kind: EV_UI_STATE, S1: string(data)}); e != nil {
				return e
			}
		}
		if e := x.ui.send(m); e != nil {
			return e
		}
		w.mu.Lock()
		w.active = true
		w.state = "已连接"
		w.synced = time.Now().Unix()
		path := w.attention
		w.attention = ""
		w.mu.Unlock()
		if path != "" {
			x.ui.send(msg{Kind: EV_REMOTE, S1: "trust", S2: path})
		}
		for key := range w.pending {
			if e := x.send(msg{Kind: CMD_REMOTE, S1: "status", S2: key}); e != nil {
				return e
			}
		}
		return nil
	case EV_PONG:
		w.mu.Lock()
		w.synced = time.Now().Unix()
		w.mu.Unlock()
	case EV_BYE:
		return errOffline
	case EV_FILE_SAVED:
		delete(x.saves, fileKey(m))
	case EV_REMOTE:
		switch m.S1 {
		case "state":
			x.guards[m.Thread] = m.S2
		case "ack":
			p, exists := w.pending[m.S2]
			if exists {
				delete(w.pending, m.S2)
				if e := x.savePending(); e != nil {
					return e
				}
			}
			if m.S3 == "accepted" || m.S3 == "queued" {
				if exists && p.Kind == CMD_FORK {
					return x.ui.send(msg{Kind: EV_FORKED, Thread: p.Thread, Base: uint64(m.Thread), Ver: p.Serial})
				}
				return nil
			}
			reason := "远端拒绝了操作，请检查当前工作主机和权限"
			switch m.S3 {
			case "stale", "resolved":
				reason = "会话、模型或审批已更新，请确认后再操作"
			case "unknown", "missing":
				reason = "无法确认上次操作，请查看最新消息或更改。没有自动重发"
			}
			return x.recover(p, reason)
		case "lease", "released":
			if s := x.shells[shellKey{m.Thread, m.I3}]; s != nil {
				if m.S1 == "released" {
					s.key = 0
					s.waiting = false
					s.input = nil
					return x.ui.send(msg{Kind: EV_TOAST, I1: 0, S1: "终端已由其他设备接管。再次输入可取回控制权"})
				}
				if m.Seq != s.gen {
					return nil
				}
				s.waiting = false
				s.key = m.Ver
				s.seq = 0
				for _, key := range s.input {
					if e := x.input(key, s); e != nil {
						return e
					}
				}
				s.input = nil
			}
		}
		return nil
	case EV_RAISE, EV_SETTINGS, EV_UI_STATE, EV_TOOLBOX, EV_AGENT_AUTH, EV_LINK:
		return nil
	}
	return x.ui.send(m)
}

func (x *exchange) input(m msg, s *lease) error {
	s.seq++
	m.Seq, m.Ver, m.Base = s.gen, s.key, s.seq
	return x.send(m)
}
func (x *exchange) outgoing(ctx context.Context, m msg) error {
	w := x.w
	switch m.Kind {
	case CMD_BYE, CMD_QUIT:
		x.send(msg{Kind: CMD_BYE})
		return io.EOF
	case CMD_HELLO:
		return incompatible
	case CMD_UI_STATE_SAVE:
		return writePrivate(filepath.Join(w.dir, "window.json"), []byte(m.S1))
	case CMD_TOOLBOX:
		return x.localTool(m)
	case CMD_SETTINGS_SET, CMD_UPDATE, CMD_RAISE, CMD_REVEAL, CMD_AGENT_ACCOUNT, CMD_AGENT_AUTH, CMD_PROVIDER_MODELS:
		return nil
	case CMD_PING, CMD_SUB, CMD_UNSUB, CMD_TERM_ACK, CMD_TERM_DETACH, CMD_HTML_THEME:
		return x.send(m)
	case CMD_REMOTE:
		if m.S1 == "recent" {
			data, _ := os.ReadFile(private(dataDir(), "recent.json"))
			return x.ui.send(msg{Kind: EV_REMOTE, S1: "recent", S2: string(data)})
		}
		if m.S1 == "upload" && filepath.IsAbs(m.S2) {
			select {
			case x.uploads <- struct{}{}:
				go func() {
					defer func() { <-x.uploads }()
					child, cancel := context.WithTimeout(ctx, 3*time.Minute)
					defer cancel()
					dest, e := w.route.put(child, w.device, m.S2)
					reply := msg{Kind: EV_ATTACHED, Project: m.Project, Thread: m.Thread, Seq: m.Seq, S1: dest}
					if e != nil {
						reply.S2 = "上传未完成，请重新选择附件。" + e.Error()
					}
					x.ui.send(reply)
				}()
			default:
				return x.ui.send(msg{Kind: EV_ATTACHED, Project: m.Project, Thread: m.Thread, Seq: m.Seq, S2: "正在上传其他文件，请稍后再选"})
			}
		}
		return nil
	case CMD_TERM_OPEN:
		x.shells[shellKey{m.Thread, m.I3}] = &lease{gen: m.Seq}
	case CMD_TERM_INPUT, CMD_TERM_RESIZE:
		s := x.shells[shellKey{m.Thread, m.I3}]
		if s == nil {
			return nil
		}
		if s.key != 0 {
			return x.input(m, s)
		}
		if m.Kind == CMD_TERM_RESIZE {
			return nil
		}
		if len(s.input) < 32 {
			s.input = append(s.input, m)
		}
		if s.waiting {
			return nil
		}
		s.waiting = true
		return x.send(msg{Kind: CMD_REMOTE, S1: "claim", Thread: m.Thread, I3: m.I3, Seq: s.gen})
	case CMD_SAVE_FILE:
		key := fileKey(m)
		if _, saving := x.saves[key]; saving || m.present&(1<<2) == 0 {
			return x.ui.send(msg{Kind: EV_FILE_SAVED, Thread: m.Thread, S1: m.S1, S2: "文件版本未确认，请先与远端内容比较"})
		}
		m.S3 = sum([]byte(m.S3))
		x.saves[key] = msg{Kind: EV_FILE_SAVED, Thread: m.Thread, S1: m.S1, S2: "连接已断开，未确认保存。请重新比较主机上的文件"}
	}
	id := random(16)
	switch m.Kind {
	case CMD_PROMPT, CMD_NEW_THREAD, CMD_FORK, CMD_PERMISSION, CMD_CANCEL, CMD_SET_AGENT, CMD_SAVE_FILE, CMD_GIT_COMMIT, CMD_GIT_PUSH:
		p := pending{Kind: m.Kind, Project: m.Project, Thread: m.Thread, Serial: m.Ver}
		if m.Kind == CMD_PROMPT {
			p.Text, p.Files = m.S1, m.S2
		}
		if m.Kind == CMD_NEW_THREAD {
			p.Text, p.Files = m.S2, m.S3
		}
		if m.Kind == CMD_FORK {
			for key, old := range w.pending {
				if old.Kind == m.Kind && old.Serial == m.Ver && old.Thread == m.Thread {
					return x.send(msg{Kind: CMD_REMOTE, S1: "status", S2: key})
				}
			}
		}
		if p.Text != "" {
			for _, old := range w.pending {
				if old.Thread == p.Thread && old.Project == p.Project && old.Text != "" {
					return x.recover(p, "上次发送正在核对，请稍后再发")
				}
			}
		}
		w.pending[id] = p
		if e := x.savePending(); e != nil {
			delete(w.pending, id)
			return x.recover(p, "无法保存待核对记录，本次没有发送")
		}
	}
	if len(m.Blob) > maxWire-256 {
		return x.ui.send(msg{Kind: EV_TOAST, I1: 2, S1: fmt.Sprintf("附件过大，最多 %d MiB", maxUpload>>20)})
	}
	return x.send(action(m, id, x.guards[m.Thread]))
}

func recent(dir string) error {
	list, e := routes(dir)
	if e != nil {
		return e
	}
	return saveJSON(private(dir, "recent.json"), list[:min(8, len(list))])
}
func desktopExe() (string, error) {
	relative := filepath.Join(product.name+".app", "Contents", "MacOS", product.name)
	for _, exe := range []string{os.Getenv("RCODE_DESKTOP_EXE"), sibling("../" + relative), filepath.Join("/Applications", relative)} {
		if !filepath.IsAbs(exe) || !strings.HasSuffix(exe, "/"+relative) {
			continue
		}
		actual, err := filepath.EvalSymlinks(exe)
		if err == nil && strings.HasSuffix(actual, "/"+relative) {
			return actual, nil
		}
	}
	return "", errors.New("未找到配套的 " + product.name + " 应用")
}

func launchWindow(dir, id, project string) error {
	r, e := loadRoute(dir, id)
	if e != nil {
		return e
	}
	exe, e := desktopExe()
	if e != nil {
		return e
	}
	return desktop(dir, r, exe, project)
}

func openWindow(dir, id, project string) error {
	if _, e := desktopExe(); e != nil {
		return e
	}
	if _, e := loadRoute(dir, id); e != nil {
		return e
	}
	if _, e := contact(dir, id, "focus", ""); e == nil {
		if project != "" {
			_, e = contact(dir, id, "project", project)
		}
		return e
	}
	return startDetached(dir, executable(), "open", id, project)
}
func openLocal(dir string) error {
	app, e := desktopExe()
	if e != nil {
		return e
	}
	c := exec.Command(app)
	for _, entry := range os.Environ() {
		if strings.HasPrefix(entry, "RCODE_REMOTE_ENV=") || strings.HasPrefix(entry, "RCODE_REMOTE_LABEL=") || strings.HasPrefix(entry, "RCODE_LOCAL_DATA=") || strings.HasPrefix(entry, "YCODE_NO_TRAY=") {
			continue
		}
		c.Env = append(c.Env, entry)
	}
	c.Env = append(c.Env, "RCODE_DATA_DIR="+dir)
	if e = c.Start(); e != nil {
		return e
	}
	return c.Process.Release()
}

// 只有从本机窗口发出的采集走这条通道。工作主机没有连接本机工具箱的入口。
func (x *exchange) localTool(m msg) error {
	if x.tools == nil {
		peer, e := connect(dataDir(), "tools", "", "", "")
		if e != nil {
			if m.S1 == "status" || m.S1 == "selected" {
				return nil
			}
			return x.ui.send(msg{Kind: EV_TOAST, I1: 2, S1: "请先打开本机 RCode 工作台，再使用本机工具箱"})
		}
		x.tools = peer
		go func() {
			for {
				event, e := peer.next()
				if e != nil || event.Kind == EV_BYE {
					return
				}
				if event.Kind == EV_TOOLBOX && x.ui.send(event) != nil {
					return
				}
			}
		}()
	}
	if e := x.tools.send(m); e != nil {
		x.tools.Close()
		x.tools = nil
		return x.ui.send(msg{Kind: EV_TOAST, I1: 2, S1: "本机工具箱连接已断开，请重试"})
	}
	return nil
}
