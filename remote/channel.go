package main

import (
	"errors"
	"path/filepath"
	"strings"
)

// 版本由打包时写入，环境变量只能选择本版本的目录或独立测试目录。
func safeComponents(p string) bool {
	for _, part := range strings.Split(filepath.ToSlash(p), "/") {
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

func isolated(path string) bool {
	if !filepath.IsAbs(path) || product.folder == "" || !safeComponents(path) {
		return false
	}
	return isolatedPlatform(path)
}

func checkChannel(dir string) error {
	if !isolated(dir) || !isolated(filepath.Join(dir, "run")) || !isolated(private(dir)) {
		return errors.New("数据路径与当前版本不匹配，已停止连接")
	}
	return nil
}
