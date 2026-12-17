package main

import (
	"bufio"
	"bytes"
	"context"
	"crypto/ed25519"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"os"
	"path/filepath"
	"runtime"
	"sort"
	"strings"
	"time"
)

type hostInfo struct {
	Channel     string `json:"channel"`
	Revision    string `json:"revision"`
	Version     string `json:"version"`
	Running     bool   `json:"running"`
	Busy        int    `json:"busy"`
	Label       string `json:"label"`
	Env         string `json:"env"`
	Fingerprint string `json:"fingerprint"`
	Home        string `json:"home"`
	Platform    string `json:"platform"`
}

func (h hostInfo) compatible() bool {
	if h.Channel != channel || h.Version != version {
		return false
	}
	// A Windows client without a deployment bundle can connect to an
	// existing host of the same product/version. Host identity and the wire
	// version are still checked when opening a session; deployment remains
	// locked to a pinned, signed archive set.
	if runtime.GOOS == "windows" && channel == "dev" && revision == "" && publicKey == "" {
		if h.Revision == "" {
			return version == "dev"
		}
		if len(h.Revision) != 16 {
			return false
		}
		_, e := hex.DecodeString(h.Revision)
		return e == nil
	}
	return h.Revision == revision
}

func inspect(dir string, start bool) (hostInfo, error) {
	label, _ := os.Hostname()
	h := hostInfo{Channel: channel, Revision: revision, Version: version, Label: label, Home: home(), Platform: runtime.GOOS + "-" + runtime.GOARCH}
	c, e := admin(dir, start)
	if e != nil {
		if start {
			return h, e
		}
		if errors.Is(e, incompatible) {
			h.Running = true
			h.Version = "legacy"
		}
		// 离线探测也可核对身份，不启动任何应用。
		if k, err := os.ReadFile(filepath.Join(dir, "remote.key")); err == nil && len(k) == 48 {
			h.Env = hex.EncodeToString(k[:16])
			h.Fingerprint = sum(ed25519.NewKeyFromSeed(k[16:])[32:])
		}
		return h, nil
	}
	defer c.Close()
	h.Running = true
	h.Busy = c.ready.I2
	h.Env, h.Fingerprint = c.ready.S2, c.ready.S3
	return h, nil
}

func banner(h hostInfo) error {
	data, err := json.Marshal(h)
	if err != nil {
		return err
	}
	_, err = fmt.Fprintf(os.Stdout, "\nRCODE/1 %s\n", data)
	return err
}

type identity struct{ Env, Fingerprint, Device string }

func (r Route) handshake(device string) identity { return identity{r.Env, r.Fingerprint, device} }
func accept(dir string, in *bufio.Reader) (identity, error) {
	var id identity
	h, e := inspect(dir, true)
	if e != nil {
		return id, e
	}
	if e = banner(h); e != nil {
		return id, e
	}
	b, e := in.ReadSlice('\n')
	if e != nil || json.Unmarshal(b, &id) != nil || id.Env != h.Env || id.Fingerprint != h.Fingerprint || !validID(id.Device) {
		return id, errIdentity
	}
	return id, nil
}

const fragment = 256 << 10

// SSH 上的分片长度独立于本机帧。分片不在不同消息间交错，超限即断开。
func writePacket(w io.Writer, b []byte) error {
	if len(b) == 0 || len(b) > maxWire {
		return errors.New("消息大小超限")
	}
	for len(b) > 0 {
		n := min(len(b), fragment)
		header := uint32(n)
		if n < len(b) {
			header |= 1 << 31
		}
		if _, e := w.Write(le.AppendUint32(nil, header)); e != nil {
			return e
		}
		if _, e := w.Write(b[:n]); e != nil {
			return e
		}
		b = b[n:]
	}
	return nil
}
func readPacket(r io.Reader) ([]byte, error) {
	var header [4]byte
	var b []byte
	for {
		if _, e := io.ReadFull(r, header[:]); e != nil {
			return nil, e
		}
		raw := le.Uint32(header[:])
		n := int(raw & 0x7fffffff)
		if n == 0 || n > fragment || n+len(b) > maxWire || raw>>31 != 0 && n != fragment {
			return nil, errors.New("分片长度错误")
		}
		start := len(b)
		b = append(b, make([]byte, n)...)
		if _, e := io.ReadFull(r, b[start:]); e != nil {
			return nil, e
		}
		if raw>>31 == 0 {
			return b, nil
		}
	}
}

func bridge(dir string) error {
	input := bufio.NewReader(os.Stdin)
	id, e := accept(dir, input)
	if e != nil {
		return e
	}
	c, e := connect(dir, "ssh:"+id.Device, "", id.Env, "")
	if e != nil {
		return e
	}
	defer c.Close()
	done := make(chan error, 2)
	go func() {
		for {
			b, err := readPacket(input)
			if err != nil {
				done <- err
				return
			}
			m, err := decode(b)
			if err != nil || m.Kind == CMD_HELLO {
				done <- incompatible
				return
			}
			if err = c.send(m); err != nil {
				done <- err
				return
			}
		}
	}()
	go func() {
		for {
			m, err := c.next()
			if err != nil {
				done <- err
				return
			}
			if err = writePacket(os.Stdout, m.encode()); err != nil {
				done <- err
				return
			}
		}
	}()
	return <-done
}

