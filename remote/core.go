// 独立进程与本机 C99 后台之间的协议。浏览器不接触此协议和本机令牌。
package main

import (
	"bytes"
	"crypto/rand"
	"crypto/sha256"
	"encoding/binary"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"net"
	"os"
	"os/exec"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"syscall"
	"time"
)

const maxWire = 32 << 20

var le = binary.LittleEndian
var incompatible = errors.New("后台版本不兼容。请先完成正在运行的任务，再更新后台")
var unauthorized = errors.New("设备未授权或已过期")
var version = "dev"
var channel = "dev"
var product = products[channel]
var revision string
var publicKey string

type msg struct {
	Kind            int
	Project, Thread int64
	Seq             int
	Ver, Base       uint64
	I1, I2, I3      int
	S1, S2, S3, S4  string
	Blob            []byte
	present         uint8
}

func (m msg) encode() []byte {
	b := make([]byte, 56, 76+len(m.S1)+len(m.S2)+len(m.S3)+len(m.S4)+len(m.Blob))
	le.PutUint32(b[4:], uint32(m.Kind))
	le.PutUint64(b[8:], uint64(m.Project))
	le.PutUint64(b[16:], uint64(m.Thread))
	le.PutUint32(b[24:], uint32(m.Seq))
	le.PutUint64(b[28:], m.Ver)
	le.PutUint64(b[36:], m.Base)
	le.PutUint32(b[44:], uint32(m.I1))
	le.PutUint32(b[48:], uint32(m.I2))
	le.PutUint32(b[52:], uint32(m.I3))
	for i, s := range []string{m.S1, m.S2, m.S3, m.S4, string(m.Blob)} {
		if len(s) == 0 && m.present&(1<<i) == 0 {
			b = le.AppendUint32(b, ^uint32(0))
		} else {
			b = le.AppendUint32(b, uint32(len(s)))
			b = append(b, s...)
		}
	}
	le.PutUint32(b, uint32(len(b)-4))
	return b
}

func field(data []byte) (s, rest []byte, ok bool) {
	if len(data) < 4 {
		return
	}
	size := le.Uint32(data)
	if size == ^uint32(0) {
		return nil, data[4:], true
	}
	if size > uint32(len(data)-4) {
		return
	}
	return data[4 : 4+size], data[4+size:], true
}

func decode(b []byte) (m msg, err error) {
	bad := errors.New("收到无效消息")
	if len(b) < 76 || len(b) > maxWire || int(le.Uint32(b))+4 != len(b) {
		return m, bad
	}
	i := func(pos int) int { return int(int32(le.Uint32(b[pos:]))) }
	m = msg{Kind: i(4), Project: int64(le.Uint64(b[8:])), Thread: int64(le.Uint64(b[16:])), Seq: i(24), Ver: le.Uint64(b[28:]), Base: le.Uint64(b[36:]), I1: i(44), I2: i(48), I3: i(52)}
	rest := b[56:]
	for n, p := range []*string{&m.S1, &m.S2, &m.S3, &m.S4, nil} {
		s, tail, ok := field(rest)
		if !ok {
			return m, bad
		}
		rest = tail
		if s == nil {
			continue
		}
		m.present |= 1 << n
		if p == nil {
			m.Blob = s
			continue
		}
		sized := n == 0 && (m.Kind == EV_TERM_DATA || m.Kind == CMD_TERM_INPUT) || n == 1 && m.Kind == CMD_SAVE_FILE
		if sized && len(s) != m.I1 || !sized && bytes.IndexByte(s, 0) >= 0 {
			return m, bad
		}
		*p = string(s)
	}
	if len(rest) > 0 {
		return m, bad
	}
	return m, nil
}

func readMsg(r io.Reader) (msg, error) {
	var header [4]byte
	if _, err := io.ReadFull(r, header[:]); err != nil {
		return msg{}, err
	}
	size := le.Uint32(header[:])
	if size < 72 || size > maxWire-4 {
		return msg{}, errors.New("消息长度越界")
	}
	b := make([]byte, size+4)
	copy(b, header[:])
	if _, err := io.ReadFull(r, b[4:]); err != nil {
		return msg{}, err
	}
	return decode(b)
}

