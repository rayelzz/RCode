package main

import (
	"bytes"
	"crypto/sha256"
	"encoding/base64"
	"encoding/json"
	"errors"
	"io"
	"net/http"
	"strings"
	"time"

	"github.com/gorilla/websocket"
)

type operation struct {
	Op, ID, Thread, Root, Project, Guard, Agent, Model, Text, Choice, Intent string
	Mode, Effort, Speed                                                      string
	Generation, Slot, Cols, Rows, Page, Seq, Turn                            int
	Lease, Serial, Offset, Data                                              string
	Files                                                                    []string
	Answers                                                                  map[string]any
	Usage                                                                    usageQuery
}

func decodeOperation(b []byte) (operation, error) {
	var v operation
	d := json.NewDecoder(bytes.NewReader(b))
	d.DisallowUnknownFields()
	err := d.Decode(&v)
	if err == nil && (d.Decode(&struct{}{}) != io.EOF || strings.ContainsAny(v.Text+v.Choice+v.Agent+v.Model+v.Guard+v.Mode+v.Effort+v.Speed, "\x00")) {
		err = errors.New("参数无效")
	}
	return v, err
}
func resource(kind int, id int64, n int, name string) msg {
	return msg{Kind: CMD_SUB, I1: kind, Thread: id, I2: n, S1: name}
}
func unsub(m msg) msg { m.Kind = CMD_UNSUB; return m }

type browser struct {
	g                                   *gateway
	core                                *core
	watch                               int64
	pages                               []int
	opts, preview, changes, search      msg
	stats, heat, ranking, choices, diff msg
	translations                        []msg
	quotas, catalogs                    map[string]bool
}

func (b *browser) subscribe(slot *msg, next msg) error {
	if slot.Kind != 0 {
		if err := b.core.send(unsub(*slot)); err != nil {
			return err
		}
	}
	*slot = next
	if next.Kind == 0 {
		return nil
	}
	return b.core.send(next)
}

func (b *browser) event(m msg) object {
	if m.Kind == EV_RES && m.I3 != RES_SAME {
		switch m.I1 {
		case RK_QUOTA:
			return quotaEvent(m)
		case RK_USAGE, RK_USAGE_HEAT:
			// 无人订阅的旧筛选结果不能替换最新结果。
			var part string
			switch m.S1 {
			case b.choices.S1:
				return usageChoices(m)
			case b.stats.S1:
				part = "stats"
			case b.ranking.S1:
				part = "rank"
			case b.heat.S1:
				part = "heat"
			default:
				return nil
			}
			var data object
			failed := m.I3 == RES_ERROR || m.I3 == RES_GONE || json.Unmarshal(m.Blob, &data) != nil
			return object{"op": "usage", "part": part, "failed": failed, "data": data}
		case RK_DIFFFILE:
			if m.S1 != b.diff.S1 || m.Thread != b.diff.Thread || m.I2 != b.diff.I2 {
				return nil
			}
			return b.g.turnDiff(m)
		case RK_CHANGES:
			if m.Thread != b.changes.Thread || m.I2 != b.changes.I2 {
				return nil
			}
			return b.g.changes(b.core.ready, m)
		}
	}
	return b.g.event(b.core.ready, m)
}

var invalid = errors.New("该操作无效或权限不足")

