package main

import (
	"bytes"
	"context"
	"crypto/ed25519"
	"encoding/base64"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net/url"
	"os"
	"os/exec"
	"path/filepath"
	"regexp"
	"strings"
	"syscall"
)

type artifact struct {
	Size int64  `json:"bytes"`
	SHA  string `json:"sha256"`
}
type release struct {
	Channel  string              `json:"channel"`
	Revision string              `json:"revision"`
	Version  string              `json:"version"`
	Files    map[string]artifact `json:"files"`
}

func verifyManifest(b, sig []byte, keyText, target string) (artifact, error) {
	var rel release
	var a artifact
	key, err := base64.StdEncoding.DecodeString(keyText)
	if err != nil || len(key) != ed25519.PublicKeySize || !ed25519.Verify(key, b, sig) {
		return a, errors.New("发布清单签名不匹配，已取消安装")
	}
	if json.Unmarshal(b, &rel) != nil || rel.Channel != channel || rel.Revision != revision || rel.Version != version || !safeVersion.MatchString(version) {
		return a, incompatible
	}
	a = rel.Files[target]
	if a.Size <= 0 || a.Size > 128<<20 || !regexp.MustCompile("^[0-9a-f]{64}$").MatchString(a.SHA) {
		return a, errors.New("发布清单缺失目标平台")
	}
	return a, nil
}
func readPackage(target string) (artifact, error) {
	b, e := os.ReadFile(sibling("manifest.json"))
	if e != nil {
		return artifact{}, errors.New("没有找到可选的远程主机包，请安装完整的远程组件")
	}
	sig, _ := os.ReadFile(sibling("manifest.sig"))
	return verifyManifest(b, sig, publicKey, target)
}

func (r Route) install(ctx context.Context, p Probe, base string) error {
	a, e := readPackage(p.Platform)
	if e != nil {
		return e
	}
	if !p.Writable || p.Space < a.Size*4 {
		return errors.New("主机目录不可写或剩余空间不足")
	}
	if p.Running {
		return errors.New("检测到旧后台仍在运行，未替换任何文件")
	}
	pack := p.Platform + ".tar.gz"
	var in io.Reader
	transfer := `cat >"$tmp/package.tgz"`
	if base == "" {
		data, e := os.ReadFile(sibling(pack))
		if e != nil {
			return e
		}
		if int64(len(data)) != a.Size || sum(data) != a.SHA {
			return errors.New("本地安装包摘要不匹配，已取消安装")
		}
		in = bytes.NewReader(data)
	} else {
		u, e := url.Parse(base)
		if e != nil || u.Scheme != "https" || u.Host == "" || u.User != nil || u.RawQuery != "" || u.Fragment != "" || !regexp.MustCompile(`^https://[a-zA-Z0-9:./_-]+$`).MatchString(base) {
			return errors.New("下载地址需要是不含凭据的 HTTPS 目录")
		}
		transfer = `curl -fsS --proto '=https' --max-time 90 --max-filesize ` + number(a.Size) + ` -o "$tmp/package.tgz" '` + strings.TrimSuffix(base, "/") + "/" + pack + `'`
	}
	script := hostDir + `set -eu
umask 077
mkdir -p "$R"
tmp=$(mktemp -d "$R/.prepare-XXXXXX")
trap 'rm -rf "$tmp"' EXIT
` + transfer + `
bad(){ echo RCODE_BAD_PACKAGE >&2; exit 35; }
[ "$(wc -c < "$tmp/package.tgz" | tr -d ' ')" = "` + number(a.Size) + `" ] || bad
if command -v sha256sum >/dev/null; then h=$(sha256sum "$tmp/package.tgz"); else h=$(shasum -a 256 "$tmp/package.tgz"); fi
[ "$(printf '%s' "$h" | cut -d' ' -f1)" = "` + a.SHA + `" ] || bad
mkdir "$tmp/bin"
tar -xzf "$tmp/package.tgz" -C "$tmp/bin" || bad
"$tmp/bin/rcode-host" --version >/dev/null || bad
"$tmp/bin/rcode-remote" activate ` + version + "-" + a.SHA[:12] + `
`
	_, e = r.run(ctx, script, in, true)
	return e
}

func lock(path string) (*os.File, error) {
	if e := os.MkdirAll(filepath.Dir(path), 0700); e != nil {
		return nil, e
	}
	f, e := os.OpenFile(path, os.O_WRONLY|os.O_CREATE, 0600)
	if e != nil {
		return nil, e
	}
	if e = syscall.Flock(int(f.Fd()), syscall.LOCK_EX|syscall.LOCK_NB); e != nil {
		f.Close()
		return nil, e
	}
	return f, nil
}
func point(dir, name, target string) error {
	temp := filepath.Join(dir, ".link-"+random(8))
	if e := os.Symlink(target, temp); e != nil {
		return e
	}
	defer os.Remove(temp)
	return os.Rename(temp, filepath.Join(dir, name))
}

// 主机上与 core 共用同一把启动锁，绝不覆盖运行中的二进制。
func activate(dir, name string) error {
	src := filepath.Dir(executable())
	root := filepath.Join(dir, "runtime")
	if !safeVersion.MatchString(name) || !strings.HasPrefix(name, version+"-") || filepath.Dir(filepath.Dir(src)) != root ||
		!strings.HasPrefix(filepath.Base(filepath.Dir(src)), ".prepare-") {
		return errIdentity
	}
	install, e := lock(filepath.Join(root, "install.lock"))
	if e != nil {
		return errors.New("另一个安装任务正在准备主机")
	}
	defer install.Close()
	gate, e := lock(filepath.Join(dir, "run", "core.lock"))
	if e != nil {
		return fmt.Errorf("RCODE_ACTIVE %w", e)
	}
	prev, _ := os.Readlink(filepath.Join(root, "current"))
	next := name + "-" + random(3)
	if e = os.Rename(src, filepath.Join(root, next)); e != nil {
		gate.Close()
		return e
	}
	// 新服务能在正式位置完成握手后才发布。启动失败时 current 仍指向原版本。
	if e = gate.Close(); e != nil {
		return e
	}
	ready := exec.Command(filepath.Join(root, next, "rcode-remote"), "ensure")
	ready.Env = append(os.Environ(), "RCODE_DATA_DIR="+dir)
	if e = ready.Run(); e != nil {
		return fmt.Errorf("RCODE_NOT_READY %w", e)
	}
	if prev != "" {
		if e = point(root, "previous", prev); e != nil {
			return e
		}
	}
	return point(root, "current", next)
}
