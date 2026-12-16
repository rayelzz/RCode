package main

import (
	"bytes"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

func TestFileConflict(t *testing.T) {
	f := setup(t)
	path := filepath.Join(f.dir, "project", "note.txt")
	before := []byte("初始内容\n")
	must(t, os.WriteFile(path, before, 0600))
	write := func(expected []byte, text string, ok int) {
		t.Helper()
		save := msg{Kind: CMD_SAVE_FILE, Thread: f.root, S1: "note.txt", I1: len(text), S2: text, S3: sum(expected)}
		must(t, f.ssh.send(action(save, random(16), "")))
		result := f.ssh.wait(t, func(m msg) bool { return m.Kind == EV_FILE_SAVED && m.S1 == "note.txt" })
		if result.I1 != ok {
			t.Fatalf("保存结果与预期不符 %d %s", result.I1, result.S2)
		}
	}
	other := []byte("第三方已经更新\n")
	must(t, os.WriteFile(path, other, 0600))
	write(before, "覆盖", 0)
	got, e := os.ReadFile(path)
	must(t, e)
	if !bytes.Equal(got, other) {
		t.Fatal("覆盖了他人的修改")
	}
	write(got, "核对后的新内容", 1)
	updated, e := os.ReadFile(path)
	must(t, e)
	expect(t, string(updated), "核对后的新内容")
}

func TestTermLease(t *testing.T) {
	f := setup(t)
	a, b := f.pair(t, 2), f.pair(t, 2)
	one, two := f.open(t, "web", a.S2), f.open(t, "web", b.S2)
	open := func(c *core, gen int) {
		t.Helper()
		must(t, c.send(action(msg{Kind: CMD_TERM_OPEN, Thread: f.root, I1: 72, I2: 20, Seq: gen}, random(16), "")))
		expect(t, c.event(t, "ack").S3, "accepted")
	}
	claim := func(c *core, gen int) uint64 {
		t.Helper()
		must(t, c.send(msg{Kind: CMD_REMOTE, S1: "claim", Thread: f.root, Seq: gen}))
		return c.event(t, "lease").Ver
	}
	send := func(c *core, gen int, lease, seq uint64, raw string) {
		t.Helper()
		must(t, c.send(msg{Kind: CMD_TERM_INPUT, Thread: f.root, Seq: gen, Base: seq, Ver: lease, I1: len(raw), S1: raw}))
	}
	open(one, 1)
	one.wait(t, func(m msg) bool { return m.Kind == EV_TERM_DATA && m.Seq == 1 })
	aLease := claim(one, 1)
	open(two, 2)
	bLease := claim(two, 2)
	one.event(t, "released")
	send(one, 1, aLease, 1, "echo 被拒绝 >> lease.log\n")
	one.event(t, "released")
	send(two, 2, bLease, 1, "echo 新设备 >> lease.log\n")
	send(two, 2, bLease, 1, "echo 重复按键 >> lease.log\n")
	two.event(t, "released")
	two.Close()
	two = f.open(t, "web", b.S2)
	open(two, 3)
	send(two, 2, bLease, 2, "echo 旧连接 >> lease.log\n")
	two.event(t, "released")
	fresh := claim(two, 3)
	send(two, 3, fresh, 1, "echo 重连 >> lease.log\n")
	path := filepath.Join(f.dir, "project", "lease.log")
	for end := time.Now().Add(6 * time.Second); ; {
		got, _ := os.ReadFile(path)
		if bytes.Contains(got, []byte("重连")) || time.Now().After(end) {
			expect(t, string(got), "新设备\n重连\n")
			break
		}
		time.Sleep(40 * time.Millisecond)
	}
}

func TestIdentityDurableAndExpired(t *testing.T) {
	f := setup(t)
	grant := f.pair(t, 2)
	c := f.open(t, "web", grant.S2)
	id := random(16)
	m := action(msg{Kind: CMD_NEW_THREAD, Project: f.project, S1: "mock", S2: "quick recovery"}, id, "")
	must(t, c.send(m))
	done := c.event(t, "ack")
	expect(t, done.S3, "accepted")
	c.wait(t, func(m msg) bool { return m.Kind == EV_STATUS && m.Thread == done.Thread && m.I1 == 0 })
	must(t, f.host.Process.Kill())
	f.host.Wait()
	f2 := startCore(t, f.dir)
	expect(t, f2.env, f.env)
	expect(t, f2.admin.ready.S3, f.admin.ready.S3)
	if f2.admin.ready.Ver == f.admin.ready.Ver {
		t.Fatal("重启沿用了旧版本")
	}
	c = f2.open(t, "web", grant.S2)
	must(t, c.send(m))
	got := c.event(t, "ack")
	if got.Thread != done.Thread || got.S3 != done.S3 {
		t.Fatal("重启后未恢复回执")
	}
	// 模拟 30 天没有用户活动。只操作这个测试目录的授权库。
	must(t, f2.host.Process.Kill())
	f2.host.Wait()
	sql := exec.Command("python3", "-c", "import sqlite3,sys; c=sqlite3.connect(sys.argv[1]); c.execute('update device set last=last-2592001'); c.commit()", filepath.Join(f.dir, "remote.sqlite"))
	must(t, sql.Run())
	f3 := startCore(t, f.dir)
	if c, e := connect(f3.dir, "web", grant.S2, f3.env, f.origin); e == nil {
		c.Close()
		t.Fatal("闲置设备仍能访问")
	}
}

func TestModelRevision(t *testing.T) {
	f := setup(t)
	a := f.pair(t, 2)
	client := f.open(t, "web", a.S2)
	must(t, client.send(action(msg{Kind: CMD_NEW_THREAD, Project: f.project, S1: "mock", S2: "quick switch"}, random(16), "")))
	ack := client.event(t, "ack")
	id := ack.Thread
	var guard string
	client.wait(t, func(m msg) bool {
		if m.Kind == EV_REMOTE && m.S1 == "state" && m.Thread == id && m.I1 == 0 && m.I2 >= 1 {
			guard = m.S2
			return true
		}
		return false
	})
	other := f.open(t, "web", a.S2)
	other.wait(t, func(m msg) bool { return m.Kind == EV_HELLO })
	must(t, other.send(action(msg{Kind: CMD_SET_AGENT, Thread: id, S1: "other"}, random(16), guard)))
	expect(t, other.event(t, "ack").S3, "accepted")
	must(t, client.send(action(msg{Kind: CMD_PROMPT, Thread: id, S1: "不该交给新执行者"}, random(16), guard)))
	expect(t, client.event(t, "ack").S3, "stale")
	state := client.event(t, "state")
	if state.S2 == guard || state.S3 != "other" {
		t.Fatal("新配置未同步")
	}
	must(t, client.send(action(msg{Kind: CMD_PROMPT, Thread: id, S1: "quick 确认切换"}, random(16), state.S2)))
	expect(t, client.event(t, "ack").S3, "accepted")
	client.wait(t, func(m msg) bool {
		return m.Kind == EV_REMOTE && m.S1 == "state" && m.Thread == id && m.I1 == 0 && m.I2 == 2
	})
	// 预选不会改变图标。实际交接后，已连接和重新连接的设备都应看到相同的历史。
	for _, c := range []*core{other, f.open(t, "web", a.S2)} {
		var active string
		marks := c.wait(t, func(m msg) bool {
			if m.Thread == id && m.Kind == EV_THREAD {
				active = m.S2
			}
			return m.Thread == id && m.Kind == EV_MARKS
		})
		history, _ := (&gateway{}).event(c.ready, marks)["previousAgents"].([]string)
		if active != "other" || len(history) != 1 || history[0] != "mock" {
			t.Fatalf("会话当前 Agent 为 %q，历史为 %v", active, history)
		}
	}
}

func TestReissueAndDeny(t *testing.T) {
	f := setup(t)
	c := f.open(t, "pair", f.web)
	invite := func() msg { return f.admin.control(t, "invite", "", "", 1, f.project) }
	old, newest := invite(), invite()
	if old.S2 == newest.S2 || strings.Contains(newest.S2, f.env) {
		t.Fatal("邀请未轮换")
	}
	expect(t, c.control(t, "claim", old.S2, "手机", 0, 0).S1, "used")
	reply := c.control(t, "claim", newest.S2, "手机", 0, 0)
	pending := f.admin.control(t, "pending", "", "", 0, 0)
	expect(t, f.admin.control(t, "decide", pending.S2, "", 0, 0).S1, "ok")
	expect(t, c.control(t, "complete", reply.S2, "", 0, 0).S1, "rejected")
	expect(t, f.admin.control(t, "decide", pending.S2, "", 1, 0).S1, "denied")
}

// 用隔离数据库模拟请求已登记但进程未能写入最终结果。重连只允许查询，不再执行。
func TestPendingReceiptAndActiveDevice(t *testing.T) {
	f := setup(t)
	grant := f.pair(t, 2)
	id := random(16)
	create := func(text string) msg {
		return action(msg{Kind: CMD_NEW_THREAD, Project: f.project, S1: "mock", S2: text}, id, "")
	}
	c := f.open(t, "web", grant.S2)
	must(t, c.send(create("quick pending")))
	done := c.event(t, "ack")
	expect(t, done.S3, "accepted")
	c.wait(t, func(m msg) bool { return m.Kind == EV_STATUS && m.Thread == done.Thread && m.I1 == 0 })
	restart := func(current *fixture, sql string) *fixture {
		t.Helper()
		must(t, current.host.Process.Kill())
		current.host.Wait()
		cmd := exec.Command("python3", "-c", "import sqlite3,sys; c=sqlite3.connect(sys.argv[1]); c.executescript(sys.argv[2]); c.commit()", filepath.Join(f.dir, "remote.sqlite"), sql)
		must(t, cmd.Run())
		return startCore(t, f.dir)
	}
	// 第 29 天操作一次，再过两天仍能访问。后台心跳本身不作为操作。
	f2 := restart(f, "UPDATE request SET result='unknown', target=0; UPDATE device SET last=last-29*86400;")
	c = f2.open(t, "web", grant.S2)
	must(t, c.send(create("quick pending")))
	expect(t, c.event(t, "ack").S3, "unknown")
	must(t, c.send(create("quick 不同内容")))
	expect(t, c.event(t, "ack").S3, "conflict")
	must(t, c.send(command("touch")))
	must(t, c.send(msg{Kind: CMD_REMOTE, S1: "status", S2: id}))
	expect(t, c.event(t, "ack").S3, "unknown")
	f3 := restart(f2, "UPDATE device SET last=last-2*86400;")
	c = f3.open(t, "web", grant.S2)
	threads := map[int64]bool{}
	c.wait(t, func(m msg) bool {
		if m.Kind == EV_THREAD {
			threads[m.Thread] = true
		}
		return m.Kind == EV_HELLO
	})
	if len(threads) != 1 || !threads[done.Thread] {
		t.Fatal("不确定结果被重放")
	}
}

// SSH 工作窗口和手机用同一份审批状态同时作出相反选择，最终结果还要与模型实际写盘行为一致。
func TestCompetingApprovals(t *testing.T) {
	f := setup(t)
	phone := f.open(t, "web", f.pair(t, 2).S2)
	must(t, phone.send(action(msg{Kind: CMD_NEW_THREAD, S1: "mock", S2: "审批竞争", Project: f.project}, random(16), "")))
	var guard string
	ask := phone.wait(t, func(m msg) bool {
		if m.Kind == EV_REMOTE && m.S1 == "state" {
			guard = m.S2
		}
		return m.Kind == EV_SUMMARY && m.I1 > 0
	})
	gate := make(chan struct{})
	sent := make(chan error, 2)
	desktopID, phoneID := random(16), random(16)
	send := func(c *core, id, choice string) {
		<-gate
		sent <- c.send(action(msg{Kind: CMD_PERMISSION, Seq: ask.Seq, Thread: ask.Thread, S1: choice}, id, guard))
	}
	go send(f.ssh, desktopID, "allow")
	go send(phone, phoneID, "reject")
	close(gate)
	must(t, <-sent)
	must(t, <-sent)
	result := func(c *core, id string) string {
		return c.wait(t, func(m msg) bool {
			return m.Kind == EV_REMOTE && m.S1 == "ack" && m.S2 == id
		}).S3
	}
	desktop, mobile := result(f.ssh, desktopID), result(phone, phoneID)
	first, second := desktop, mobile
	if mobile == "accepted" {
		first, second = mobile, desktop
	}
	if first != "accepted" || (second != "stale" && second != "resolved") {
		t.Fatalf("同一个请求没有唯一答案，桌面 %s，手机 %s", desktop, mobile)
	}
	phone.wait(t, func(m msg) bool { return m.Kind == EV_STATUS && m.Thread == ask.Thread && m.I1 == 0 })
	_, err := os.Stat(filepath.Join(f.dir, "project", "mock-output.txt"))
	if (desktop == "accepted" && err != nil) || (mobile == "accepted" && !os.IsNotExist(err)) {
		t.Fatalf("审批与真实写入结果不一致，桌面 %s，手机 %s，文件 %v", desktop, mobile, err)
	}
	t.Logf("桌面 %s，手机 %s，文件已写入 %v", desktop, mobile, err == nil)
}