func (b *browser) apply(v operation) error {
	c, s := b.core, b.core.ready
	thread, root := idOf(v.Thread), idOf(v.Root)
	switch v.Op {
	case "term.list":
		if root == 0 || (s.I1 != 2 && s.Seq != 1) {
			return invalid
		}
		return c.send(msg{Kind: CMD_REMOTE, Thread: root, S1: "terminals"})
	case "usage", "quota":
		return b.watchUsage(v)
	case "translation":
		if thread == 0 || v.Seq <= 0 || v.Seq > 1<<30 || !languageTag(v.Choice) {
			return invalid
		}
		key := resource(RK_TRANSLATION, thread, v.Seq, v.Choice)
		for i, sub := range b.translations {
			if sub.Thread == thread && sub.I2 == v.Seq && sub.S1 == v.Choice {
				if v.Intent != "close" {
					return nil
				}
				b.translations = append(b.translations[:i], b.translations[i+1:]...)
				return c.send(unsub(sub))
			}
		}
		if v.Intent == "close" {
			return nil
		}
		if len(b.translations) >= 16 {
			if e := c.send(unsub(b.translations[0])); e != nil {
				return e
			}
			b.translations = b.translations[1:]
		}
		b.translations = append(b.translations, key)
		return c.send(key)
	case "ping":
		return c.send(msg{Kind: CMD_PING})
	case "watch":
		if b.watch > 0 && b.watch != thread {
			if e := c.send(unsub(resource(RK_ITEMS, b.watch, 0, ""))); e != nil {
				return e
			}
			for _, p := range b.pages {
				if e := c.send(unsub(resource(RK_PAGE, b.watch, p, ""))); e != nil {
					return e
				}
			}
			b.pages = nil
		}
		b.watch = thread
		if thread == 0 {
			return nil
		}
		return c.send(resource(RK_ITEMS, thread, 0, ""))
	case "page":
		if thread == 0 || thread != b.watch || v.Page < 0 || v.Page >= 1000000 {
			return invalid
		}
		seen := false
		for _, p := range b.pages {
			if p == v.Page {
				seen = true
			}
		}
		if !seen {
			b.pages = append(b.pages, v.Page)
		}
		if len(b.pages) > 5 {
			if e := c.send(unsub(resource(RK_PAGE, thread, b.pages[0], ""))); e != nil {
				return e
			}
			b.pages = b.pages[1:]
		}
		return c.send(resource(RK_PAGE, thread, v.Page, ""))
	case "search":
		if b.search.Kind != 0 {
			if err := c.send(unsub(b.search)); err != nil {
				return err
			}
			b.search = msg{}
		}
		if v.Text == "" {
			return nil
		}
		project := idOf(v.Project)
		if project <= 0 || (s.Project != 0 && project != s.Project) || len(v.Text) > 256 {
			return invalid
		}
		b.search = resource(RK_THREADSEARCH, project, 1, v.Text)
		return c.send(b.search)
	case "models":
		if v.Agent == "" || len(v.Agent) > 160 || len(v.Model) > 256 || strings.ContainsAny(v.Agent+v.Model, "\t\r\n") {
			return invalid
		}
		if thread != 0 {
			return b.subscribe(&b.opts, resource(RK_AGENTOPTS, thread, 0, v.Agent))
		}
		// 单个模型的预览和跨账号搜索互不取消。相同账号只订阅一次完整目录。
		if v.Model != "" {
			return b.subscribe(&b.preview, resource(RK_AGENTOPTS, 0, 0, v.Agent+"\t"+v.Model))
		}
		if b.catalogs == nil {
			b.catalogs = map[string]bool{}
		}
		if b.catalogs[v.Agent] {
			return nil
		}
		if len(b.catalogs) >= 64 {
			return invalid
		}
		b.catalogs[v.Agent] = true
		return c.send(resource(RK_AGENTOPTS, 0, 0, v.Agent))
	case "changes":
		if v.Turn < 0 || v.Turn > 1000000 || (v.Turn > 0 && thread == 0) {
			return invalid
		}
		if e := b.subscribe(&b.diff, msg{}); e != nil {
			return e
		}
		if v.Turn > 0 {
			root = thread
		}
		if root == 0 {
			return b.subscribe(&b.changes, msg{})
		}
		changes := resource(RK_CHANGES, root, v.Turn, "")
		changes.I3 = 256
		return b.subscribe(&b.changes, changes)
	case "turnDiff":
		if v.Turn < 1 || v.Turn != b.changes.I2 || thread == 0 || thread != b.changes.Thread {
			return invalid
		}
		path, ok := b.g.pathOf(s, -thread, v.Data)
		if !ok || path == "." {
			return invalid
		}
		return b.subscribe(&b.diff, resource(RK_DIFFFILE, thread, v.Turn, path))
	case "status":
		if !validID(v.ID) {
			return invalid
		}
		return c.send(msg{Kind: CMD_REMOTE, S1: "status", S2: v.ID})
	}
	if s.I1 != 2 && !(s.Seq == 1 && (v.Op == "term.view" || v.Op == "term.ack" || v.Op == "term.detach")) {
		return invalid
	}
	if strings.HasPrefix(v.Op, "term.") {
		if v.Generation <= 0 || v.Generation > 1<<30 || v.Slot < 0 || v.Slot >= 8 || root == 0 {
			return invalid
		}
		t := msg{Thread: root, I3: v.Slot, Seq: v.Generation, Ver: seqOf(v.Offset)}
		switch v.Op {
		case "term.view":
			t.Kind, t.S1, t.I1, t.I2 = CMD_REMOTE, "view", v.Cols, v.Rows
		case "term.open":
			if !validID(v.ID) {
				return invalid
			}
			t.Kind, t.I1, t.I2 = CMD_TERM_OPEN, v.Cols, v.Rows
			return c.send(action(t, v.ID, ""))
		case "term.claim":
			t.Kind, t.S1 = CMD_REMOTE, "claim"
		case "term.input":
			data, e := base64.StdEncoding.DecodeString(v.Data)
			if e != nil || len(data) == 0 || len(data) > 65536 {
				return invalid
			}
			t.Kind, t.S1, t.I1 = CMD_TERM_INPUT, string(data), len(data)
			t.Ver, t.Base = seqOf(v.Lease), seqOf(v.Serial)
		case "term.resize":
			t.Kind, t.I1, t.I2 = CMD_TERM_RESIZE, v.Cols, v.Rows
			t.Ver, t.Base = seqOf(v.Lease), seqOf(v.Serial)
		case "term.ack":
			t.Kind = CMD_TERM_ACK
		case "term.detach":
			t.Kind = CMD_TERM_DETACH
		default:
			return invalid
		}
		return c.send(t)
	}
	if !validID(v.ID) || len(v.Guard) > 256 || len(v.Model) > 256 || len(v.Agent) > 160 || len(v.Text) > 64000 || len(v.Choice) > 4096 {
		return invalid
	}
	m := msg{Thread: thread}
	if v.Op != "new" && preferenceKeys[v.Op] == "" && thread == 0 {
		return invalid
	}
	switch v.Op {
	case "new", "send", "side", "fork":
		files, e := b.g.references(s, v.Files, thread)
		if e != nil {
			return invalid
		}
		switch v.Op {
		case "new":
			m.Kind, m.Project, m.S1, m.S2, m.S3 = CMD_NEW_THREAD, idOf(v.Project), v.Agent, v.Text, files
			opts := map[string]string{}
			for key, value := range map[string]string{"model": v.Model, "thought_level": v.Effort, "_speed": v.Speed, "mode": v.Mode} {
				if value != "" {
					opts[key] = value
				}
			}
			if len(opts) != 0 {
				cfg, _ := json.Marshal(opts)
				m.S4 = string(cfg)
			}
		case "send":
			m.Kind, m.S1, m.S2 = CMD_PROMPT, v.Text, files
			if v.Intent == "steer" {
				m.I1 = 1
			}
		case "side", "fork":
			m.Kind, m.S1, m.S2 = CMD_FORK, v.Text, files
			if v.Op == "fork" {
				if v.Seq <= 0 || v.Seq > 1<<30 {
					return invalid
				}
				title := strings.TrimSpace(v.Text)
				if len(title) > 400 || strings.ContainsAny(title, "\r\n") || files != "" {
					return invalid
				}
				m.Seq, m.S1, m.S4 = v.Seq, "", title
			}
			// 分叉沿用 C99 库的 63 位原生请求号，与设备绑定。
			hash := sha256.Sum256([]byte(s.S4 + v.ID))
			m.Ver = le.Uint64(hash[:8]) & 0x7fffffffffffffff
		}
	case "model":
		m.Kind, m.S1, m.S2 = CMD_SET_AGENT, v.Agent, v.Model
	case "stop":
		m.Kind = CMD_CANCEL
	case "seen":
		m.Kind, m.I1 = CMD_THREAD_SEEN, v.Turn
	case "answer":
		m.Kind, m.Seq, m.S1 = CMD_PERMISSION, v.Seq, v.Choice
		if v.Answers != nil {
			data, e := json.Marshal(v.Answers)
			if e != nil || len(data) > 32768 {
				return invalid
			}
			m.S1 = "answers:" + string(data)
		}
	default:
		if !conversationCommand(v, &m) {
			return invalid
		}
	}
	return c.send(action(m, v.ID, v.Guard))
}

