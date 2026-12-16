package main

import (
	"bytes"
	"context"
	"crypto/hmac"
	"crypto/sha256"
	"encoding/base64"
	"encoding/hex"
	"encoding/json"
	"errors"
	"io"
	"net/http"
	"os"
	"os/exec"
	"path/filepath"
	"sort"
	"strconv"
	"strings"
	"time"
	"unicode"
	"unicode/utf8"
)

const maxUpload = 32 << 20

func previewImageType(b []byte) string {
	switch mime := http.DetectContentType(b); mime {
	case "image/png", "image/jpeg", "image/gif", "image/webp":
		return mime
	}
	return ""
}

type fileHeader struct {
	Name string `json:"name"`
	Size int64  `json:"size"`
	SHA  string `json:"sha256"`
}

func (f fileHeader) valid() bool {
	_, err := hex.DecodeString(f.SHA)
	return err == nil && len(f.SHA) == 64 && f.Size >= 0 && f.Size <= maxUpload && len(f.Name) > 0 && len(f.Name) <= 176 &&
		utf8.ValidString(f.Name) && strings.IndexFunc(f.Name, unicode.IsControl) == -1 && filepath.IsLocal(f.Name) &&
		!strings.ContainsAny(f.Name, "/\\") && f.Name != "." && f.Name != ".."
}

func (g *gateway) fileID(session msg, root int64, rel string) string {
	mac := hmac.New(sha256.New, []byte(g.cfg.Gateway))
	mac.Write([]byte(session.S4 + "/" + decimal(session.Base) + "/" + number(root) + "/" + rel))
	return base64.RawURLEncoding.EncodeToString(append(mac.Sum(nil), []byte(rel)...))
}
func allowedPath(rel string) bool {
	if rel == "." {
		return true
	}
	if len(rel) > 4096 || !filepath.IsLocal(rel) || filepath.ToSlash(filepath.Clean(rel)) != rel || strings.ContainsAny(rel, "\r\n\\\x00") {
		return false
	}
	for _, part := range strings.Split(rel, "/") {
		switch strings.ToLower(part) {
		case ".git", ".ssh", ".rcode", ".rcode-dev", ".rcode-c99", ".gnupg", ".aws", ".codex", ".claude":
			return false
		}
	}
	return true
}
func (g *gateway) pathOf(s msg, root int64, fileID string) (string, bool) {
	if fileID == "" {
		return ".", true
	}
	b, e := base64.RawURLEncoding.DecodeString(fileID)
	if e != nil || len(b) < 33 {
		return "", false
	}
	rel := string(b[32:])
	return rel, allowedPath(rel) && hmac.Equal([]byte(fileID), []byte(g.fileID(s, root, rel)))
}
func projectRootAllowed(base, data string) bool {
	if !filepath.IsAbs(base) || base == filepath.Dir(base) || sameHostPath(base, home()) {
		return false
	}
	if rel, err := filepath.Rel(data, base); err == nil && filepath.IsLocal(rel) {
		return false
	}
	return !sameHostPath(base, data)
}

