// 对网页只开放有业务含义的事件。主机内部的资源名、原始字段和任意命令都不透传。
package main

import (
	"encoding/base64"
	"encoding/json"
	"net/http"
	"slices"
	"strconv"
	"strings"
	"time"
)

func approvalLabel(value string) string {
	if label := approvalLabels[value]; label != "" {
		return label
	}
	switch value {
	case "Allow once":
		return "允许一次"
	case "Always allow":
		return "始终允许"
	case "Reject":
		return "拒绝"
	}
	return value
}

func remoteEvent(m msg) object {
	e := object{"op": m.S1, "thread": number(m.Thread)}
	switch m.S1 {
	case "preferences":
		e["followUp"], e["language"] = m.S2, m.S3
		if json.Valid([]byte(m.S4)) {
			e["shared"] = json.RawMessage(m.S4)
		}
	case "state":
		e["canSteer"] = m.Seq == 1
		e["canDeleteTree"], e["reverting"] = m.Base&1 != 0, m.Base&2 != 0
		e["guard"], e["agent"], e["model"], e["status"], e["turn"], e["queued"] = m.S2, m.S3, m.S4, m.I1, m.I2, m.I3
	case "decision":
		e["seq"], e["device"], e["result"] = m.Seq, m.S2, approvalLabel(m.S3)
	case "ack":
		e["id"], e["status"] = m.S2, m.S3
	case "terminals":
		var slots []object
		for k := 0; k < 8; k++ {
			state := (m.Ver >> (k * 4)) & 15
			if state > 0 && state <= 4 {
				slots = append(slots, object{"slot": k, "writer": []string{"", "desktop", "remote", "self"}[state-1]})
			}
		}
		e["root"], e["slots"] = number(m.Thread), slots
	case "lease", "released", "terminal-gone":
		e["root"], e["generation"], e["slot"], e["lease"] = number(m.Thread), m.Seq, m.I3, decimal(m.Ver)
	default:
		return nil
	}
	return e
}
func item(seq, kind, status, resolved int, text, title, files, meta string) object {
	var label string
	switch kind {
	case IT_HTML:
		return visualItem(seq, title, text)
	case IT_USER, IT_STEER, IT_PAST_USER:
		label = "user"
	case IT_TEXT, IT_PAST_TEXT:
		label = "assistant"
	case IT_ERROR:
		label = "error"
	case IT_TOOL, IT_PAST_TOOL:
		label = "tool"
	case IT_PLAN:
		label = "plan"
	case IT_FORK:
		label = "origin"
	case IT_INFO:
		label = "info"
	default:
		return nil
	}
	row := object{"seq": seq, "kind": label, "status": status, "text": text, "title": title, "steer": kind == IT_STEER || kind == IT_PAST_USER && resolved != 0, "fork": kind == IT_TEXT && status == YC_REPLY_FINAL, "legacy": kind == IT_TEXT && status == YC_REPLY_OLD, "past": kind == IT_PAST_USER || kind == IT_PAST_TEXT || kind == IT_PAST_TOOL}
	if label == "user" && files != "" {
		var list []messageAttachment
		if json.Unmarshal([]byte(files), &list) == nil && len(list) > 0 && !slices.ContainsFunc(list, invalidAttachment) {
			row["attachments"] = list
		}
	}
	switch kind {
	case IT_TEXT:
		if at, err := strconv.ParseInt(meta, 10, 64); err == nil && at > 0 {
			row["completedAt"] = at
		}
	case IT_USER, IT_PAST_USER:
		var model struct{ ID, Name string }
		if meta != "" && json.Unmarshal([]byte(meta), &model) == nil && model.ID != "" {
			row["workModel"], row["workLabel"] = model.ID, model.Name
		}
	case IT_TOOL, IT_PAST_TOOL:
		row["toolKind"] = meta
	}
	return row
}
func decodePage(data []byte) ([]object, bool) {
	list := []object{}
	for len(data) > 0 {
		if len(data) < 52 {
			return nil, false
		}
		seq, kind, status := int(le.Uint32(data)), int(data[4]), int(data[5])
		if seconds := le.Uint32(data[28:]); (kind == IT_USER || kind == IT_PAST_USER) && seconds > 255 && seconds <= 0x7fffffff {
			status = int(seconds)
		}
		part := data[52:]
		var s [5]string
		for k := 0; k < 5; k++ {
			n := le.Uint32(data[32+k*4:])
			if n == ^uint32(0) {
				continue
			}
			if int(n) >= len(part) || part[n] != 0 {
				return nil, false
			}
			if k < 3 || k == 4 {
				s[k] = string(part[:n])
			}
			part = part[n+1:]
		}
		if row := item(seq, kind, status, int(data[6]), s[0], s[1], s[2], s[4]); row != nil {
			list = append(list, row)
		}
		data = part
	}
	return list, true
}

