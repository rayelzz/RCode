// 管理操作只走本机私有通道或已核对的 SSH 主机。网页网关没有签发邀请或审批设备的接口。
package main

import (
	"bufio"
	"context"
	"encoding/base64"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"time"

	qrcode "github.com/skip2/go-qrcode"
)

type control struct {
	Op      string `json:"op"`
	Route   Route  `json:"route"`
	Env     string `json:"env"`
	Mode    string `json:"mode"`
	Source  string `json:"source"`
	Path    string `json:"path"`
	Origin  string `json:"origin"`
	Listen  string `json:"listen"`
	Cert    string `json:"cert"`
	Key     string `json:"key"`
	Proxy   bool   `json:"proxy"`
	Label   string `json:"label"`
	Device  string `json:"device"`
	Project string `json:"project"`
	Operate bool   `json:"operate"`
}

func startWeb(dir string, c *core, v control) error {
	label := strings.TrimSpace(v.Label)
	if label == "" {
		label, _ = os.Hostname()
	}
	if len(label) > 128 || strings.ContainsAny(label, "\n\r\x00") {
		return errors.New("主机名称无效")
	}
	cfg := webConfig{Env: c.ready.S2, Fingerprint: c.ready.S3, Label: label, Origin: strings.TrimSuffix(strings.TrimSpace(v.Origin), "/"),
		Listen: v.Listen, Proxy: v.Proxy, Cert: v.Cert, Key: v.Key, Gateway: random(32)}
	if err := cfg.validate(); err != nil {
		return err
	}
	if _, err := gatewayCommand(dir, "check"); err == nil {
		return errors.New("网关正在运行，请先关闭已有入口再更换配置")
	}
	socket, err := net.Listen("tcp", cfg.Listen)
	if err != nil {
		return errors.New("该监听端口已占用或当前主机没有这个地址")
	}
	socket.Close()
	if err = saveJSON(private(dir, "gateway.json"), cfg); err != nil {
		return err
	}
	ack, err := c.request(msg{Kind: CMD_REMOTE, S1: "enable", S2: cfg.Origin, S3: cfg.Gateway})
	if err != nil || ack.S1 != "ok" {
		return errors.New("工作主机未能启用手机访问")
	}
	if err = startDetached(dir, executable(), "gateway"); err != nil {
		return err
	}
	for end := time.Now().Add(5 * time.Second); time.Now().Before(end); {
		if env, e := gatewayCommand(dir, "check"); e == nil && env == cfg.Env {
			return nil
		}
		time.Sleep(80 * time.Millisecond)
	}
	return errors.New("网关未能启动，请检查主机上的监听地址与证书")
}

func webStatus(dir string, c *core) (object, error) {
	projects, devices := []object{}, []object{}
	out := object{"environment": c.ready.S2, "fingerprint": c.ready.S3, "busy": c.ready.I2, "version": version}
	label, _ := os.Hostname()
	out["label"] = label
	if e := c.send(command("devices")); e != nil {
		return nil, e
	}
	for {
		m, e := c.next()
		if e != nil {
			return nil, e
		}
		if m.Kind != EV_REMOTE {
			continue
		}
		switch m.S1 {
		case "device":
			devices = append(devices, object{"device": m.S2, "name": m.S3, "role": m.I1, "project": number(m.Project), "origin": m.S4, "last": m.Ver, "connected": m.I2 > 0})
		case "project":
			projects = append(projects, object{"project": number(m.Project), "name": m.S2, "path": m.S3})
		case "ok":
			out["projects"], out["devices"], out["origin"], out["busy"] = projects, devices, m.S2, m.I1
			out["terminals"], out["connections"] = m.I2, m.I3
			env, err := gatewayCommand(dir, "check")
			out["running"] = err == nil && env == c.ready.S2
			var cfg webConfig
			if loadJSON(private(dir, "gateway.json"), &cfg) == nil && cfg.Env == c.ready.S2 {
				out["listen"], out["proxy"], out["label"] = cfg.Listen, cfg.Proxy, cfg.Label
			}
			return out, nil
		}
	}
}