func authorizedRoot(c *core, root int64, thread ...int64) (msg, bool) {
	var target uint64
	if len(thread) > 0 {
		target = uint64(thread[0])
	}
	m, err := c.request(msg{Kind: CMD_REMOTE, S1: "root", Thread: root, Base: target})
	return m, err == nil && m.S1 == "root" && m.Thread == root && m.Project > 0 && filepath.IsAbs(m.S2)
}
func validPath(root *os.Root, rel string, missing bool) bool {
	cur := "."
	for _, part := range strings.Split(rel, "/") {
		cur = filepath.Join(cur, part)
		st, e := root.Lstat(cur)
		if e != nil {
			return missing && os.IsNotExist(e)
		}
		if st.Mode()&os.ModeSymlink != 0 || !st.IsDir() && !st.Mode().IsRegular() {
			return false
		}
	}
	return true
}
func (g *gateway) workspace(w http.ResponseWriter, r *http.Request, c *core, op string) {
	parts := strings.Split(op, "/")
	if len(parts) < 3 || len(parts) > 4 {
		reject(w, 400, "工作区参数错误")
		return
	}
	rootID := idOf(parts[1])
	grant, ok := authorizedRoot(c, rootID)
	if !ok {
		reject(w, 403, "无法访问该工作区")
		return
	}
	fileID := ""
	if len(parts) == 4 {
		fileID = parts[3]
	}
	rel, ok := g.pathOf(c.ready, rootID, fileID)
	if !ok {
		reject(w, 403, "文件授权无效")
		return
	}
	base, err := filepath.EvalSymlinks(grant.S2)
	if err != nil || !projectRootAllowed(base, g.dir) {
		reject(w, 403, "请选择独立的项目目录")
		return
	}
	root, err := os.OpenRoot(base)
	if err != nil {
		reject(w, 404, "项目目录不可用")
		return
	}
	defer root.Close()
	if !validPath(root, rel, parts[2] == "diff") {
		reject(w, 403, "不支持链接或特殊文件")
		return
	}
	// 读取期间可能撤销授权或替换工作树。
	authorized := func() bool {
		fresh, ok := authorizedRoot(c, rootID)
		return ok && fresh.S2 == grant.S2
	}
	var result object
	switch parts[2] {
	case "files":
		f, e := root.OpenFile(rel, readFlags, 0)
		if e != nil {
			reject(w, 404, "文件不可用")
			return
		}
		defer f.Close()
		info, e := f.Stat()
		if e != nil {
			reject(w, 404, "文件不可用")
			return
		}
		if info.IsDir() {
			children, e := f.ReadDir(3001)
			if e != nil && e != io.EOF {
				reject(w, 403, "目录不可读")
				return
			}
			sort.Slice(children, func(i, j int) bool {
				if children[i].IsDir() != children[j].IsDir() {
					return children[i].IsDir()
				}
				return children[i].Name() < children[j].Name()
			})
			entries := []object{}
			for _, entry := range children[:min(len(children), 3000)] {
				child := filepath.ToSlash(filepath.Join(rel, entry.Name()))
				if !allowedPath(child) || !entry.IsDir() && !entry.Type().IsRegular() {
					continue
				}
				entries = append(entries, object{"name": entry.Name(), "id": g.fileID(c.ready, rootID, child), "folder": entry.IsDir()})
			}
			result = object{"name": rel, "entries": entries, "truncated": len(children) > 3000}
		} else if info.Mode().IsRegular() {
			serveFile(w, r, f, info, rel, 10<<20, authorized)
			return
		}
	case "diff":
		if rel == "." {
			reject(w, 400, "请选择一个文件")
			return
		}
		out, e := diff(r.Context(), base, root, rel, r.URL.Query().Get("ignoreWhitespace") == "1")
		if e != nil {
			reject(w, 422, "无法显示该文件的差异")
			return
		}
		result = object{"name": rel, "text": out}
	}
	if result == nil {
		reject(w, 404, "不支持此类型")
		return
	}
	if !authorized() {
		reject(w, 403, "授权已失效")
		return
	}
	answer(w, 200, result)
}

// 消息附件和工作区文件复用预览、分段和下载。下载只返回字节，不让浏览器执行主机文件。
func serveFile(w http.ResponseWriter, r *http.Request, f *os.File, info os.FileInfo, name string, maxImage int64, authorized func() bool) {
	var result object
	var data []byte
	if r.URL.Query().Get("download") == "1" {
		if info.Size() > maxUpload {
			reject(w, 422, "下载限 32 MiB 以内")
			return
		}
		data = make([]byte, info.Size())
		if _, err := io.ReadFull(f, data); err != nil {
			reject(w, 422, "文件读取失败")
			return
		}
	} else {
		result = filePreview(w, r, f, info, maxImage)
		if result == nil {
			return
		}
		result["name"], result["size"] = name, info.Size()
	}
	if !authorized() {
		reject(w, 403, "授权已失效")
		return
	}
	if data != nil {
		w.Header().Set("Content-Type", "application/octet-stream")
		w.Header().Set("Content-Disposition", "attachment")
		w.Write(data)
	} else {
		answer(w, 200, result)
	}
}

