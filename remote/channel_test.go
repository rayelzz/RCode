package main

import (
	"os"
	"path/filepath"
	"testing"
)

func TestChannelIsolation(t *testing.T) {
	root := t.TempDir()
	if err := checkChannel(filepath.Join(root, product.folder)); err != nil {
		t.Fatal(err)
	}
	other := products["release"]
	if channel == "release" {
		other = products["dev"]
	}
	for _, folder := range []string{other.folder, ".rcode-c99"} {
		path := filepath.Join(root, folder)
		if checkChannel(path) == nil || checkChannel(filepath.Join(path, "remote", "windows")) == nil {
			t.Fatal("允许了另一个版本的目录", folder)
		}
	}
	dest := filepath.Join(root, other.folder)
	must(t, os.Mkdir(dest, 0700))
	must(t, os.Symlink(dest, filepath.Join(root, "run")))
	if checkChannel(root) == nil {
		t.Fatal("允许通过链接连接到另一个版本")
	}
	info := hostInfo{Channel: channel, Version: version, Revision: revision}
	if !info.compatible() {
		t.Fatal("无法复用配套主机")
	}
	info.Channel = "other"
	if info.compatible() {
		t.Fatal("允许跨版本复用主机")
	}
	info.Channel, info.Revision = channel, "old"
	if info.compatible() {
		t.Fatal("接受了相同版本号的旧组件")
	}
}
