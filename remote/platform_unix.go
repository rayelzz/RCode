//go:build !windows

package main

import (
	"context"
	"errors"
	"fmt"
	"io"
	"net"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
	"syscall"
	"time"
)

const readFlags = os.O_RDONLY | syscall.O_NONBLOCK

func secureProcess()                     { syscall.Umask(0077) }
func workbenchLease() (io.Closer, error) { return nil, nil }
func isolatedPlatform(path string) bool {
	for {
		if _, err := os.Lstat(path); !os.IsNotExist(err) {
			resolved, err := filepath.EvalSymlinks(path)
			return err == nil && safeComponents(resolved)
		}
		path = filepath.Dir(path)
	}
}
func sameHostPath(a, b string) bool { return filepath.Clean(a) == filepath.Clean(b) }
func dialLocal(name string, timeout time.Duration) (net.Conn, error) {
	return net.DialTimeout("unix", name, timeout)
}
func startHost(dir string) error { return startDetached(dir, sibling("rcode-host"), "serve") }
func openAttachment(path string) (*os.File, error) {
	return os.OpenFile(path, readFlags|syscall.O_NOFOLLOW, 0)
}
func openBrowser(link string) error {
	opener := "xdg-open"
	if runtime.GOOS == "darwin" {
		opener = "/usr/bin/open"
	}
	c := exec.Command(opener, link)
	if err := c.Start(); err != nil {
		return err
	}
	return c.Process.Release()
}
func sshCommand(ctx context.Context, args []string, interactive bool) (*exec.Cmd, error) {
	c := exec.CommandContext(ctx, "/usr/bin/ssh", args...)
	if interactive && runtime.GOOS == "darwin" && os.Getenv("SSH_ASKPASS") == "" {
		c.Env = append(os.Environ(), "SSH_ASKPASS="+executable(), "SSH_ASKPASS_REQUIRE=force", "RCODE_SSH_ASK=1", "DISPLAY=rcode")
	}
	return c, nil
}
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
func startDetached(dir string, path string, args ...string) error {
	c := exec.Command(path, args...)
	c.Env = append(os.Environ(), "RCODE_DATA_DIR="+dir)
	c.SysProcAttr = &syscall.SysProcAttr{Setsid: true}
	if err := c.Start(); err != nil {
		return err
	}
	return c.Process.Release()
}

func localListen(name string) (net.Listener, error) {
	if e := os.MkdirAll(filepath.Dir(name), 0700); e != nil {
		return nil, e
	}
	if st, e := os.Lstat(name); e == nil {
		if st.Mode()&os.ModeSocket == 0 {
			return nil, errors.New("本地端点被占用")
		}
		if err := os.Remove(name); err != nil {
			return nil, err
		}
	}
	l, e := net.Listen("unix", name)
	if e == nil {
		e = os.Chmod(name, 0600)
	}
	return l, e
}

func desktopExe() (string, error) {
	relative := filepath.Join(product.name+".app", "Contents", "MacOS", product.name)
	for _, exe := range []string{os.Getenv("RCODE_DESKTOP_EXE"), sibling("../" + relative), filepath.Join("/Applications", relative)} {
		if !filepath.IsAbs(exe) || !strings.HasSuffix(exe, "/"+relative) {
			continue
		}
		actual, err := filepath.EvalSymlinks(exe)
		if err == nil && strings.HasSuffix(actual, "/"+relative) {
			return actual, nil
		}
	}
	return "", errors.New("未找到配套的 " + product.name + " 应用")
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