func filePreview(w http.ResponseWriter, r *http.Request, f *os.File, info os.FileInfo, maxImage int64) object {
	var e error
	// 翻页仍然逐次验证项目和文件身份，文件更新后不能拼接两版内容。
	stamp := number(info.Size()) + "-" + number(info.ModTime().UnixNano())
	var offset int64
	if raw := r.URL.Query().Get("offset"); raw != "" {
		offset, e = strconv.ParseInt(raw, 10, 64)
		if e != nil || offset < 0 || offset >= info.Size() || r.URL.Query().Get("stamp") != stamp {
			reject(w, 409, "文件已更新，请重新打开")
			return nil
		}
	}
	const chunk = 1 << 20
	b, e := io.ReadAll(io.NewSectionReader(f, offset, chunk+1))
	if e != nil {
		reject(w, 422, "无法读取文件")
		return nil
	}
	if mime := previewImageType(b); mime != "" && info.Size() <= maxImage {
		if offset != 0 {
			reject(w, 422, "图片不能分段预览")
			return nil
		}
		if info.Size() > int64(len(b)) {
			full := make([]byte, info.Size())
			n := copy(full, b)
			if _, e = f.ReadAt(full[n:], int64(n)); e != nil {
				reject(w, 422, "图片读取失败")
				return nil
			}
			b = full
		}
		return object{"image": "data:" + mime + ";base64," + base64.StdEncoding.EncodeToString(b)}
	} else if mime != "" || bytes.IndexByte(b, 0) >= 0 || bytes.HasPrefix(b, []byte("%PDF-")) {
		return object{"binary": true}
	} else {
		if len(b) > chunk {
			end := chunk
			if line := bytes.LastIndexByte(b[:chunk], '\n'); line > chunk/2 {
				end = line + 1
			} else {
				for end > 0 && !utf8.RuneStart(b[end]) {
					end--
				}
			}
			if end == 0 {
				reject(w, 422, "无法预览此文件")
				return nil
			}
			b = b[:end]
		}
		if !utf8.Valid(b) {
			return object{"binary": true}
		}
		result := object{"text": string(b), "stamp": stamp}
		if offset+int64(len(b)) < info.Size() {
			result["next"] = offset + int64(len(b))
		}
		return result
	}
}

func tracked(ctx context.Context, dir, rel string) bool {
	cmd := exec.CommandContext(ctx, "git", "--literal-pathspecs", "--no-optional-locks", "-c", "core.fsmonitor=false", "ls-files", "--error-unmatch", "--", rel)
	cmd.Dir = dir
	return cmd.Run() == nil
}

func diff(ctx context.Context, dir string, root *os.Root, rel string, ignoreWhitespace bool) (string, error) {
	ctx, cancel := context.WithTimeout(ctx, 7*time.Second)
	defer cancel()
	args := []string{"--literal-pathspecs", "--no-optional-locks", "-c", "core.fsmonitor=false", "-c", "color.ui=false", "diff", "--no-ext-diff", "--no-textconv", "--no-color"}
	if ignoreWhitespace {
		args = append(args, "--ignore-all-space")
	}
	args = append(args, "HEAD", "--", rel)
	cmd := exec.CommandContext(ctx, "git", args...)
	cmd.Dir = dir
	cmd.Env = append(os.Environ(), "GIT_TERMINAL_PROMPT=0", "GIT_PAGER=cat")
	var b limited
	cmd.Stdout = &b
	e := cmd.Run()
	if ctx.Err() != nil {
		return "", ctx.Err()
	}
	if e == nil && len(b.Bytes()) == 0 && ignoreWhitespace && tracked(ctx, dir, rel) {
		return "", nil
	}
	if e == nil && len(b.Bytes()) > 0 {
		return b.String(), nil
	}
	// 新文件在 HEAD 中没有基线，按新增文本展示。
	if e != nil && len(b.Bytes()) != 0 {
		return "", e
	}
	f, e := root.OpenFile(rel, readFlags, 0)
	if e != nil {
		return "", e
	}
	defer f.Close()
	data, e := io.ReadAll(io.LimitReader(f, (1<<20)+1))
	if e != nil || len(data) > 1<<20 || !utf8.Valid(data) || bytes.IndexByte(data, 0) >= 0 {
		return "", errors.New("非文本文件")
	}
	return "+++ " + rel + "\n+" + strings.ReplaceAll(strings.TrimSuffix(string(data), "\n"), "\n", "\n+"), nil
}

func (g *gateway) changes(s msg, m msg) object {
	files := []object{}
	for _, line := range strings.Split(string(m.Blob), "\n") {
		row := strings.SplitN(line, "\t", 5)
		if len(row) != 5 || !allowedPath(row[4]) {
			continue
		}
		// 轮次差异与工作目录的文件凭据使用不同的作用域。
		key := m.Thread
		if m.I2 > 0 {
			key = -key
		}
		files = append(files, object{"status": row[0], "added": row[1], "removed": row[2], "staged": row[3] == "1", "path": row[4], "id": g.fileID(s, key, row[4])})
		if len(files) == 3000 {
			break
		}
	}
	return object{"op": "changes", "root": number(m.Thread), "turn": m.I2, "files": files, "failed": m.I3 == RES_ERROR || m.I3 == RES_GONE}
}

