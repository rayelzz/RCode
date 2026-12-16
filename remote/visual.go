package main

import (
	"encoding/json"
	"net/http"
	"strings"
)

// 只投影发布者写入的四个字段，不把内部工具参数、磁盘路径或临时凭证转发给网页。
type htmlReference struct {
	AttachmentID string   `json:"attachmentId"`
	Title        string   `json:"title"`
	Height       int      `json:"height"`
	Heights      [][2]int `json:"heights,omitempty"`
}

func visualItem(seq int, title, meta string) object {
	var ref htmlReference
	if len(meta) > 8192 || json.Unmarshal([]byte(meta), &ref) != nil || !validID(ref.AttachmentID) || ref.Height < 80 || ref.Height > 2000 || len(ref.Heights) > 24 {
		return object{"seq": seq, "kind": "info", "text": "无法加载可视化回复 " + title}
	}
	last := 0
	for _, v := range ref.Heights {
		if v[0] <= last || v[0] > 1600 || v[1] < 1 || v[1] > 10000000 {
			ref.Heights = nil
			break
		}
		last = v[0]
	}
	ref.Title = title
	return object{"seq": seq, "kind": "visual", "title": title, "visual": ref}
}

// 子框架导航不带 API 自定义头。只允许相同入口内嵌，每次打开都走设备、会话和条目校验。
func (g *gateway) visualFrame(r *http.Request) bool {
	return r.Method == http.MethodGet && r.Header.Get("Sec-Fetch-Site") == "same-origin" &&
		r.Header.Get("Sec-Fetch-Dest") == "iframe" && strings.HasPrefix(r.URL.Path, g.prefix()+"v1/threads/") &&
		strings.HasSuffix(r.URL.Path, "/visual")
}

func serveVisual(w http.ResponseWriter, m msg) {
	if m.I3 != RES_SNAP || len(m.Blob) == 0 || len(m.Blob) > 25<<20 {
		reject(w, 404, "交互页不存在或访问权限已变更")
		return
	}
	h := w.Header()
	h.Set("Content-Type", "text/html; charset=utf-8")
	h.Set("X-Frame-Options", "SAMEORIGIN")
	h.Set("Permissions-Policy", "geolocation=(), microphone=(), camera=(), clipboard-read=(), clipboard-write=()")
	h.Set("Content-Security-Policy", "sandbox allow-scripts allow-forms; frame-ancestors 'self'; object-src 'none'; base-uri 'none'; form-action 'none'")
	w.Write(m.Blob)
}