type modelOption struct {
	Description string        `json:"description,omitempty"`
	Value       string        `json:"value"`
	Name        string        `json:"name"`
	IsDefault   bool          `json:"isDefault,omitempty"`
	Options     []modelOption `json:"options,omitempty"`
}

func modelChoices(thread int64, agent string, b []byte) object {
	var opts []struct {
		ID, Name, Category, CurrentValue, Source, Description string
		Options                                               []modelOption
	}
	if json.Unmarshal(b, &opts) != nil {
		return nil
	}
	agent, requested, _ := strings.Cut(agent, "\t")
	result := object{"op": "models", "thread": number(thread), "agent": agent}
	if requested != "" {
		result["requested"] = requested
	}
	var config []object
	for _, v := range opts {
		if v.ID == "model" || v.Category == "model" {
			result["model"], result["options"] = v.CurrentValue, v.Options
		} else if chatOption(v.ID) && len(v.Options) > 0 {
			config = append(config, object{"id": v.ID, "name": v.Name, "value": v.CurrentValue, "options": v.Options, "source": v.Source, "description": v.Description})
		}
	}
	result["controls"] = config
	return result
}
func approval(seq int, title, detail, options string, truncated bool) object {
	var choices []struct {
		ID   string `json:"optionId"`
		Name string `json:"name"`
		Kind string `json:"kind"`
	}
	json.Unmarshal([]byte(options), &choices)
	for i := range choices {
		choices[i].Name = approvalLabel(choices[i].Name)
	}
	return object{"seq": seq, "title": approvalLabel(title), "detail": detail, "choices": choices, "truncated": truncated}
}

