package main

import (
	"errors"
	"os"
	"path/filepath"
	"strings"
)

// 版本由打包时写入，环境变量只能选择本版本的目录或独立测试目录。
func isolated(path string) bool {
	if !filepath.IsAbs(path) || product.folder == "" {
		return false
	}
	safe := func(p string) bool {
		for _, part := range strings.Split(p, "/") {
			switch strings.ToLower(part) {
			case "..", ".rcode-c99":
				return false
			case ".rcode", ".rcode-dev":
				if !strings.EqualFold(part, product.folder) {
					return false
				}
			}
		}
		return true
	}
	if !safe(path) {
		return false
	}
	for {
		if _, err := os.Lstat(path); !os.IsNotExist(err) {
			resolved, err := filepath.EvalSymlinks(path)
			return err == nil && safe(resolved)
		}
		path = filepath.Dir(path)
	}
}

func checkChannel(dir string) error {
	if !isolated(dir) || !isolated(filepath.Join(dir, "run")) || !isolated(private(dir)) {
		return errors.New("数据路径与当前版本不匹配，已停止连接")
	}
	return nil
}
