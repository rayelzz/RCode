package main

import (
	"io"
	"path/filepath"
	"testing"
	"time"
)

func TestWindowsLocalPipeRoundTrip(t *testing.T) {
	root := t.TempDir()
	name := endpoint(root)
	if name != endpoint(filepath.ToSlash(root)) {
		t.Fatal("the same Windows data directory produced two endpoints")
	}
	l, e := localListen(name)
	if e != nil {
		t.Fatal(e)
	}
	defer l.Close()
	done := make(chan error, 1)
	go func() {
		conn, e := l.Accept()
		if e != nil {
			done <- e
			return
		}
		defer conn.Close()
		conn.SetDeadline(time.Now().Add(time.Second))
		_, e = conn.Write([]byte("same-user"))
		done <- e
	}()
	conn, e := dialLocal(name, time.Second)
	if e != nil {
		t.Fatal(e)
	}
	defer conn.Close()
	conn.SetDeadline(time.Now().Add(time.Second))
	data, e := io.ReadAll(conn)
	if e != nil || string(data) != "same-user" {
		t.Fatalf("round trip: %q, %v", data, e)
	}
	if e = <-done; e != nil {
		t.Fatal(e)
	}
}

func TestWindowsBrowserRelativePaths(t *testing.T) {
	if !allowedPath("src/nested/中文.txt") {
		t.Fatal("valid nested URL path rejected")
	}
	for _, p := range []string{"src/../file", "C:/src/file", "src\\nested", "src/NUL", "src/.git/config"} {
		if allowedPath(p) {
			t.Errorf("noncanonical or denied path accepted: %q", p)
		}
	}
}

func TestWindowsProductPath(t *testing.T) {
	root := t.TempDir()
	for _, v := range []string{".rcode", ".RCODE", ".rcode-c99", "name.", "name ", "file:alternate"} {
		if isolated(filepath.Join(root, v, "sub")) {
			t.Errorf("accepted invalid product path %q", v)
		}
	}
	if !isolated(filepath.Join(root, "中文 路径", "future-folder")) {
		t.Fatal("expected local UTF-16 folder accepted")
	}
}
