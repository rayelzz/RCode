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
	"strings"
	"syscall"
	"time"

	"github.com/Microsoft/go-winio"
	"golang.org/x/sys/windows"
)

const readFlags = os.O_RDONLY

func secureProcess() {} // owned directories use the Windows user profile's ACL

func userRoot(id *windows.KNOWNFOLDERID) (string, error) {
	return windows.KnownFolderPath(id, 0)
}

func sameHostPath(a, b string) bool { return strings.EqualFold(filepath.Clean(a), filepath.Clean(b)) }

func windowsFile(path string, access, disposition uint32) (windows.Handle, error) {
	p, e := windows.UTF16PtrFromString(path)
	if e != nil {
		return windows.InvalidHandle, e
	}
	return windows.CreateFile(p, access, windows.FILE_SHARE_READ|windows.FILE_SHARE_WRITE, nil, disposition,
		windows.FILE_FLAG_BACKUP_SEMANTICS|windows.FILE_FLAG_OPEN_REPARSE_POINT, 0)
}

func isolatedPlatform(path string) bool {
	// Product storage and files use local drive paths only. Refuse redirected
	// components and alternate streams, rather than interpreting their targets.
	p := filepath.ToSlash(path)
	drive := filepath.VolumeName(path)
	if len(drive) != 2 || drive[1] != ':' || strings.ContainsAny(p[2:], ":*?") {
		return false
	}
	for _, seg := range strings.Split(p[3:], "/") {
		if seg == "" {
			continue
		}
		if strings.HasSuffix(seg, ".") || strings.HasSuffix(seg, " ") {
			return false
		}
	}
	for p := filepath.Clean(path); ; p = filepath.Dir(p) {
		f, e := windowsFile(p, windows.FILE_READ_ATTRIBUTES, windows.OPEN_EXISTING)
		if e == nil {
			var info windows.ByHandleFileInformation
			resolved, re := filepath.EvalSymlinks(p)
			e = windows.GetFileInformationByHandle(f, &info)
			windows.CloseHandle(f)
			if e != nil || re != nil || !safeComponents(resolved) ||
				info.FileAttributes&windows.FILE_ATTRIBUTE_REPARSE_POINT != 0 ||
				info.FileAttributes&windows.FILE_ATTRIBUTE_DIRECTORY == 0 && info.NumberOfLinks != 1 {
				return false
			}
		} else if !os.IsNotExist(e) {
			return false
		}
		if filepath.Dir(p) == p {
			return true
		}
	}
}

func endpoint(dir string) string {
	// src/os/daemon_win.c uses this historical seed and UTF-8 forward slashes.
	h := uint64(1469598103934665603)
	for _, b := range []byte(filepath.ToSlash(dir)) {
		h = (h ^ uint64(b)) * 1099511628211
	}
	return fmt.Sprintf("\\\\.\\pipe\\rcode-%016x", h)
}

func dialLocal(name string, timeout time.Duration) (net.Conn, error) {
	return winio.DialPipe(name, &timeout)
}

func localListen(name string) (net.Listener, error) {
	user, err := windows.GetCurrentProcessToken().GetTokenUser()
	if err != nil {
		return nil, err
	}
	// Only this account may connect. The workbench additionally authenticates
	// the right per-profile token and protocol during the handshake.
	sid := user.User.Sid.String()
	return winio.ListenPipe(name, &winio.PipeConfig{SecurityDescriptor: "D:P(A;;GA;;;" + sid + ")"})
}

func lockFile(path string, flags uint32) (*os.File, error) {
	if !isolated(path) {
		return nil, errors.New("本地锁所在目录不可用")
	}
	f, e := windowsFile(path, windows.GENERIC_READ|windows.GENERIC_WRITE, windows.OPEN_ALWAYS)
	if e != nil {
		return nil, e
	}
	var info windows.ByHandleFileInformation
	if e = windows.GetFileInformationByHandle(f, &info); e != nil ||
		info.FileAttributes&windows.FILE_ATTRIBUTE_REPARSE_POINT != 0 || info.NumberOfLinks != 1 {
		windows.CloseHandle(f)
		return nil, errors.New("本地锁不可用")
	}
	if e = windows.LockFileEx(f, flags|windows.LOCKFILE_FAIL_IMMEDIATELY, 0, 1, 0, &windows.Overlapped{}); e != nil {
		windows.CloseHandle(f)
		return nil, e
	}
	return os.NewFile(uintptr(f), path), nil
}

