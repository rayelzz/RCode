// RCode 可选接入组件。默认不启动任何网络监听。
package main

import (
	"context"
	"encoding/json"
	"errors"
	"flag"
	"fmt"
	"io"
	"os"
	"strings"
	"time"
)

func printJSON(v any) error { return json.NewEncoder(os.Stdout).Encode(v) }

func run(args []string) error {
	if len(args) == 0 {
		return errors.New("用法  rcode-remote manage | probe | connect | open | list | inspect | mobile | devices")
	}
	if os.Getenv("RCODE_SSH_ASK") == "1" {
		return askPass(args[0])
	}
	dir := dataDir()
	if err := checkChannel(dir); err != nil {
		return err
	}
	gate, err := workbenchLease()
	if err != nil {
		return err
	}
	if gate != nil {
		defer gate.Close()
	}
	ctx, cancel := context.WithTimeout(context.Background(), 3*time.Minute)
	defer cancel()
	if id, yes := strings.CutPrefix(args[0], "open:"); yes {
		return launchWindow(dir, id, "")
	}
	switch args[0] {
	case "open":
		if len(args) < 2 || len(args) > 3 {
			return errors.New("请提供环境编号")
		}
		path := ""
		if len(args) == 3 {
			path = args[2]
		}
		return launchWindow(dir, args[1], path)
	case "local":
		return openLocal(dir)
	case "retry", "disconnect":
		id := os.Getenv("RCODE_REMOTE_ENV")
		if len(args) == 2 {
			id = args[1]
		}
		_, err := contact(dir, id, args[0], "")
		return err
	case "--version", "version":
		fmt.Println("rcode-remote", version)
		return nil
	case "probe", "connect":
		fs := flag.NewFlagSet(args[0], flag.ContinueOnError)
		var r Route
		fs.StringVar(&r.Address, "host", "", "SSH 别名或用户@主机")
		fs.StringVar(&r.Label, "label", "", "显示名称")
		fs.IntVar(&r.Port, "port", 0, "SSH 端口，默认沿用系统配置")
		mode := fs.String("install", "existing", "existing 使用已安装版本，upload 经 SSH 上传，download 从 HTTPS 地址下载")
		base := fs.String("source", "", "主机安装包的 HTTPS 目录")
		if err := fs.Parse(args[1:]); err != nil {
			return err
		}
		if args[0] == "probe" {
			p, e := r.probe(ctx)
			if e != nil {
				return e
			}
			return printJSON(p)
		}
		saved, e := r.start(ctx, *mode, *base)
		if e != nil {
			return e
		}
		return printJSON(saved)
	case "inspect", "ensure":
		info, e := inspect(dir, args[0] == "ensure")
		if e != nil {
			return e
		}
		if args[0] == "ensure" {
			return banner(info)
		}
		return printJSON(info)
	case "list":
		list, e := routes(dir)
		if e != nil {
			return e
		}
		return printJSON(list)
	case "activate":
		if len(args) != 2 {
			return errIdentity
		}
		return activate(dir, args[1])
	case "manage", "folders", "add":
		return manage(dir, args[0], len(args) > 1 && args[1] == "--print-url")
	case "mobile":
		return controlCLI(ctx, dir, args[1:])
	case "devices":
		return controlCLI(ctx, dir, []string{"devices"})
	case "administrate":
		return serveControl(ctx, dir)
	case "gateway":
		return serveGateway(dir)
	case "bridge":
		return bridge(dir)
	case "receive":
		return uploadSSH(dir)
	default:
		return fmt.Errorf("未知操作 %s", args[0])
	}
}
func main() {
	secureProcess()
	if e := run(os.Args[1:]); e != nil && e != io.EOF {
		if errors.Is(e, incompatible) {
			fmt.Fprintln(os.Stderr, "RCODE_INCOMPATIBLE")
		}
		fmt.Fprintln(os.Stderr, e)
		os.Exit(1)
	}
}