// 单轮差异只比较两个检查点。不能拿当前工作区的文件冒充历史内容。
func (g *gateway) turnDiff(m msg) object {
	result := object{"op": "turnDiff", "thread": number(m.Thread), "turn": m.I2, "name": m.S1, "failed": true}
	head, body, ok := bytes.Cut(m.Blob, []byte{'\n'})
	if !ok || m.I3 != RES_SNAP || len(body) > 4<<20 {
		return result
	}
	sizes := strings.Split(string(head), "\t")
	if len(sizes) != 3 {
		return result
	}
	dir, err := os.MkdirTemp(private(g.dir), "diff-")
	if err != nil {
		return result
	}
	defer os.RemoveAll(dir)
	for i, name := range []string{"old", "new"} {
		n, err := strconv.Atoi(sizes[i])
		if err != nil || n < -1 {
			return result
		}
		n = max(n, 0)
		if n >= len(body) || body[n] != 0 || !utf8.Valid(body[:n]) || os.WriteFile(filepath.Join(dir, name), body[:n], 0600) != nil {
			return result
		}
		body = body[n+1:]
	}
	ctx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	cmd := exec.CommandContext(ctx, "git", "diff", "--no-index", "--no-color", "--no-ext-diff", "--no-textconv", "--", "old", "new")
	cmd.Dir = dir
	var out limited
	cmd.Stdout = &out
	if err := cmd.Run(); err != nil && (cmd.ProcessState == nil || cmd.ProcessState.ExitCode() != 1) {
		return result
	}
	result["text"], result["failed"] = out.String(), false
	return result
}

type uploadMeta struct {
	fileHeader
	Project int64 `json:"project,string"`
	Root    int64 `json:"root,string"`
	Thread  int64 `json:"thread,string"`
	Created int64 `json:"created"`
}

func (g *gateway) uploadBase(s msg) string { return private(g.dir, "uploads", s.S4, decimal(s.Base)) }
func (g *gateway) filePath(s msg, id string, m uploadMeta) string {
	return private(g.dir, "files", s.S4, decimal(s.Base), number(m.Project), number(m.Thread), id+"-"+m.Name)
}