func (g *gateway) event(s msg, m msg) object {
	id := number(m.Thread)
	e := object{"thread": id}
	switch m.Kind {
	case EV_REMOTE:
		return remoteEvent(m)
	case EV_PROJECT:
		return object{"op": "project", "project": number(m.Project), "root": number(int64(m.I1)), "title": m.S1, "path": m.S2, "tile": m.S3}
	case EV_PROJECT_GONE:
		return object{"op": "removeProject", "project": number(m.Project)}
	case EV_THREAD:
		e["op"], e["project"], e["root"], e["title"], e["agent"] = "thread", number(m.Project), number(int64(m.I3)), m.S1, m.S2
		e["worktree"] = m.S4
		e["branch"], e["status"], e["updated"], e["side"] = m.S3, m.I1, uint32(m.I2), m.Seq == -1
		threadOrigin(e, m.Blob)
	case EV_MARKS:
		e["op"], e["pinned"], e["archived"], e["snoozed"] = "marks", m.I1 != 0, m.I2 != 0, m.Ver
		if m.S2 != "" {
			e["previousAgents"] = []string{m.S2, m.S1}
		} else if m.S1 != "" {
			e["previousAgents"] = []string{m.S1}
		}
	case EV_THREAD_GONE:
		e["op"] = "removeThread"
	case EV_STATUS:
		e["op"], e["status"], e["error"] = "status", m.I1, m.S1
	case EV_SUMMARY:
		e["op"], e["waiting"], e["items"], e["turn"], e["unread"] = "summary", m.I1, m.I2, m.I3, m.Base&(1<<48) != 0
		e["started"], e["result"] = m.Ver, (m.Base>>49)&7
		if m.I1 > 0 {
			e["ask"] = approval(m.Seq, m.S1, m.S3, m.S2, m.S4 == "truncated")
			var extra []struct {
				Seq                    int
				Title, Detail, Options string
				Truncated              bool
			}
			if json.Unmarshal(m.Blob, &extra) == nil {
				var list []object
				for _, a := range extra {
					list = append(list, approval(a.Seq, a.Title, a.Detail, a.Options, a.Truncated))
				}
				e["moreAsks"] = list
			}
		}
	case EV_USAGE:
		e["op"], e["used"], e["context"] = "context", m.I1, m.I2
	case EV_CHECKPOINTS:
		e["op"], e["rollback"], e["handoff"] = "checkpoints", m.I2, m.I3
	case EV_CONFIG:
		return modelChoices(m.Thread, "", []byte(m.S1))
	case EV_AGENT_NEXT:
		e["op"], e["agent"], e["model"] = "next", m.S1, m.S2
	case EV_QUEUE:
		var list []struct {
			ID   int    `json:"id"`
			Text string `json:"text"`
		}
		json.Unmarshal([]byte(m.S1), &list)
		e["op"], e["messages"], e["held"] = "queue", list, m.I1 != 0
	case EV_ITEM:
		x := item(m.Seq, m.I1, m.I2, m.I3, m.S1, m.S2, m.S3, m.S4)
		if x == nil {
			return nil
		}
		e["op"], e["item"], e["version"] = "item", x, decimal(m.Ver)
	case EV_APPEND:
		e["op"], e["seq"], e["text"], e["version"] = "append", m.Seq, m.S1, decimal(m.Ver)
	case EV_TRUNCATE:
		e["op"], e["seq"] = "truncate", m.Seq
	case EV_TERM_EXIT, EV_TERM_DATA:
		e["op"], e["root"], e["generation"], e["slot"] = "terminal", id, m.Seq, m.I3
		if m.Kind == EV_TERM_EXIT {
			e["op"], e["code"], e["detail"] = "exit", m.I1, m.S1
		} else {
			e["offset"], e["data"] = decimal(m.Ver), base64.StdEncoding.EncodeToString([]byte(m.S1))
		}
	case EV_RES:
		if m.I1 == RK_THREADSEARCH {
			return searchResults(m)
		}
		if m.I3 == RES_SAME {
			return nil
		}
		if m.I1 == RK_TRANSLATION {
			var tr struct {
				State string `json:"state"`
				Text  string `json:"text"`
				Cut   bool   `json:"cut"`
			}
			if json.Unmarshal(m.Blob, &tr) != nil {
				tr.State = "error"
			}
			return object{"op": "translation", "thread": id, "seq": m.I2, "translation": tr, "language": m.S1}
		}
		if m.I1 == RK_AGENTOPTS {
			choices := modelChoices(m.Thread, m.S1, m.Blob)
			if choices == nil {
				choices = modelChoices(m.Thread, m.S1, []byte("[]"))
			}
			choices["why"] = approvalLabel(m.S2)
			return choices
		}
		if m.I3 == RES_ERROR || m.I3 == RES_GONE {
			return object{"op": "resourceError", "thread": id, "error": "资源已变化或暂不可用"}
		}
		switch m.I1 {
		case RK_ITEMS:
			if len(m.Blob)%32 != 0 {
				return nil
			}
			e["op"], e["count"], e["version"] = "index", len(m.Blob)/32, decimal(m.Ver)
			// 带入轮次的起点，翻到任意一页都能对应 Mac 的轮次编号。插话不算新一轮。
			var starts []uint32
			for offset := 0; offset < len(m.Blob); offset += 32 {
				if m.Blob[offset+4] == IT_USER {
					starts = append(starts, le.Uint32(m.Blob[offset:]))
				}
			}
			e["turns"] = starts
		case RK_PAGE:
			items, ok := decodePage(m.Blob)
			if !ok {
				return nil
			}
			e["op"], e["page"], e["items"], e["version"] = "page", m.I2, items, decimal(m.Ver)
		case RK_AGENTS:
			var agents []struct {
				ID        string `json:"id"`
				Name      string `json:"name"`
				Brand     string `json:"brand,omitempty"`
				Console   string `json:"console,omitempty"`
				Available bool   `json:"available"`
			}
			if json.Unmarshal(m.Blob, &agents) != nil {
				return nil
			}
			return object{"op": "agents", "agents": agents}
		case RK_CHANGES:
			return g.changes(s, m)
		default:
			return nil
		}
	case EV_HELLO:
		return object{"op": "ready", "epoch": decimal(m.Ver)}
	default:
		return nil
	}
	return e
}