type folder struct {
	Path     string   `json:"path"`
	Parent   string   `json:"parent"`
	Children []string `json:"children"`
}

func listFolder(path string) (folder, error) {
	if path == "" || path == "~" {
		path = home()
	}
	if strings.HasPrefix(path, "~/") {
		path = filepath.Join(home(), path[2:])
	}
	if !filepath.IsAbs(path) {
		return folder{}, errors.New("请选择主机上的绝对路径")
	}
	dir, e := filepath.EvalSymlinks(filepath.Clean(path))
	if e != nil {
		return folder{}, e
	}
	entries, e := os.ReadDir(dir)
	if e != nil {
		return folder{}, e
	}
	f := folder{Path: dir, Parent: filepath.Dir(dir)}
	for _, entry := range entries {
		if !entry.IsDir() || strings.HasPrefix(entry.Name(), ".") {
			continue
		}
		f.Children = append(f.Children, entry.Name())
		if len(f.Children) == 300 {
			break
		}
	}
	sort.Strings(f.Children)
	return f, nil
}

type peer struct {
	in    io.WriteCloser
	out   *bufio.Reader
	close func()
}

func (r Route) openPeer(ctx context.Context, device, action string, interactive bool) (*peer, error) {
	c, e := r.command(ctx, current+action, interactive)
	if e != nil {
		return nil, e
	}
	in, e := c.StdinPipe()
	if e != nil {
		return nil, e
	}
	out, e := c.StdoutPipe()
	if e != nil {
		return nil, e
	}
	var diag limited
	c.Stderr = &diag
	if e = c.Start(); e != nil {
		return nil, e
	}
	p := &peer{in: in, out: bufio.NewReader(out)}
	p.close = func() { in.Close(); out.Close(); c.Process.Kill(); c.Wait() }
	timer := time.AfterFunc(35*time.Second, func() { c.Process.Kill() })
	h, e := readBanner(p.out)
	timer.Stop()
	if e == nil && !r.match(h.Env, h.Fingerprint) {
		e = errIdentity
	}
	if e == nil {
		e = json.NewEncoder(in).Encode(r.handshake(device))
	}
	if e != nil {
		p.close()
		return nil, e
	}
	return p, nil
}

func uploadSSH(dir string) error {
	in := bufio.NewReader(os.Stdin)
	id, e := accept(dir, in)
	if e != nil {
		return e
	}
	line, e := in.ReadSlice('\n')
	if e != nil {
		return e
	}
	var request fileHeader
	if json.Unmarshal(line, &request) != nil || !request.valid() {
		return errors.New("文件名或大小无效")
	}
	base := private(dir, "files", id.Device, "ssh")
	if e = os.MkdirAll(base, 0700); e != nil {
		return e
	}
	tmp, e := os.CreateTemp(base, ".incoming")
	if e != nil {
		return e
	}
	defer os.Remove(tmp.Name())
	h := sha256.New()
	_, e = io.CopyN(io.MultiWriter(tmp, h), in, request.Size)
	if err := tmp.Close(); e != nil {
		return e
	} else if err != nil {
		return err
	}
	if hex.EncodeToString(h.Sum(nil)) != request.SHA {
		return errors.New("传输摘要不匹配")
	}
	dest := filepath.Join(base, request.SHA+"-"+request.Name)
	if e = os.Rename(tmp.Name(), dest); e != nil {
		return e
	}
	return json.NewEncoder(os.Stdout).Encode(dest)
}

func (r Route) put(ctx context.Context, device, path string) (string, error) {
	file, e := os.Open(path)
	if e != nil {
		return "", e
	}
	defer file.Close()
	info, e := file.Stat()
	if e != nil || !info.Mode().IsRegular() {
		return "", errors.New("只能上传普通文件")
	}
	req := fileHeader{Name: filepath.Base(path), Size: info.Size()}
	if req.Size > maxUpload {
		return "", errors.New("附件超过 32 MiB")
	}
	h := sha256.New()
	if _, e = io.Copy(h, io.LimitReader(file, req.Size)); e != nil {
		return "", e
	}
	req.SHA = hex.EncodeToString(h.Sum(nil))
	if !req.valid() {
		return "", errors.New("文件名或大小无效")
	}
	if _, e = file.Seek(0, 0); e != nil {
		return "", e
	}
	p, e := r.openPeer(ctx, device, "receive", true)
	if e != nil {
		return "", e
	}
	defer p.close()
	if e = json.NewEncoder(p.in).Encode(req); e != nil {
		return "", e
	}
	if _, e = io.CopyN(p.in, file, req.Size); e != nil {
		return "", e
	}
	var result string
	reply, e := p.out.ReadSlice('\n')
	if e != nil || json.Unmarshal(bytes.TrimSpace(reply), &result) != nil || !filepath.IsAbs(result) {
		return "", errors.New("上传未完成")
	}
	return result, nil
}