func (g *gateway) upload(w http.ResponseWriter, r *http.Request, c *core, op string) {
	if c.ready.I1 != 2 {
		reject(w, 403, "只读设备不能上传")
		return
	}
	select {
	case g.transfers <- struct{}{}:
		defer func() { <-g.transfers }()
	default:
		reject(w, 429, "请等待其他上传完成")
		return
	}
	base := g.uploadBase(c.ready)
	if op == "uploads" && r.Method == "POST" {
		var req struct {
			fileHeader
			Root   string `json:"root"`
			Thread string `json:"thread"`
		}
		if !parse(w, r, &req) {
			return
		}
		grant, ok := authorizedRoot(c, idOf(req.Root), idOf(req.Thread))
		if !ok || !req.valid() {
			reject(w, 400, "无权访问或附件参数错误")
			return
		}
		if !g.allow("upload/"+c.ready.S4, 32, time.Minute) {
			reject(w, 429, "请稍后上传")
			return
		}
		id := random(16)
		meta := uploadMeta{req.fileHeader, grant.Project, grant.Thread, idOf(req.Thread), time.Now().Unix()}
		if saveJSON(filepath.Join(base, id+".json"), meta) != nil || writePrivate(filepath.Join(base, id+".part"), nil) != nil {
			reject(w, 507, "无法保存附件")
			return
		}
		answer(w, 201, object{"id": id, "offset": 0})
		return
	}
	parts := strings.Split(op, "/")
	if len(parts) < 2 || len(parts) > 3 || !validID(parts[1]) {
		reject(w, 404, "上传记录无效")
		return
	}
	id := parts[1]
	gate := &g.locks[int(id[0]+id[1])%len(g.locks)]
	gate.Lock()
	defer gate.Unlock()
	var m uploadMeta
	if loadJSON(filepath.Join(base, id+".json"), &m) != nil || !m.valid() || time.Now().Unix()-m.Created > 86400 {
		reject(w, 404, "上传已过期或无权访问")
		return
	}
	grant, ok := authorizedRoot(c, m.Root, m.Thread)
	if !ok || grant.Project != m.Project {
		reject(w, 403, "该项目已不可用")
		return
	}
	temp := filepath.Join(base, id+".part")
	final := g.filePath(c.ready, id, m)
	if len(parts) == 2 && r.Method == "DELETE" {
		if _, e := os.Stat(final); e == nil {
			reject(w, 409, "已上传的附件可能已被会话引用")
			return
		}
		os.Remove(temp)
		os.Remove(filepath.Join(base, id+".json"))
		answer(w, 200, object{"ok": true})
		return
	}
	if st, e := os.Stat(final); e == nil && st.Size() == m.Size {
		answer(w, 200, object{"id": id, "offset": m.Size, "complete": true})
		return
	}
	fi, err := os.Stat(temp)
	if err != nil {
		reject(w, 404, "上传已失效")
		return
	}
	if len(parts) == 2 && r.Method == "GET" {
		answer(w, 200, object{"id": id, "offset": fi.Size()})
		return
	}
	if len(parts) == 2 && r.Method == "PUT" {
		off, e := strconv.ParseInt(r.Header.Get("Upload-Offset"), 10, 64)
		if e != nil || off != fi.Size() {
			answer(w, 409, object{"offset": fi.Size(), "error": "进度已更新"})
			return
		}
		b, e := io.ReadAll(http.MaxBytesReader(w, r.Body, 256<<10))
		if e != nil || len(b) == 0 || int64(len(b)) > m.Size-off {
			reject(w, 413, "分片大小无效")
			return
		}
		if _, ok = authorizedRoot(c, m.Root, m.Thread); !ok {
			reject(w, 403, "上传授权已失效")
			return
		}
		f, e := os.OpenFile(temp, os.O_WRONLY|os.O_APPEND, 0600)
		if e == nil {
			_, e = f.Write(b)
			if err := f.Close(); e == nil {
				e = err
			}
		}
		if e != nil {
			reject(w, 507, "分片写入失败")
			return
		}
		answer(w, 200, object{"offset": off + int64(len(b))})
		return
	}
	if len(parts) == 3 && parts[2] == "finish" && r.Method == "POST" {
		if fi.Size() != m.Size {
			reject(w, 409, "文件尚未传完")
			return
		}
		f, e := os.Open(temp)
		if e != nil {
			reject(w, 404, "上传已失效")
			return
		}
		h := sha256.New()
		_, e = io.Copy(h, f)
		f.Close()
		if e != nil || hex.EncodeToString(h.Sum(nil)) != m.SHA {
			reject(w, 409, "附件摘要不匹配，请重新选择")
			return
		}
		if _, ok = authorizedRoot(c, m.Root, m.Thread); !ok {
			reject(w, 403, "授权已失效")
			return
		}
		if os.MkdirAll(filepath.Dir(final), 0700) != nil || os.Rename(temp, final) != nil {
			reject(w, 507, "无法保存附件")
			return
		}
		answer(w, 200, object{"id": id, "offset": m.Size, "complete": true})
		return
	}
	reject(w, 405, "不支持该上传操作")
}

func (g *gateway) references(s msg, ids []string, thread int64) (string, error) {
	if len(ids) == 0 {
		return "", nil
	}
	if len(ids) > 12 {
		return "", errors.New("附件过多")
	}
	seen := map[string]bool{}
	paths := []string{}
	for _, id := range ids {
		var m uploadMeta
		if !validID(id) || loadJSON(filepath.Join(g.uploadBase(s), id+".json"), &m) != nil || !m.valid() || time.Now().Unix()-m.Created > 86400 {
			return "", errors.New("附件不可用")
		}
		if m.Thread != thread {
			return "", errors.New("附件不属于当前会话")
		}
		if seen[id] {
			continue
		}
		seen[id] = true
		file := g.filePath(s, id, m)
		if st, e := os.Lstat(file); e != nil || !st.Mode().IsRegular() || st.Size() != m.Size {
			return "", errors.New("附件未上传完成")
		}
		paths = append(paths, file)
	}
	b, e := json.Marshal(paths)
	return string(b), e
}

func (g *gateway) sweep(ctx context.Context) {
	tick := time.NewTicker(6 * time.Hour)
	defer tick.Stop()
	for {
		for dir, days := range map[string]int{"uploads": 1, "files": 30} {
			filepath.WalkDir(private(g.dir, dir), func(p string, entry os.DirEntry, err error) error {
				if err != nil || entry.IsDir() || entry.Type()&os.ModeSymlink != 0 {
					return nil
				}
				st, e := entry.Info()
				if e == nil && time.Since(st.ModTime()) > time.Duration(days)*24*time.Hour {
					os.Remove(p)
				}
				return nil
			})
		}
		select {
		case <-ctx.Done():
			return
		case <-tick.C:
		}
	}
}
