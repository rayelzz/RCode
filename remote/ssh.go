// SSH 只执行固定的探测、安装和接入命令。目录和用户操作经标准输入传递。
package main

import (
	"bufio"
	"bytes"
	"context"
	"encoding/json"
	"errors"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"runtime"
	"sort"
	"strconv"
	"strings"
	"time"
)

type Route struct {
	Address     string `json:"address"`
	Port        int    `json:"port,omitempty"`
	Label       string `json:"label"`
	Env         string `json:"env,omitempty"`
	Fingerprint string `json:"fingerprint,omitempty"`
	Platform    string `json:"platform,omitempty"`
	Updated     int64  `json:"updated,omitempty"`
}
type Probe struct {
	Route
	Compatible bool              `json:"compatible"`
	Host       string            `json:"host"`
	User       string            `json:"user"`
	Jump       string            `json:"jump,omitempty"`
	Directory  string            `json:"directory"`
	Version    string            `json:"version,omitempty"`
	Target     string            `json:"target"`
	Space      int64             `json:"space"`
	Bytes      int64             `json:"bytes,omitempty"`
	Running    bool              `json:"running"`
	Busy       int               `json:"busy"`
	Writable   bool              `json:"writable"`
	Agents     map[string]string `json:"agents"`
}

var addressPattern = regexp.MustCompile(`^(?:[a-zA-Z0-9_][a-zA-Z0-9_.-]*@)?(?:[a-zA-Z0-9_][a-zA-Z0-9_.-]*|[a-fA-F0-9:]+(?:%[a-zA-Z0-9]+)?)$`)
var safeVersion = regexp.MustCompile(`^[a-zA-Z0-9][a-zA-Z0-9._-]{0,79}$`)
var errIdentity = errors.New("目标环境身份发生变化，已阻止连接。请在环境管理中核对主机指纹")
var errOffline = errors.New("未能连接 SSH，请检查地址、认证和主机指纹")

func (r Route) valid() bool {
	return len(r.Address) <= 255 && addressPattern.MatchString(r.Address) && r.Port >= 0 && r.Port <= 65535 && len(r.Label) <= 128 && !strings.ContainsAny(r.Label, "\r\n\x00")
}
func (r Route) match(env, fp string) bool {
	return validID(env) && len(fp) == 64 && r.Env == env && r.Fingerprint == fp
}
func (r Route) command(ctx context.Context, server string, interactive bool) (*exec.Cmd, error) {
	if !r.valid() {
		return nil, errors.New("SSH 地址或端口格式错误")
	}
	a := []string{"-T", "-o", "ConnectTimeout=12", "-o", "ServerAliveInterval=10", "-o", "ServerAliveCountMax=3",
		"-o", "ClearAllForwardings=yes", "-o", "ForwardAgent=no", "-o", "StrictHostKeyChecking=ask", "-o", "PermitLocalCommand=no",
		"-o", "ControlPath=none", "-o", "LogLevel=ERROR"}
	if config := os.Getenv("RCODE_SSH_CONFIG"); config != "" {
		a = append(a, "-F", config)
	}
	if !interactive {
		a = append(a, "-o", "BatchMode=yes")
	}
	if r.Port > 0 {
		a = append(a, "-p", strconv.Itoa(r.Port))
	}
	if server == "" {
		a = append(a, "-G")
	}
	a = append(a, "--", r.Address)
	if server != "" {
		a = append(a, server)
	}
	c := exec.CommandContext(ctx, "/usr/bin/ssh", a...)
	if interactive && runtime.GOOS == "darwin" && os.Getenv("SSH_ASKPASS") == "" {
		c.Env = append(os.Environ(), "SSH_ASKPASS="+executable(), "SSH_ASKPASS_REQUIRE=force", "RCODE_SSH_ASK=1", "DISPLAY=rcode")
	}
	c.WaitDelay = 3 * time.Second
	return c, nil
}

func askPass(prompt string) error {
	script := `on run argv
        set q to item 1 of argv
        if q contains "yes/no" or (count of argv) > 1 then
            display dialog q buttons {"取消", "信任这台主机"} default button 1 cancel button 1 with title "RCode · SSH"
            return "yes"
        end if
        set v to display dialog q default answer "" with hidden answer buttons {"取消", "连接"} default button 2 cancel button 1 with title "RCode · SSH"
        return text returned of v
    end run`
	args := []string{"-e", script, "--", prompt}
	if os.Getenv("SSH_ASKPASS_PROMPT") == "confirm" {
		args = append(args, "confirm")
	}
	data, e := exec.Command("/usr/bin/osascript", args...).Output()
	if e == nil {
		_, e = os.Stdout.Write(data)
	}
	return e
}