func checkRoute(ctx context.Context, dir string, c *core) (object, error) {
	m, e := webStatus(dir, c)
	if e != nil {
		return nil, e
	}
	origin := m["origin"].(string)
	if origin == "" {
		return nil, errors.New("请先配置手机入口")
	}
	client := &http.Client{Timeout: 6 * time.Second, CheckRedirect: func(_ *http.Request, _ []*http.Request) error { return http.ErrUseLastResponse }}
	req, e := http.NewRequestWithContext(ctx, "GET", origin+"/.well-known/rcode/environment", nil)
	if e != nil {
		return nil, e
	}
	res, e := client.Do(req)
	if e != nil {
		if strings.Contains(e.Error(), "certificate") {
			return nil, errors.New("证书不受信任或与域名不匹配")
		}
		return nil, errors.New("从主机无法访问该 HTTPS 入口，请检查域名、网络和代理配置")
	}
	defer res.Body.Close()
	var x struct{ Environment, Fingerprint string }
	if res.StatusCode != 200 || json.NewDecoder(io.LimitReader(res.Body, 8192)).Decode(&x) != nil {
		return nil, errors.New("入口未返回有效的 RCode 信息")
	}
	if x.Environment != c.ready.S2 || x.Fingerprint != c.ready.S3 {
		return nil, errIdentity
	}
	return object{"ok": true}, nil
}

func hostOperation(ctx context.Context, dir string, v control) (object, error) {
	if v.Op == "folders" {
		f, e := listFolder(v.Path)
		return object{"folder": f}, e
	}
	if v.Op == "resume" {
		c, e := admin(dir, true)
		if e != nil {
			return nil, e
		}
		defer c.Close()
		return object{"ok": true}, startDetached(dir, executable(), "gateway")
	}
	c, e := admin(dir, true)
	if e != nil {
		return nil, e
	}
	defer c.Close()
	c.SetDeadline(time.Now().Add(15 * time.Second))
	if v.Env != "" && v.Env != c.ready.S2 {
		return nil, errIdentity
	}
	cmd := command(v.Op)
	switch v.Op {
	case "agents":
		return agentStatus(dir, c.ready.S2)
	case "devices":
		return webStatus(dir, c)
	case "check":
		return checkRoute(ctx, dir, c)
	case "enable":
		if e = startWeb(dir, c, v); e != nil {
			return nil, e
		}
		return webStatus(dir, c)
	case "invite":
		cmd.S2 = "terminal-view"
		if env, e := gatewayCommand(dir, "check"); e != nil || env != c.ready.S2 {
			return nil, errors.New("请先启动手机访问服务")
		}
		cmd.I1 = 1
		if v.Operate {
			cmd.I1 = 2
		}
		cmd.Project = idOf(v.Project)
		if cmd.Project == 0 && v.Project != "0" {
			return nil, errors.New("请明确选择授权项目或全部普通项目")
		}
	case "approve", "reject":
		if !validID(v.Device) {
			return nil, errors.New("申请编号无效")
		}
		cmd.S1, cmd.S2 = "decide", v.Device
		if v.Op == "approve" {
			cmd.I1 = 1
		}
	case "revoke", "read":
		if !validID(v.Device) {
			return nil, errors.New("设备编号无效")
		}
		cmd.S2 = v.Device
	case "pending", "disable":
	case "stop":
		if v.Env == "" {
			return nil, errors.New("只能停止选定的远端独立主机")
		}
		if c.ready.I2 > 0 {
			return nil, errors.New("主机还有运行中的任务或终端")
		}
		if _, e = gatewayCommand(dir, "check"); e == nil {
			return nil, errors.New("请先关闭手机入口")
		}
	default:
		return nil, invalid
	}
	r, e := c.request(cmd)
	if e != nil {
		return nil, e
	}
	switch r.S1 {
	case "ok":
		if v.Op == "disable" {
			gatewayCommand(dir, "stop")
			os.Remove(private(dir, "gateway.json"))
		}
		return object{"ok": true}, nil
	case "invited":
		link := r.S3 + "/?env=" + c.ready.S2 + "&fp=" + c.ready.S3 + "#pair=" + r.S2
		data, e := qrcode.Encode(link, qrcode.Medium, 360)
		if e != nil {
			return nil, e
		}
		return object{"link": link, "qr": "data:image/png;base64," + base64.StdEncoding.EncodeToString(data), "expires": r.Ver, "role": r.I1, "project": number(r.Project)}, nil
	case "pending", "waiting", "expired":
		return object{"status": r.S1, "device": r.S2, "name": r.S3, "code": r.S4, "expires": r.Ver, "role": r.I1, "decision": r.I2, "project": number(r.Project)}, nil
	case "busy":
		return nil, errors.New("主机仍有运行中的任务，服务已保留")
	default:
		return nil, errors.New("主机拒绝了请求，权限、项目或邀请状态已更新")
	}
}

