package main

import (
	"strconv"
	"strings"
)

// 来源标题允许空格。历史分叉与原生续接点的具体内容留在后台。
func threadOrigin(e object, payload []byte) {
	fields := strings.SplitN(string(payload), "\x1f", 4)
	if len(fields) > 1 && idOf(fields[1]) > 0 {
		e["controlled"] = true
	}
	if len(fields) != 4 {
		return
	}
	parts := strings.SplitN(fields[3], " ", 5)
	if len(parts) != 5 || idOf(parts[0]) <= 0 {
		return
	}
	seq, err1 := strconv.Atoi(parts[1])
	turn, err2 := strconv.Atoi(parts[2])
	flags, err3 := strconv.Atoi(parts[3])
	if err1 != nil || err2 != nil || err3 != nil || seq < 0 || turn < 0 {
		return
	}
	e["source"], e["sourceSeq"], e["sourceTurn"], e["sourceTitle"] = parts[0], seq, turn, parts[4]
	e["portable"], e["detached"] = flags&1 != 0, flags&2 != 0
}

// 只把有明确含义的会话操作翻译成协议命令。主机再次校验设备、项目和当前轮次。
func conversationCommand(v operation, m *msg) bool {
	switch v.Op {
	case "rename":
		title := strings.TrimSpace(v.Text)
		if title == "" || len(title) > 400 || strings.ContainsAny(title, "\n\r") {
			return false
		}
		m.Kind, m.S1 = CMD_RENAME_THREAD, title
	case "pin", "archive", "snooze":
		if v.Seq < 0 || (v.Op != "snooze" && v.Seq > 1) || int64(v.Seq) > 0xffffffff {
			return false
		}
		m.Kind, m.Seq = CMD_THREAD_MARK, v.Seq
		m.I1 = map[string]int{"pin": YC_MARK_PIN, "archive": YC_MARK_ARCHIVE, "snooze": YC_MARK_SNOOZE}[v.Op]
	case "deleteSide":
		m.Kind = CMD_DELETE_THREAD
	case "deleteThread":
		if v.Intent != "confirm" || v.Seq < 0 || v.Seq > 1000000 || (v.Choice != "" && v.Choice != "worktree") {
			return false
		}
		m.Kind, m.S1, m.Seq = CMD_DELETE_THREAD, v.Intent, v.Seq
		if v.Choice == "worktree" {
			m.I1 = 1
		}
	case "revert":
		if v.Turn <= 0 || v.Turn > 1000000 || (v.Choice != "keep" && v.Choice != "restore") {
			return false
		}
		m.Kind, m.I1 = CMD_REVERT, v.Turn-1
		if v.Choice == "keep" {
			m.Seq = 1
		}
		if v.Intent == "fresh" {
			m.Seq |= 2
		}
	case "translate":
		if v.Seq <= 0 || v.Seq > 1<<30 || !languageTag(v.Choice) {
			return false
		}
		m.Kind, m.S1, m.Seq = CMD_TRANSLATE, v.Choice, v.Seq
		if v.Intent == "stop" {
			m.I1 = YC_TRANSLATE_STOP
		}
	case "followUp", "threadGroup", "threadSort", "replyLanguage", "translateSend", "sendLanguage":
		return preferenceCommand(v, m)
	case "queue.edit", "queue.remove", "queue.now", "queue.resume":
		if v.Op != "queue.resume" && (v.Seq <= 0 || v.Seq > 0x7fffffff) {
			return false
		}
		m.Kind, m.Seq = CMD_QUEUE, v.Seq
		m.I1 = map[string]int{"queue.edit": YC_QUEUE_EDIT, "queue.remove": YC_QUEUE_REMOVE, "queue.now": YC_QUEUE_SEND_NOW, "queue.resume": YC_QUEUE_RESUME}[v.Op]
		if v.Op == "queue.edit" {
			if strings.TrimSpace(v.Text) == "" {
				return false
			}
			m.S1 = v.Text
		}
	case "config":
		if !chatOption(v.Intent) || v.Choice == "" || len(v.Choice) > 128 {
			return false
		}
		m.Kind, m.S1, m.S2 = CMD_SET_CONFIG, v.Intent, v.Choice
	default:
		return false
	}
	return true
}

func languageTag(tag string) bool {
	return len(tag) > 0 && len(tag) < 24 && strings.IndexFunc(tag, func(r rune) bool {
		return r != '-' && !(r >= 'a' && r <= 'z' || r >= 'A' && r <= 'Z' || r >= '0' && r <= '9')
	}) < 0
}

func chatOption(key string) bool {
	return key == "mode" || key == "thought_level" || key == "_speed"
}

// 每个检索结果保留项目与原始查询，快速输入时客户端可以丢弃已过期的结果。
func searchResults(m msg) object {
	rows := []object{}
	for _, line := range strings.Split(string(m.Blob), "\n") {
		fields := strings.SplitN(line, "\t", 3)
		if len(fields) != 3 || idOf(fields[0]) == 0 {
			continue
		}
		seq, e := strconv.Atoi(fields[1])
		if e == nil && seq > 0 {
			rows = append(rows, object{"thread": fields[0], "seq": seq, "snippet": fields[2]})
		}
	}
	return object{"op": "search", "text": m.S1, "project": number(m.Thread), "hits": rows, "failed": m.I3 == RES_ERROR || m.I3 == RES_GONE}
}

// 网关只接受有明确业务含义的操作，具体枚举再由主机核对。
var preferenceKeys = map[string]string{
	"followUp": "chat.followUp", "threadGroup": "chat.group", "threadSort": "chat.sort",
	"replyLanguage": "translation.language", "translateSend": "translation.send", "sendLanguage": "translation.sendLanguage",
}

func preferenceCommand(v operation, m *msg) bool {
	key, ok := preferenceKeys[v.Op]
	if !ok || m.Thread != 0 || len(v.Choice) > 24 {
		return false
	}
	if v.Op == "followUp" && v.Choice != "queue" && v.Choice != "steer" {
		return false
	}
	m.Kind, m.S1, m.S2 = CMD_SETTINGS_SET, key, strconv.Quote(v.Choice)
	if v.Op == "translateSend" {
		if v.Choice != "true" && v.Choice != "false" {
			return false
		}
		m.S2 = v.Choice
	}
	return true
}