func random(n int) string {
	b := make([]byte, n)
	if _, err := rand.Read(b); err != nil {
		panic(err)
	}
	return hex.EncodeToString(b)
}
func validID(s string) bool {
	if len(s) != 32 {
		return false
	}
	_, err := hex.DecodeString(s)
	return err == nil && s == strings.ToLower(s)
}
func sum(b []byte) string      { return fmt.Sprintf("%x", sha256.Sum256(b)) }
func number(id int64) string   { return strconv.FormatInt(id, 10) }
func decimal(id uint64) string { return strconv.FormatUint(id, 10) }
func idOf(s string) int64 {
	n, e := strconv.ParseInt(s, 10, 64)
	if e != nil || n < 0 {
		return 0
	}
	return n
}
func seqOf(s string) uint64 {
	n, e := strconv.ParseUint(s, 10, 64)
	if e != nil {
		return 0
	}
	return n
}
func home() string {
	h, err := os.UserHomeDir()
	if err != nil {
		panic(err)
	}
	return h
}
func dataDir() string {
	if dir := os.Getenv("RCODE_DATA_DIR"); dir != "" {
		return dir
	}
	return filepath.Join(home(), product.folder)
}
func executable() string {
	e, err := os.Executable()
	if err != nil {
		panic(err)
	}
	return e
}
func sibling(name string) string { return filepath.Join(filepath.Dir(executable()), name) }
func endpoint(dir string) string {
	p := dir + "/run/core.sock"
	if len(p) < 100 {
		return p
	}
	// 与 src/os/daemon_posix.c 的长路径分支相同。
	h := uint64(1469598103934665603)
	for _, v := range []byte(dir) {
		h = (h ^ uint64(v)) * 1099511628211
	}
	return fmt.Sprintf("/tmp/%s-%d/%016x.sock", product.bundle, os.Getuid(), h)
}
func writePrivate(path string, data []byte) error {
	dir := filepath.Dir(path)
	if err := os.MkdirAll(dir, 0700); err != nil {
		return err
	}
	f, err := os.CreateTemp(dir, ".writing-")
	if err != nil {
		return err
	}
	defer os.Remove(f.Name())
	if _, err = f.Write(data); err == nil {
		err = f.Sync()
	}
	cerr := f.Close()
	if err != nil {
		return err
	}
	if cerr != nil {
		return cerr
	}
	return os.Rename(f.Name(), path)
}
func saveJSON(path string, v any) error {
	data, err := json.Marshal(v)
	if err != nil {
		return err
	}
	return writePrivate(path, data)
}
func loadJSON(path string, v any) error {
	b, e := os.ReadFile(path)
	if e != nil {
		return e
	}
	return json.Unmarshal(b, v)
}
func private(dir string, parts ...string) string {
	return filepath.Join(append([]string{dir, "remote"}, parts...)...)
}
func startDetached(dir string, path string, args ...string) error {
	c := exec.Command(path, args...)
	c.Env = append(os.Environ(), "RCODE_DATA_DIR="+dir)
	c.SysProcAttr = &syscall.SysProcAttr{Setsid: true}
	if err := c.Start(); err != nil {
		return err
	}
	return c.Process.Release()
}

type core struct {
	net.Conn
	mu    sync.Mutex
	ready msg
}

func (c *core) send(m msg) error {
	b := m.encode()
	if len(b) > maxWire {
		return errors.New("消息过大")
	}
	c.mu.Lock()
	defer c.mu.Unlock()
	c.SetWriteDeadline(time.Now().Add(10 * time.Second))
	_, err := c.Write(b)
	return err
}
func (c *core) next() (msg, error) { return readMsg(c.Conn) }
func (c *core) request(m msg) (msg, error) {
	if err := c.send(m); err != nil {
		return msg{}, err
	}
	for {
		r, err := c.next()
		if err != nil {
			return msg{}, err
		}
		if r.Kind == EV_REMOTE {
			return r, nil
		}
	}
}

func connect(dir, who, token, env, origin string) (*core, error) {
	if who == "admin" || who == "tools" || strings.HasPrefix(who, "ssh:") {
		b, err := os.ReadFile(dir + "/run/core.token")
		if err != nil {
			return nil, err
		}
		token = strings.TrimSpace(string(b))
	}
	conn, err := net.DialTimeout("unix", endpoint(dir), 3*time.Second)
	if err != nil {
		return nil, err
	}
	c := &core{Conn: conn}
	c.SetDeadline(time.Now().Add(10 * time.Second))
	defer c.SetDeadline(time.Time{})
	hello := msg{Kind: CMD_HELLO, I1: protocolVersion, I3: 1, Base: visualCapability, S1: token, S2: "rc:" + who, S3: origin, S4: env}
	if err = c.send(hello); err != nil {
		c.Close()
		return nil, err
	}
	r, err := c.next()
	if err != nil || r.Kind != EV_REMOTE || r.S1 != "ready" || r.I3 != 1 || !validID(r.S2) || len(r.S3) != 64 || env != "" && env != r.S2 {
		c.Close()
		if err != nil && (who == "check" || who == "web" || who == "pair") {
			return nil, unauthorized
		}
		return nil, incompatible
	}
	c.ready = r
	return c, nil
}

func admin(dir string, start bool) (*core, error) {
	c, err := connect(dir, "admin", "", "", "")
	if err == nil || !start || errors.Is(err, incompatible) {
		return c, err
	}
	if err = os.MkdirAll(dir, 0700); err != nil {
		return nil, err
	}
	if err = startDetached(dir, sibling("rcode-host"), "serve"); err != nil {
		return nil, err
	}
	for deadline := time.Now().Add(8 * time.Second); time.Now().Before(deadline); {
		time.Sleep(70 * time.Millisecond)
		c, err = connect(dir, "admin", "", "", "")
		if err == nil || errors.Is(err, incompatible) {
			return c, err
		}
	}
	return nil, fmt.Errorf("工作主机启动失败，%w", err)
}
func command(op string) msg { return msg{Kind: CMD_REMOTE, S1: op} }
func action(c msg, request, guard string) msg {
	return msg{Kind: CMD_REMOTE, S1: "act", S2: request, S3: guard, Blob: c.encode()}
}