func serveControl(ctx context.Context, dir string) error {
	input := bufio.NewReader(os.Stdin)
	id, e := accept(dir, input)
	if e != nil {
		return e
	}
	var v control
	dec := json.NewDecoder(io.LimitReader(input, 16384))
	dec.DisallowUnknownFields()
	if dec.Decode(&v) != nil || v.Env != id.Env {
		return errIdentity
	}
	out, err := hostOperation(ctx, dir, v)
	if err != nil {
		return printJSON(object{"error": err.Error()})
	}
	return printJSON(out)
}
func (r Route) control(ctx context.Context, v control) (object, error) {
	p, e := r.openPeer(ctx, random(16), "administrate", true)
	if e != nil {
		return nil, e
	}
	defer p.close()
	if e = json.NewEncoder(p.in).Encode(v); e != nil {
		return nil, e
	}
	var result object
	if e = json.NewDecoder(io.LimitReader(p.out, 2<<20)).Decode(&result); e != nil {
		return nil, errOffline
	}
	if s, ok := result["error"].(string); ok {
		return nil, errors.New(s)
	}
	return result, nil
}

// 无显示器的工作主机可以直接在登录终端管理配对。
func controlCLI(ctx context.Context, dir string, args []string) error {
	if len(args) == 0 {
		return errors.New("用法  mobile start | check | invite | pending | approve | reject | devices | read | revoke | resume | stop")
	}
	var v control
	v.Op = args[0]
	fs := flag.NewFlagSet("mobile", flag.ContinueOnError)
	fs.StringVar(&v.Origin, "origin", "", "手机访问的 HTTPS 入口")
	fs.StringVar(&v.Label, "label", "", "手机上显示的工作主机名")
	fs.StringVar(&v.Listen, "listen", "127.0.0.1:8246", "主机监听的 IP 和端口")
	fs.StringVar(&v.Cert, "cert", "", "证书链路径")
	fs.StringVar(&v.Key, "key", "", "私钥文件路径")
	fs.BoolVar(&v.Proxy, "proxy", false, "由本机反向代理终止 HTTPS")
	fs.StringVar(&v.Device, "device", "", "配对申请或设备编号")
	fs.StringVar(&v.Project, "project", "", "项目编号，0 表示所有普通项目")
	fs.BoolVar(&v.Operate, "operate", false, "允许执行任务和操作终端，默认只读（含查看已有终端输出）")
	png := fs.String("qr", "", "把配对二维码保存为 PNG")
	if e := fs.Parse(args[1:]); e != nil {
		return e
	}
	if v.Op == "start" {
		v.Op = "enable"
	}
	if v.Op == "stop" {
		v.Op = "disable"
	}
	if v.Cert != "" {
		v.Cert, _ = filepath.Abs(v.Cert)
	}
	if v.Key != "" {
		v.Key, _ = filepath.Abs(v.Key)
	}
	out, e := hostOperation(ctx, dir, v)
	if e != nil {
		return e
	}
	if v.Op == "invite" {
		if *png != "" {
			_, part, _ := strings.Cut(out["qr"].(string), ",")
			data, e := base64.StdEncoding.DecodeString(part)
			if e != nil {
				return e
			}
			if _, e = os.Lstat(*png); !os.IsNotExist(e) {
				return fmt.Errorf("文件已存在，请指定新路径")
			}
			if e = writePrivate(*png, data); e != nil {
				return e
			}
		}
		delete(out, "qr")
	}
	return printJSON(out)
}