// 页面读取与实时订阅共用授权投影，分页不会读取额外项目。
func (g *gateway) snapshot(w http.ResponseWriter, r *http.Request, op string) {
	if r.Method != "GET" {
		reject(w, 405, "只允许读取")
		return
	}
	c, _ := g.check(w, r, "web")
	if c == nil {
		return
	}
	defer c.Close()
	c.SetDeadline(time.Now().Add(10 * time.Second))
	projects, threads := []object{}, []object{}
	roots, ids := map[int64]bool{}, map[int64]bool{}
	for {
		m, err := c.next()
		if err != nil {
			reject(w, 503, "主机暂时不可用")
			return
		}
		if m.Kind == EV_HELLO {
			break
		}
		if m.Kind == EV_PROJECT {
			roots[int64(m.I1)] = true
			projects = append(projects, g.event(c.ready, m))
		}
		if m.Kind == EV_THREAD {
			threads = append(threads, g.event(c.ready, m))
			ids[m.Thread] = true
			roots[int64(m.I3)] = true
		}
	}
	if op == "projects" {
		answer(w, 200, projects)
		return
	}
	if op == "threads" {
		answer(w, 200, threads)
		return
	}
	parts := strings.Split(op, "/")
	if len(parts) != 3 {
		reject(w, 404, "资源不存在")
		return
	}
	id := idOf(parts[1])
	sub := msg{Kind: CMD_SUB, Thread: id}
	switch {
	case parts[0] == "workspaces" && parts[2] == "changes" && roots[id]:
		sub.I1 = RK_CHANGES
	case parts[0] == "threads" && parts[2] == "visual" && ids[id] && g.visualFrame(r):
		seq := idOf(r.URL.Query().Get("seq"))
		sub.S1 = r.URL.Query().Get("attachment")
		if seq <= 0 || seq > 2147483647 || !validID(sub.S1) {
			reject(w, 400, "页面标识无效")
			return
		}
		sub.I1, sub.I2 = RK_HTML, int(seq)
	case parts[0] == "threads" && parts[2] == "items" && ids[id]:
		sub.I1 = RK_PAGE
		sub.I2 = int(idOf(r.URL.Query().Get("page")))
		if sub.I2 >= 1000000 {
			reject(w, 400, "分页超出范围")
			return
		}
	default:
		reject(w, 404, "资源不存在")
		return
	}
	if e := c.send(sub); e != nil {
		reject(w, 503, "主机未响应")
		return
	}
	for {
		m, e := c.next()
		if e != nil {
			reject(w, 503, "未能读取工作主机")
			return
		}
		if m.Kind == EV_RES && m.Thread == id && m.I1 == sub.I1 {
			if sub.I1 == RK_HTML {
				if m.I2 != sub.I2 || m.S1 != sub.S1 {
					reject(w, 404, "页面已失效")
					return
				}
				serveVisual(w, m)
				return
			}
			answer(w, 200, g.event(c.ready, m))
			return
		}
	}
}