func (g *gateway) stream(w http.ResponseWriter, r *http.Request) {
	c, _ := g.check(w, r, "web")
	if c == nil {
		return
	}
	defer c.Close()
	upgrade := websocket.Upgrader{
		HandshakeTimeout: 5 * time.Second,
		Subprotocols:     []string{"rcode.v1"},
		CheckOrigin:      func(r *http.Request) bool { return r.Header.Get("Origin") == g.cfg.Origin },
	}
	ws, e := upgrade.Upgrade(w, r, nil)
	if e != nil {
		return
	}
	defer ws.Close()
	ws.SetReadLimit(160 << 10)
	send := func(v object) error {
		ws.SetWriteDeadline(time.Now().Add(8 * time.Second))
		return ws.WriteJSON(v)
	}
	hello := session(c.ready)
	hello["op"] = "hello"
	if send(hello) != nil {
		return
	}
	if c.send(resource(RK_AGENTS, 0, 0, "")) != nil {
		return
	}
	b := &browser{g: g, core: c}
	done := make(chan struct{})
	defer close(done)
	requests := make(chan operation, 16)
	events := make(chan msg)
	ws.SetReadDeadline(time.Now().Add(65 * time.Second))
	ws.SetPongHandler(func(string) error { return ws.SetReadDeadline(time.Now().Add(65 * time.Second)) })
	go func() {
		defer close(requests)
		for {
			k, data, e := ws.ReadMessage()
			if e != nil || k != websocket.TextMessage {
				return
			}
			v, e := decodeOperation(data)
			if e != nil {
				v = operation{}
			}
			select {
			case requests <- v:
			case <-done:
				return
			}
		}
	}()
	go func() {
		defer close(events)
		for {
			m, e := c.next()
			if e != nil || m.Kind == EV_BYE {
				return
			}
			select {
			case events <- m:
			case <-done:
				return
			}
		}
	}()
	ticker := time.NewTicker(20 * time.Second)
	defer ticker.Stop()
	for {
		select {
		case <-ticker.C:
			if ws.WriteControl(websocket.PingMessage, nil, time.Now().Add(4*time.Second)) != nil {
				return
			}
		case v, ok := <-requests:
			if !ok {
				return
			}
			if !g.allow("ops/"+c.ready.S4, 500, time.Second) {
				return
			}
			if e := b.apply(v); e != nil {
				if !errors.Is(e, invalid) {
					return
				}
				if send(object{"op": "ack", "id": v.ID, "status": "denied"}) != nil {
					return
				}
			}
		case m, ok := <-events:
			if !ok {
				ws.WriteControl(websocket.CloseMessage, websocket.FormatCloseMessage(4001, "请重新核对授权"), time.Now().Add(time.Second))
				return
			}
			if data := b.event(m); data != nil && send(data) != nil {
				return
			}
		}
	}
}