func (r Route) run(ctx context.Context, cmd string, in io.Reader, interactive bool) ([]byte, error) {
	c, e := r.command(ctx, cmd, interactive)
	if e != nil {
		return nil, e
	}
	c.Stdin = in
	var out, diag limited
	c.Stdout = &out
	c.Stderr = &diag
	if e = c.Run(); e != nil {
		if ctx.Err() != nil {
			return nil, errors.New("等待 SSH 超时，请检查网络和认证")
		}
		log := diag.String()
		switch {
		case strings.Contains(log, "HOST IDENTIFICATION HAS CHANGED"):
			return nil, errors.New("SSH 主机指纹已变更，已停止连接")
		case strings.Contains(log, "Host key verification failed"):
			return nil, errors.New("未通过 SSH 主机指纹核验")
		case strings.Contains(log, "Permission denied"):
			return nil, errors.New("SSH 认证失败，请核对用户名和密钥，或重新连接完成认证")
		case strings.Contains(log, "RCODE_BAD_PACKAGE"):
			return nil, errors.New("主机安装包校验失败，原版本已保留")
		case strings.Contains(log, "RCODE_NOT_READY"):
			return nil, errors.New("新版本未通过启动检查，原版本入口已保留")
		case strings.Contains(log, "RCODE_ACTIVE"):
			return nil, errors.New("旧版后台仍在运行。完成任务后请先停止旧版服务")
		case strings.Contains(log, "RCODE_INCOMPATIBLE"):
			return nil, incompatible
		}
		return nil, errOffline
	}
	return out.Bytes(), nil
}

type limited struct{ b bytes.Buffer }

func (l *limited) Write(p []byte) (int, error) {
	if len(p)+l.b.Len() > 2<<20 {
		return 0, errors.New("SSH 返回的信息过长")
	}
	return l.b.Write(p)
}
func (l *limited) Bytes() []byte  { return l.b.Bytes() }
func (l *limited) String() string { return l.b.String() }

var hostDir = `case "$(uname -s)" in Darwin|Linux) ;; *) exit 9;; esac
D="$HOME/` + product.folder + `"
R="$D/runtime"
[ ! -L "$D" ] && [ ! -L "$R" ] || exit 9
export RCODE_DATA_DIR="$D"
`
var current = hostDir + `exec "$R/current/rcode-remote" `
var probeScript = hostDir + `printf '\nRCODE-PROBE-1\n'
printf '%s\n' "$(uname -s)" "$(uname -m)" "$(id -un)" "$D" "$(df -Pk "$HOME" | awk 'END {print $4}')"
if [ -d "$D" ]; then test -w "$D"; else test -w "$HOME"; fi && echo yes || echo no
for a in codex claude; do command -v "$a" || echo -; done
if [ -x "$R/current/rcode-remote" ]; then "$R/current/rcode-remote" inspect; else
  if [ -S "$D/run/core.sock" ]; then echo '{"running":true}'; else echo '{}'; fi
fi
`

func platform(sys, machine string) string {
	arch := ""
	switch machine {
	case "x86_64", "amd64":
		arch = "amd64"
	case "aarch64", "arm64":
		arch = "arm64"
	default:
		return ""
	}
	if sys == "Linux" {
		return "linux-" + arch
	}
	if sys == "Darwin" && arch == "arm64" {
		return "darwin-arm64"
	}
	return ""
}
func (r Route) probe(ctx context.Context) (Probe, error) {
	if r.Env == "" {
		saved, err := routes(dataDir())
		if err != nil {
			return Probe{}, err
		}
		for _, prev := range saved {
			if prev.Address == r.Address && prev.Port == r.Port {
				r.Env, r.Fingerprint = prev.Env, prev.Fingerprint
				if r.Label == "" {
					r.Label = prev.Label
				}
				break
			}
		}
	}
	p := Probe{Route: r, Target: version}
	cfg, e := r.run(ctx, "", nil, false)
	if e != nil {
		return p, e
	}
	for _, line := range strings.Split(string(cfg), "\n") {
		k, v, _ := strings.Cut(line, " ")
		switch k {
		case "hostname":
			p.Host = v
		case "proxyjump":
			p.Jump = v
		case "user":
			p.User = v
		}
	}
	data, e := r.run(ctx, probeScript, nil, true)
	if e != nil {
		return p, e
	}
	_, body, found := strings.Cut(string(data), "\nRCODE-PROBE-1\n")
	parts := strings.SplitN(body, "\n", 9)
	if !found || len(parts) != 9 {
		return p, errors.New("未识别远端系统信息，请检查非交互式登录输出")
	}
	p.Platform = platform(parts[0], parts[1])
	if p.Platform == "" {
		return p, errors.New("当前提供 Linux x64、Linux arm64 和 Apple Silicon Mac 主机包")
	}
	p.User, p.Directory = parts[2], parts[3]+"/runtime"
	p.Space = idOf(parts[4]) * 1024
	p.Writable = parts[5] == "yes"
	p.Agents = map[string]string{"codex": parts[6], "claude": parts[7]}
	var state hostInfo
	if json.Unmarshal([]byte(parts[8]), &state) != nil {
		return p, incompatible
	}
	p.Version = state.Version
	p.Compatible = state.compatible()
	p.Running, p.Busy = state.Running, state.Busy
	if r.Env != "" && !r.match(state.Env, state.Fingerprint) {
		return p, errIdentity
	}
	if state.Env != "" {
		p.Env, p.Fingerprint = state.Env, state.Fingerprint
	}
	if p.Label == "" {
		p.Label = p.Host
	}
	if !p.Compatible {
		pack, e := readPackage(p.Platform)
		if e != nil {
			return p, e
		}
		p.Bytes = pack.Size
	}
	return p, nil
}

