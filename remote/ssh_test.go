package main

import (
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"net"
	"os"
	"path/filepath"
	"strings"
	"testing"
	"time"
)

// 只接入明确指定的隔离 SSH 测试环境。模拟模型写入容器里的临时 Git 仓库。
func TestIsolatedSSH(t *testing.T) {
	id := os.Getenv("RCODE_TEST_SSH_ENV")
	if id == "" {
		t.Skip("需要临时 SSH 测试主机")
	}
	route, e := loadRoute(dataDir(), id)
	must(t, e)
	if route.Address != "rcode-fixture" || os.Getenv("RCODE_SSH_CONFIG") == "" {
		t.Fatal("需要独立测试配置")
	}
	ctx, cancel := context.WithTimeout(context.Background(), 45*time.Second)
	defer cancel()
	device := random(16)
	wrong := route
	wrong.Fingerprint = strings.Repeat("0", 64)
	if p, e := wrong.openPeer(ctx, device, "bridge", false); !errors.Is(e, errIdentity) {
		if p != nil {
			p.close()
		}
		t.Fatal("接受了不一致的主机指纹", e)
	}
	file := filepath.Join(t.TempDir(), "远端附件.txt")
	data := bytes.Repeat([]byte("附件数据\n"), 200000)
	must(t, os.WriteFile(file, data, 0600))
	remotePath, e := route.put(ctx, device, file)
	must(t, e)
	if !strings.HasSuffix(remotePath, sum(data)+"-远端附件.txt") || !strings.HasPrefix(remotePath, "/home/dev/"+product.folder+"/remote/files/"+device+"/ssh/") {
		t.Fatal("未转换成本次连接的远端附件")
	}
	t.Log("主机指纹保护和独立附件传输通过")
	p, e := route.openPeer(ctx, device, "bridge", false)
	must(t, e)
	defer func() {
		if p != nil {
			p.close()
		}
	}()
	send := func(m msg) { t.Helper(); must(t, writePacket(p.in, m.encode())) }
	next := func() msg {
		t.Helper()
		raw, e := readPacket(p.out)
		must(t, e)
		m, e := decode(raw)
		must(t, e)
		return m
	}
	var project int64
	for {
		m := next()
		if m.Kind == EV_PROJECT && m.S2 == "/home/dev/project" {
			project = m.Project
		}
		if m.Kind == EV_HELLO {
			break
		}
	}
	if project == 0 {
		t.Fatal("测试项目未注册")
	}
	req, text := random(16), "SSH 重连 "+random(6)
	files, _ := json.Marshal([]string{remotePath})
	original := action(msg{Kind: CMD_NEW_THREAD, Project: project, S1: "mock", S2: text, S3: string(files)}, req, "")
	send(original)
	var thread int64
	for {
		m := next()
		if m.Kind == EV_THREAD && strings.Contains(m.S1, text) {
			thread = m.Thread
			break
		}
	}
	// 已看到主机开始处理，故意在读取操作回执前结束 SSH。
	p.close()
	p, e = route.openPeer(ctx, device, "bridge", false)
	must(t, e)
	send(msg{Kind: CMD_REMOTE, S1: "status", S2: req})
	var guard string
	var ask int
	var received bool
	for !received || ask == 0 {
		m := next()
		if m.Kind == EV_REMOTE && m.S1 == "state" && m.Thread == thread {
			guard = m.S2
		}
		if m.Kind == EV_SUMMARY && m.Thread == thread && m.I1 > 0 {
			ask = m.Seq
		}
		if m.Kind == EV_REMOTE && m.S1 == "ack" && m.S2 == req {
			if m.S3 != "accepted" || m.Thread != thread {
				t.Fatal("断线回执不一致", m.S3)
			}
			received = true
		}
	}
	send(original)
	for {
		m := next()
		if m.Kind == EV_REMOTE && m.S1 == "ack" && m.S2 == req {
			if m.S3 != "accepted" || m.Thread != thread {
				t.Fatal("重复投递了新会话")
			}
			break
		}
	}
	send(action(msg{Kind: CMD_PERMISSION, Thread: thread, Seq: ask, S1: "reject"}, random(16), guard))
	for {
		m := next()
		if m.Kind == EV_STATUS && m.Thread == thread && m.I1 == 0 {
			break
		}
	}
	t.Log("真实 SSH 中断、查询原结果、重复请求去重、在原任务继续审批通过")
	p.close()
	p, e = route.openPeer(ctx, device, "bridge", false)
	must(t, e)
	count := 0
	for {
		m := next()
		if m.Kind == EV_THREAD && strings.Contains(m.S1, text) {
			count++
		}
		if m.Kind == EV_HELLO {
			break
		}
	}
	if count != 1 {
		t.Fatalf("重连后该任务出现了 %d 次", count)
	}
}

// 验证携带文件基线的桌面消息在发送之前就转换为摘要，绝不以重连后看到的磁盘状态覆盖。
func TestDesktopBase(t *testing.T) {
	var data bytes.Buffer
	a, b := net.Pipe()
	defer a.Close()
	defer b.Close()
	w := &window{dir: t.TempDir(), pending: map[string]pending{}}
	x := exchange{ui: &core{Conn: a}, w: w, p: &peer{in: nopWriter{&data}}, saves: map[string]msg{}}
	before := "编辑时内容"
	m := msg{Kind: CMD_SAVE_FILE, Thread: 2, S1: "README.md", S2: "ok", I1: 2, S3: before, present: 4}
	must(t, x.outgoing(context.Background(), m))
	raw, e := readPacket(&data)
	must(t, e)
	env, e := decode(raw)
	must(t, e)
	save, e := decode(env.Blob)
	must(t, e)
	if save.S3 != sum([]byte(before)) || bytes.Contains(raw, []byte(before)) {
		t.Fatal("错误的文件版本")
	}
}

type nopWriter struct{ *bytes.Buffer }

func (nopWriter) Close() error { return nil }
