package main

import (
	"testing"
)

// 直接从已配对的客户端发请求，主机也必须独立检查，不能依靠网页隐藏按钮。
func TestPhoneConversationScope(t *testing.T) {
	f := setup(t)
	owner := f.open(t, "web", f.pair(t, 2).S2)
	viewer := f.open(t, "web", f.pair(t, 1).S2)
	send := func(c *core, cmd msg, guard, status string) msg {
		t.Helper()
		id := random(16)
		must(t, c.send(action(cmd, id, guard)))
		ack := c.wait(t, func(m msg) bool { return m.Kind == EV_REMOTE && m.S1 == "ack" && m.S2 == id })
		if ack.S3 != status {
			t.Fatalf("命令 %d 预期 %s，实际 %s", cmd.Kind, status, ack.S3)
		}
		return ack
	}
	id := send(owner, msg{Kind: CMD_NEW_THREAD, Project: f.project, S1: "mock", S2: "quick branch baseline"}, "", "accepted").Thread
	state := func(thread int64) string {
		t.Helper()
		v := owner.wait(t, func(m msg) bool {
			return m.Kind == EV_REMOTE && m.S1 == "state" && m.Thread == thread && m.I1 == 0 && m.I2 > 0
		})
		return v.S2
	}
	guard := state(id)
	// 只有模拟执行者实际提供的选项能跟随首条消息，网页不能借用桌面的任意配置。
	create := msg{Kind: CMD_NEW_THREAD, Project: f.project, S1: "mock", S2: "quick choices"}
	for _, raw := range []string{
		`{"model":"mock-small","mode":"bypassPermissions"}`,
		`{"thought_level":"unknown"}`, `{"_speed":"not-offered"}`,
		`{"role":"admin"}`, `{"mode":"ask","mode":"auto"}`, `{"mode":"ask\u0000x"}`,
	} {
		create.S4 = raw
		send(owner, create, "", "denied")
	}
	create.S4 = `{"model":"mock-large","mode":"auto","thought_level":"medium","_speed":"fast"}`
	send(viewer, create, "", "denied")
	send(owner, create, "", "accepted")
	for _, cmd := range []msg{
		{Kind: CMD_RENAME_THREAD, Thread: id, S1: "不能改名"},
		{Kind: CMD_THREAD_MARK, Thread: id, I1: YC_MARK_PIN, Seq: 1},
		{Kind: CMD_FORK, Thread: id, S1: "quick 侧聊", Ver: 112},
		{Kind: CMD_SET_CONFIG, Thread: id, S1: "thought_level", S2: "medium"},
		{Kind: CMD_QUEUE, Thread: id, I1: YC_QUEUE_RESUME},
		{Kind: CMD_REVERT, Thread: id, Seq: 1},
		{Kind: CMD_TRANSLATE, Thread: id, Seq: 2, S1: "zh-CN"},
		{Kind: CMD_DELETE_THREAD, Thread: id, S1: "confirm"},
		{Kind: CMD_SETTINGS_SET, S1: "chat.followUp", S2: `"steer"`},
	} {
		send(viewer, cmd, guard, "denied")
	}
	send(owner, msg{Kind: CMD_RENAME_THREAD, Thread: id, S1: "重命名"}, "stale", "stale")
	send(owner, msg{Kind: CMD_SET_CONFIG, Thread: id, S1: "not-an-option", S2: "other"}, guard, "denied")
	send(owner, msg{Kind: CMD_SET_CONFIG, Thread: id, S1: "thought_level", S2: "not-offered"}, guard, "denied")
	send(owner, msg{Kind: CMD_DELETE_THREAD, Thread: id}, guard, "denied")
	send(owner, msg{Kind: CMD_DELETE_THREAD, Thread: id, S1: "confirm", I1: 1}, guard, "denied")
	send(owner, msg{Kind: CMD_DELETE_THREAD, Thread: id, S1: "confirm"}, "stale", "stale")
	send(owner, msg{Kind: CMD_REVERT, Thread: id, I1: 99}, guard, "denied")
	send(owner, msg{Kind: CMD_REVERT, Thread: id, Seq: 1}, "stale", "stale")
	send(owner, msg{Kind: CMD_TRANSLATE, Thread: id, Seq: 2, S1: "zh\nCN"}, guard, "denied")
	send(owner, msg{Kind: CMD_SETTINGS_SET, S1: "chat.followUp", S2: `"auto"`}, "", "denied")
	send(owner, msg{Kind: CMD_SETTINGS_SET, S1: "other", S2: `"queue"`}, "", "denied")
	for key, value := range map[string]string{"chat.group": `"recent"`, "chat.sort": `"name"`, "translation.send": "true", "translation.language": `"ja"`, "translation.sendLanguage": `"zh-TW"`} {
		cmd := msg{Kind: CMD_SETTINGS_SET, S1: key, S2: value}
		send(viewer, cmd, "", "denied")
		send(owner, cmd, "", "accepted")
		cmd.S2 = `"invalid"`
		send(owner, cmd, "", "denied")
	}
	send(owner, msg{Kind: CMD_SETTINGS_SET, S1: "translation.send", S2: "false"}, "", "accepted")
	send(owner, msg{Kind: CMD_QUEUE, Thread: id, I1: YC_QUEUE_REMOVE, Seq: 991}, guard, "denied")
	child := send(owner, msg{Kind: CMD_FORK, Thread: id, S1: "quick 侧聊", Ver: 113}, guard, "accepted").Thread
	if child == id || child < 1 {
		t.Fatal("没有建立独立侧聊")
	}
	childGuard := state(child)
	// 确认框打开后新增了侧聊，不能按旧的数量删除。
	send(owner, msg{Kind: CMD_DELETE_THREAD, Thread: id, S1: "confirm"}, guard, "denied")
	send(owner, msg{Kind: CMD_REVERT, Thread: child}, childGuard, "denied")
	send(viewer, msg{Kind: CMD_DELETE_THREAD, Thread: child}, childGuard, "denied")
	send(owner, msg{Kind: CMD_DELETE_THREAD, Thread: child, I1: 1}, childGuard, "denied")
	send(owner, msg{Kind: CMD_DELETE_THREAD, Thread: child}, childGuard, "accepted")
	send(owner, msg{Kind: CMD_THREAD_MARK, Thread: id, I1: YC_MARK_ARCHIVE, Seq: 1}, guard, "accepted")
	send(owner, msg{Kind: CMD_PROMPT, Thread: id, S1: "quick"}, guard, "denied")
	send(owner, msg{Kind: CMD_THREAD_MARK, Thread: id, I1: YC_MARK_ARCHIVE}, guard, "accepted")
	send(owner, msg{Kind: CMD_RENAME_THREAD, Thread: id, S1: "仍能使用主会话"}, guard, "accepted")
}