func readBanner(r *bufio.Reader) (hostInfo, error) {
	var info hostInfo
	remaining := 4096
	for remaining > 0 {
		b, e := r.ReadSlice('\n')
		if e != nil {
			return info, errOffline
		}
		remaining -= len(b)
		if remaining < 0 {
			break
		}
		if data, ok := bytes.CutPrefix(b, []byte("RCODE/1 ")); ok {
			if json.Unmarshal(data, &info) != nil || !info.compatible() {
				return info, incompatible
			}
			return info, nil
		}
	}
	return info, errors.New("SSH 登录脚本输出过多，请关闭非交互式欢迎信息")
}

func (r Route) start(ctx context.Context, mode, base string) (Route, error) {
	p, e := r.probe(ctx)
	if e != nil {
		return r, e
	}
	if !p.Compatible {
		if mode != "upload" && mode != "download" {
			return r, errors.New("需确认安装远程主机组件")
		}
		if mode == "upload" {
			base = ""
		} else if base == "" {
			return r, errors.New("请填写发布包的 HTTPS 目录")
		}
		if e = r.install(ctx, p, base); e != nil {
			return r, e
		}
	}
	data, e := r.run(ctx, current+"ensure", nil, true)
	if e != nil {
		return r, e
	}
	h, e := readBanner(bufio.NewReader(bytes.NewReader(data)))
	if e != nil {
		return r, e
	}
	if !validID(h.Env) || len(h.Fingerprint) != 64 || p.Env != "" && !p.Route.match(h.Env, h.Fingerprint) {
		return r, errIdentity
	}
	saved := p.Route
	saved.Env, saved.Fingerprint, saved.Updated = h.Env, h.Fingerprint, time.Now().Unix()
	// 退出首次 SSH 后从另一个会话检查常驻进程。失败时不把它列成可接管环境。
	data, e = r.run(ctx, current+"inspect", nil, true)
	if e != nil {
		return r, e
	}
	var again hostInfo
	if json.Unmarshal(data, &again) != nil || !again.compatible() || !again.Running || !saved.match(again.Env, again.Fingerprint) {
		return r, errors.New("退出 SSH 后工作主机没有保持运行，请检查用户服务和会话策略")
	}
	return saved, saveRoute(dataDir(), saved)
}

func routes(dir string) ([]Route, error) {
	var list []Route
	entries, e := os.ReadDir(private(dir, "routes"))
	if e != nil && !os.IsNotExist(e) {
		return nil, e
	}
	for _, entry := range entries {
		if !strings.HasSuffix(entry.Name(), ".json") {
			continue
		}
		r, e := loadRoute(dir, strings.TrimSuffix(entry.Name(), ".json"))
		if e == nil {
			list = append(list, r)
		}
	}
	sort.Slice(list, func(i, j int) bool { return list[i].Updated > list[j].Updated })
	return list, nil
}
func loadRoute(dir, id string) (Route, error) {
	var r Route
	if !validID(id) {
		return r, errIdentity
	}
	e := loadJSON(private(dir, "routes", id+".json"), &r)
	if e != nil {
		return r, e
	}
	if !r.valid() || !r.match(id, r.Fingerprint) {
		return r, errIdentity
	}
	return r, nil
}
func saveRoute(dir string, r Route) error {
	if !r.valid() || !r.match(r.Env, r.Fingerprint) {
		return errIdentity
	}
	if prev, e := loadRoute(dir, r.Env); e == nil && !prev.match(r.Env, r.Fingerprint) {
		return errIdentity
	}
	if e := saveJSON(private(dir, "routes", r.Env+".json"), r); e != nil {
		return e
	}
	return recent(dir)
}
func aliases() []string {
	path := os.Getenv("RCODE_SSH_CONFIG")
	if path == "" {
		path = filepath.Join(home(), ".ssh", "config")
	}
	data, _ := os.ReadFile(path)
	var names []string
	for _, line := range strings.Split(string(data), "\n") {
		line, _, _ = strings.Cut(line, "#")
		words := strings.Fields(line)
		if len(words) < 2 || !strings.EqualFold(words[0], "host") {
			continue
		}
		for _, v := range words[1:] {
			if addressPattern.MatchString(v) {
				names = append(names, v)
			}
		}
	}
	return names
}