func lock(path string) (*os.File, error) {
	if !isolated(path) {
		return nil, errors.New("本地锁所在目录不可用")
	}
	if e := os.MkdirAll(filepath.Dir(path), 0700); e != nil {
		return nil, e
	}
	return lockFile(path, windows.LOCKFILE_EXCLUSIVE_LOCK)
}

func productStem() string {
	if channel == "dev" {
		return "rcode-dev"
	}
	return "rcode"
}

func workbenchLease() (io.Closer, error) {
	root, e := userRoot(windows.FOLDERID_LocalAppData)
	if e != nil {
		return nil, e
	}
	f, e := lockFile(filepath.Join(root, productStem()+".maintenance.lock"), 0)
	if e != nil {
		return nil, errors.New("RCode 正在安装，或者本机数据位置不可用")
	}
	return f, nil
}

func startDetached(dir, path string, args ...string) error {
	c := exec.Command(path, args...)
	c.Env = append(os.Environ(), "RCODE_DATA_DIR="+dir)
	flags := uint32(windows.DETACHED_PROCESS | windows.CREATE_NEW_PROCESS_GROUP)
	c.SysProcAttr = &syscall.SysProcAttr{CreationFlags: flags | windows.CREATE_BREAKAWAY_FROM_JOB, HideWindow: true}
	if e := c.Start(); e != nil {
		if !errors.Is(e, windows.ERROR_ACCESS_DENIED) {
			return e
		}
		c = exec.Command(path, args...)
		c.Env = append(os.Environ(), "RCODE_DATA_DIR="+dir)
		c.SysProcAttr = &syscall.SysProcAttr{CreationFlags: flags, HideWindow: true}
		if e = c.Start(); e != nil {
			return e
		}
	}
	return c.Process.Release()
}

func startHost(dir string) error {
	exe, e := desktopExe()
	if e != nil {
		return e
	}
	return startDetached(dir, exe, "--core")
}

func desktopExe() (string, error) {
	stem := productStem()
	exe := stem + ".exe"
	dir, e := userRoot(windows.FOLDERID_LocalAppData)
	name := product.name
	if channel != "dev" {
		name = stem
	}
	for _, p := range []string{os.Getenv("RCODE_DESKTOP_EXE"), sibling(exe), filepath.Join(dir, "Programs", name, exe)} {
		if !strings.EqualFold(filepath.Base(p), exe) || !isolated(p) {
			continue
		}
		if info, e := os.Stat(p); e == nil && info.Mode().IsRegular() {
			return p, nil
		}
	}
	if e != nil {
		return "", e
	}
	return "", errors.New("未找到配套的 " + product.name + " 应用")
}

func openAttachment(path string) (*os.File, error) {
	if !isolated(path) {
		return nil, errors.New("附件路径不可用")
	}
	root, e := os.OpenRoot(filepath.Dir(path))
	if e != nil {
		return nil, e
	}
	defer root.Close()
	return root.Open(filepath.Base(path))
}

func openBrowser(link string) error {
	p, e := windows.UTF16PtrFromString(link)
	if e != nil {
		return e
	}
	return windows.ShellExecute(0, nil, p, nil, nil, windows.SW_SHOWNORMAL)
}

func sshCommand(ctx context.Context, args []string, interactive bool) (*exec.Cmd, error) {
	dir, e := windows.GetSystemDirectory()
	if e != nil {
		return nil, e
	}
	ssh := filepath.Join(dir, "OpenSSH", "ssh.exe")
	if _, e = os.Stat(ssh); e != nil {
		return nil, errors.New("请在 Windows 可选功能中安装 OpenSSH 客户端")
	}
	c := exec.CommandContext(ctx, ssh, args...)
	// OpenSSH can prompt directly in the visible Windows console on first
	// contact; transport data and tool output still use redirected pipes.
	if interactive {
		c.SysProcAttr = &syscall.SysProcAttr{CreationFlags: windows.CREATE_NEW_CONSOLE}
	}
	return c, nil
}
func askPass(_ string) error {
	return errors.New("请在 Windows OpenSSH 控制台中确认指纹或输入凭据")
}
