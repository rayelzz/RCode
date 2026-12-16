package main

import (
	"bytes"
	"encoding/json"
	"testing"
)

func TestMobileUsageScope(t *testing.T) {
	q := usageQuery{Range: "week", Group: "model", Source: "codex"}
	key, err := q.key(27)
	must(t, err)
	expect(t, key, "web=27;f.src=codex;")
	for _, bad := range []usageQuery{
		{Range: "week", Group: "profile"},
		{Range: "all", Group: "model"},
		{Range: "day", Group: "src", Source: "codex;web=0"},
		{Range: "day", Group: "provider", Project: "project\x00"},
		{Range: "custom", Group: "model", From: 2, To: 1},
	} {
		if _, err := bad.key(27); err == nil {
			t.Fatal("接受了无效的统计参数", bad)
		}
	}
	// 上一组筛选条件的结果可能晚到，不能覆盖现在的页面。
	b := browser{stats: resource(RK_USAGE, 0, 0, key+"range=week")}
	result := msg{Kind: EV_RES, I1: RK_USAGE, I3: RES_SNAP, S1: "web=27;range=week", Blob: []byte("{}")}
	if b.event(result) != nil {
		t.Fatal("切换筛选后仍收到旧统计")
	}
	result.S1 = b.stats.S1
	if b.event(result)["part"] != "stats" {
		t.Fatal("没有收到当前统计")
	}
}

func TestMobileQuotaProjection(t *testing.T) {
	raw := `{"at":12,"plan":"plus","stale":true,"account":"private@example.test","error":{"kind":"auth","text":"private provider error"},"windows":[{"name":"5h","used_pct":82,"detail":"private"}]}`
	packet := quotaEvent(msg{S1: "codex", I3: RES_SNAP, Blob: []byte(raw)})
	data, err := json.Marshal(packet)
	must(t, err)
	if bytes.Contains(data, []byte("private")) || !bytes.Contains(data, []byte(`"used_pct":82`)) || !bytes.Contains(data, []byte(`"kind":"auth"`)) {
		t.Fatal("额度数据应保留窗口和错误类别，剔除原始账号和服务端错误")
	}
}

func TestMobileTerminalPermissions(t *testing.T) {
	f := setup(t)
	// 原有只读邀请不含终端查看授权，新网关不能替它扩权。
	c := f.open(t, "web", f.pair(t, 1).S2)
	must(t, c.send(msg{Kind: CMD_REMOTE, S1: "terminals", Thread: f.root}))
	expect(t, c.event(t, "ack").S3, "denied")
	c.ready.Seq = 1
	b := browser{core: c}
	for _, op := range []string{"term.open", "term.claim", "term.resize", "term.input", "send", "deleteThread", "followUp"} {
		cmd := operation{ID: random(16), Op: op, Root: number(f.root), Generation: 1, Cols: 80, Rows: 24, Data: "YQ==", Thread: "1", Text: "hello", Intent: "confirm", Choice: ""}
		if op == "followUp" {
			cmd.Thread = "0"
			cmd.Choice = "steer"
		}
		if b.apply(cmd) != invalid {
			t.Fatal("只读终端不应接受", op)
		}
	}
}
