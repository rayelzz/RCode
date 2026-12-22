package main

import (
	"bytes"
	"encoding/json"
	"fmt"
	"net"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

type fixture struct {
	dir              string
	host             *exec.Cmd
	admin, ssh       *core
	env, web, origin string
	project, root    int64
	log              *bytes.Buffer
}

func must(t *testing.T, err error) {
	t.Helper()
	if err != nil {
		t.Fatal(err)
	}
}
func (c *core) wait(t *testing.T, accept func(msg) bool) msg {
	t.Helper()
	c.SetReadDeadline(time.Now().Add(12 * time.Second))
	defer c.SetReadDeadline(time.Time{})
	var seen []string
	for {
		m, err := c.next()
		if err != nil {
			t.Fatalf("等待后台 %v，最后收到 %v", err, seen)
		}
		if accept(m) {
			return m
		}
		if len(seen) == 16 {
			seen = seen[1:]
		}
		seen = append(seen, fmt.Sprintf("%d/%d/%d/%.16s", m.Kind, m.Thread, m.I1, m.S1))
	}
}
func (c *core) event(t *testing.T, name string) msg {
	t.Helper()
	return c.wait(t, func(m msg) bool { return m.Kind == EV_REMOTE && m.S1 == name })
}
func (c *core) control(t *testing.T, op, key, value string, i int, project int64) msg {
	t.Helper()
	c.SetReadDeadline(time.Now().Add(6 * time.Second))
	defer c.SetReadDeadline(time.Time{})
	r, e := c.request(msg{Kind: CMD_REMOTE, S1: op, S2: key, S3: value, I1: i, Project: project})
	must(t, e)
	return r
}
func expect(t *testing.T, got, want string) {
	t.Helper()
	if got != want {
		t.Fatalf("结果为 %q，预期 %q", got, want)
	}
}
func startCore(t *testing.T, dir string) *fixture {
	t.Helper()
	binary := os.Getenv("RCODE_TEST_HOST")
	if binary == "" {
		binary = "../build-dev/host/rcode-host"
	}
	if _, e := os.Stat(binary); e != nil {
		t.Skip("需先构建 rcode-host")
	}
	if dir == "" {
		dir = t.TempDir()
	}
	python, e := exec.LookPath("python3")
	must(t, e)
	script, e := filepath.Abs("../tests/mock_acp.py")
	must(t, e)
	if path := os.Getenv("RCODE_TEST_MOCK"); path != "" {
		script = path
	}
	configs := []map[string]any{{"id": "mock", "name": "测试模型", "command": python, "args": []string{"-I", script}, "env": map[string]string{"FIXTURE": "private-setting-value"}}, {"id": "other", "name": "第二个模型", "command": python, "args": []string{"-I", script}}}
	must(t, saveJSON(filepath.Join(dir, "agents.json"), configs))
	c := exec.Command(binary, "serve")
	c.Env = []string{"RCODE_DATA_DIR=" + dir, "HOME=" + dir, "TMPDIR=" + os.TempDir(), "SHELL=/bin/sh", "LANG=en_US.UTF-8", "PATH=/usr/bin:/bin", "RCODE_NO_TRAY=1", "RCODE_CORE_LINGER=0", "GIT_CONFIG_GLOBAL=/dev/null"}
	log := new(bytes.Buffer)
	c.Stderr = log
	c.Stdout = log
	must(t, c.Start())
	f := &fixture{dir: dir, host: c, log: log, web: random(32), origin: "https://localhost"}
	t.Cleanup(func() {
		if c.ProcessState == nil {
			c.Process.Kill()
			c.Wait()
		}
		if t.Failed() {
			t.Log(log.String())
		}
	})
	for end := time.Now().Add(8 * time.Second); time.Now().Before(end); {
		f.admin, e = admin(dir, false)
		if e == nil {
			break
		}
		time.Sleep(60 * time.Millisecond)
	}
	must(t, e)
	t.Cleanup(func() { f.admin.Close() })
	f.env = f.admin.ready.S2
	f.ssh = f.open(t, "ssh:"+random(16), "")
	f.ssh.wait(t, func(m msg) bool { return m.Kind == EV_HELLO })
	return f
}
func (f *fixture) open(t *testing.T, kind, secret string) *core {
	t.Helper()
	c, e := connect(f.dir, kind, secret, f.env, f.origin)
	must(t, e)
	t.Cleanup(func() { c.Close() })
	return c
}
func (f *fixture) add(t *testing.T, name string) (int64, int64) {
	t.Helper()
	dir := filepath.Join(f.dir, name)
	must(t, os.MkdirAll(dir, 0700))
	must(t, f.ssh.send(action(msg{Kind: CMD_ADD_PROJECT, S1: dir}, random(16), "")))
	m := f.ssh.wait(t, func(m msg) bool { return m.Kind == EV_PROJECT && m.S2 == dir })
	return m.Project, int64(m.I1)
}
func setup(t *testing.T) *fixture {
	t.Helper()
	f := startCore(t, "")
	f.project, f.root = f.add(t, "project")
	f.enable(t)
	return f
}
func (f *fixture) enable(t *testing.T) {
	t.Helper()
	expect(t, f.admin.control(t, "enable", f.origin, f.web, 0, 0).S1, "ok")
}
func (f *fixture) pair(t *testing.T, role int) msg {
	t.Helper()
	broker := f.open(t, "pair", f.web)
	defer broker.Close()
	invited := f.admin.control(t, "invite", "", "", role, f.project)
	expect(t, invited.S1, "invited")
	claimed := broker.control(t, "claim", invited.S2, "手机", 0, 0)
	expect(t, claimed.S1, "claimed")
	expect(t, broker.control(t, "claim", invited.S2, "另一个设备", 0, 0).S1, "used")
	pending := f.admin.control(t, "pending", "", "", 0, 0)
	expect(t, pending.S1, "pending")
	expect(t, pending.S4, claimed.S3)
	expect(t, broker.control(t, "complete", claimed.S2, "", 0, 0).S1, "waiting")
	expect(t, broker.control(t, "decide", pending.S2, "", 1, 0).S1, "denied")
	expect(t, f.admin.control(t, "decide", pending.S2, "", 1, 0).S1, "ok")
	paired := broker.control(t, "complete", claimed.S2, "", 0, 0)
	expect(t, paired.S1, "paired")
	expect(t, broker.control(t, "complete", claimed.S2, "", 0, 0).S1, "expired")
	return paired
}

func TestIsolation(t *testing.T) {
	f := setup(t)
	second := exec.Command(f.host.Path, "serve")
	second.Env = f.host.Env
	if e := second.Run(); e == nil || second.ProcessState.ExitCode() != 3 {
		t.Fatal("启动锁未拦住第二个写入者", e)
	}
	_, forbidden := f.add(t, "private-project")
	reader := f.pair(t, 1)
	if bad, e := connect(f.dir, "web", reader.S2, random(16), f.origin); e == nil {
		bad.Close()
		t.Fatal("未校验主机身份")
	}
	c := f.open(t, "web", reader.S2)
	seen := false
	c.wait(t, func(m msg) bool {
		if m.Kind == EV_SETTINGS || m.Kind == EV_UI_STATE || m.Kind == EV_BOT || m.Kind == EV_PROJECT && m.Project != f.project {
			t.Fatalf("越权事件 %d", m.Kind)
		}
		if m.Kind == EV_PROJECT {
			seen = true
		}
		return m.Kind == EV_HELLO
	})
	if !seen {
		t.Fatal("问候中缺少获准的项目")
	}
	check := f.open(t, "check", reader.S2)
	r, err := check.request(msg{Kind: CMD_REMOTE, S1: "root", Thread: forbidden})
	must(t, err)
	expect(t, r.S3, "denied")
	must(t, c.send(msg{Kind: CMD_QUIT}))
	must(t, c.send(msg{Kind: CMD_SUB, I1: RK_LOG}))
	must(t, c.send(msg{Kind: CMD_PROMPT, S1: "raw"}))
	must(t, c.send(msg{Kind: CMD_SUB, I1: RK_AGENTS}))
	c.wait(t, func(m msg) bool {
		if m.Kind == EV_RES && (m.I1 != RK_AGENTS || bytes.Contains(m.Blob, []byte("private-setting-value"))) {
			t.Fatal("只读设备收到了本机设置")
		}
		return m.Kind == EV_RES && m.I1 == RK_AGENTS
	})
	for _, cmd := range []msg{{Kind: CMD_NEW_THREAD, Project: f.project, S1: "mock", S2: "quick"}, {Kind: CMD_TERM_OPEN, Thread: f.root, I1: 80, I2: 24, Seq: 1}, {Kind: CMD_PERMISSION, S1: "allow"}} {
		must(t, c.send(action(cmd, random(16), "")))
		expect(t, c.event(t, "ack").S3, "denied")
	}
	expect(t, f.admin.control(t, "revoke", reader.S3, "", 0, 0).S1, "ok")
	for _, client := range []*core{c, check} {
		client.SetReadDeadline(time.Now().Add(2 * time.Second))
		if _, err := client.next(); err == nil {
			t.Fatal("撤销后连接未断开")
		} else if ne, ok := err.(net.Error); ok && ne.Timeout() {
			t.Fatal("撤销超时")
		}
	}
	if c, e := connect(f.dir, "web", reader.S2, f.env, f.origin); e == nil {
		c.Close()
		t.Fatal("已撤销会话重新登录")
	}
}

func TestSSHWindowBoundary(t *testing.T) {
	f := startCore(t, "")
	for _, cmd := range []msg{{Kind: CMD_TOOLBOX, S1: "status"}, {Kind: CMD_AGENT_AUTH, S1: "mock", I1: 1}, {Kind: CMD_QUIT, S1: "window"}} {
		id := random(16)
		must(t, f.ssh.send(action(cmd, id, "")))
		expect(t, f.ssh.wait(t, func(m msg) bool {
			return m.Kind == EV_REMOTE && m.S1 == "ack" && m.S2 == id
		}).S3, "denied")
	}
}

func TestRemoteTurn(t *testing.T) {
	f := setup(t)
	grant := f.pair(t, 2)
	c := f.open(t, "web", grant.S2)
	req := random(16)
	start := action(msg{Kind: CMD_NEW_THREAD, S1: "mock", S2: "请写入文件", Project: f.project}, req, "")
	must(t, c.send(start))
	var guard string
	c.wait(t, func(m msg) bool {
		if m.Kind == EV_REMOTE && m.S1 == "state" {
			guard = m.S2
		}
		return m.Kind == EV_REMOTE && m.S1 == "ack" && m.S2 == req && m.S3 == "accepted"
	})
	c.Close()
	c = f.open(t, "web", grant.S2)
	must(t, c.send(start))
	target := int64(0)
	var ask msg
	c.wait(t, func(m msg) bool {
		if m.Kind == EV_THREAD {
			if target != 0 && target != m.Thread {
				t.Fatal("重复会话")
			}
			target = m.Thread
		}
		if m.Kind == EV_REMOTE && m.S1 == "state" {
			guard = m.S2
		}
		if m.Kind == EV_SUMMARY && m.I1 > 0 {
			ask = m
		}
		return m.Kind == EV_REMOTE && m.S1 == "ack" && m.S2 == req && m.Thread == target && target != 0
	})
	if ask.I1 == 0 {
		ask = c.wait(t, func(m msg) bool {
			if m.Kind == EV_REMOTE && m.S1 == "state" {
				guard = m.S2
			}
			return m.Kind == EV_SUMMARY && m.Thread == target && m.I1 > 0
		})
	}
	var choices []map[string]any
	must(t, json.Unmarshal([]byte(ask.S2), &choices))
	if len(choices) == 0 {
		t.Fatal("缺少审批选项")
	}
	must(t, c.send(action(msg{Kind: CMD_PERMISSION, Thread: target, Seq: ask.Seq, S1: "bogus"}, random(16), guard)))
	expect(t, c.event(t, "ack").S3, "denied")
	old := guard
	id := random(16)
	answer := msg{Kind: CMD_PERMISSION, Thread: target, Seq: ask.Seq, S1: "allow"}
	must(t, c.send(action(answer, id, old)))
	expect(t, c.event(t, "ack").S3, "accepted")
	must(t, c.send(action(answer, random(16), old)))
	duplicate := c.event(t, "ack").S3
	if duplicate != "stale" && duplicate != "resolved" {
		t.Fatal(duplicate)
	}
	must(t, c.send(action(msg{Kind: CMD_CANCEL, Thread: target}, id, old)))
	expect(t, c.event(t, "ack").S3, "conflict")
	must(t, c.send(action(msg{Kind: CMD_CANCEL, Thread: target}, random(16), old)))
	expect(t, c.event(t, "ack").S3, "stale")
	for end := time.Now().Add(4 * time.Second); ; {
		if _, e := os.Stat(filepath.Join(f.dir, "project", "mock-output.txt")); e == nil {
			break
		}
		if time.Now().After(end) {
			t.Fatal("授权后文件未写到目标项目")
		}
		time.Sleep(50 * time.Millisecond)
	}
	must(t, c.send(msg{Kind: CMD_SUB, I1: RK_ITEMS, Thread: target}))
	c.wait(t, func(m msg) bool { return m.Kind == EV_RES && m.I1 == RK_ITEMS })
	must(t, c.send(msg{Kind: CMD_SUB, I1: RK_PAGE, Thread: target}))
	page := c.wait(t, func(m msg) bool { return m.Kind == EV_RES && m.I1 == RK_PAGE })
	if !strings.Contains(string(page.Blob), "请写入文件") {
		t.Fatalf("未恢复历史 %d %d", page.I3, len(page.Blob))
	}
	expect(t, f.admin.control(t, "read", grant.S3, "", 0, 0).S1, "ok")
	reader := f.open(t, "web", grant.S2)
	if reader.ready.I1 != 1 || reader.ready.Base <= 1 {
		t.Fatal("降权后仍为可操作")
	}
}
