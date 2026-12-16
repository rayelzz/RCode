package main

import (
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"syscall"
	"unicode"
)

type messageAttachment struct {
	ID    string `json:"id"`
	Name  string `json:"name"`
	Image bool   `json:"image,omitempty"`
}

func invalidAttachment(a messageAttachment) bool {
	return !validID(a.ID) || !filepath.IsLocal(a.Name) || a.Name == "." || strings.ContainsAny(a.Name, "/\\") || strings.IndexFunc(a.Name, unicode.IsControl) >= 0
}

// 仅允许用户明确附加的文件。应用内部只有粘贴和上传目录能作为附件来源。
func (g *gateway) attachmentAllowed(path string) bool {
	if !isolated(path) || filepath.Clean(path) != path {
		return false
	}
	resolved, err := filepath.EvalSymlinks(path)
	if err != nil {
		return false
	}
	if rel, err := filepath.Rel(g.dir, resolved); err == nil && filepath.IsLocal(rel) {
		return strings.HasPrefix(rel, "attachments/") || strings.HasPrefix(rel, "attach/") || strings.HasPrefix(rel, "remote/files/")
	}
	return allowedPath(strings.TrimPrefix(resolved, "/"))
}

// 只用主机从原消息查出的附件路径。读取后再次核对，防止期间撤权或回退会话。
func (g *gateway) messageFile(w http.ResponseWriter, r *http.Request, c *core, op string) {
	thread := idOf(strings.TrimSuffix(strings.TrimPrefix(op, "threads/"), "/attachment"))
	params := r.URL.Query()
	seq, id := idOf(params.Get("seq")), params.Get("attachment")
	if thread == 0 || seq == 0 || seq > 0x7fffffff || !validID(id) {
		reject(w, 400, "附件参数无效")
		return
	}
	lookup := func() string {
		m, err := c.request(msg{Kind: CMD_REMOTE, Thread: thread, Seq: int(seq), S1: "message-file", S2: id})
		if err != nil || m.S1 != "message-file" || m.Thread != thread || m.Seq != int(seq) || sum([]byte(m.S2))[:32] != id {
			return ""
		}
		return m.S2
	}
	path := lookup()
	if !g.attachmentAllowed(path) {
		reject(w, 403, "无法访问这条消息的附件")
		return
	}
	f, err := os.OpenFile(path, os.O_RDONLY|syscall.O_NOFOLLOW|syscall.O_NONBLOCK, 0)
	if err != nil {
		reject(w, 404, "附件不可用")
		return
	}
	defer f.Close()
	info, err := f.Stat()
	if err != nil || !info.Mode().IsRegular() {
		reject(w, 404, "附件不可用")
		return
	}
	serveFile(w, r, f, info, "", maxUpload, func() bool { return lookup() == path })
}
