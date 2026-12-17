// 组装独立主机包，签名清单的公钥在构建助手时固定。开发构建的私钥仅存在于内存。
package main

import (
	"archive/tar"
	"compress/gzip"
	"crypto/ed25519"
	"crypto/rand"
	"crypto/sha256"
	"encoding/base64"
	"encoding/json"
	"flag"
	"fmt"
	"log"
	"os"
	"os/exec"
	"path/filepath"
	"runtime"
	"strings"
)

func must(e error) {
	if e != nil {
		log.Fatal(e)
	}
}
func read(path string) []byte { b, e := os.ReadFile(path); must(e); return b }
func main() {
	root := flag.String("build", "../build-dev", "主机构建目录")
	out := flag.String("out", "../build-dev/dist/RCode DEV 组件", "发布目录")
	channel := flag.String("channel", "dev", "工作台版本")
	targets := flag.String("platforms", "darwin-arm64,linux-amd64,linux-arm64", "平台")
	version := flag.String("version", "", "工作台版本号")
	windowsClient := flag.String("windows-client-dir", "", "可选：输出匹配的 Windows DEV 部署信任资料")
	flag.Parse()
	if *channel != "dev" && *channel != "release" || *version == "" || filepath.Base(filepath.Clean(*root)) != "build-"+*channel {
		log.Fatal("请通过 tools/package-macos.sh 构建匹配的工作台和主机包")
	}
	var bundle string
	for _, line := range strings.Split(string(read("../packaging/channels.conf")), "\n") {
		if fields := strings.Split(line, "|"); len(fields) == 4 && fields[0] == *channel {
			bundle = fields[2]
		}
	}
	if *windowsClient != "" && *channel != "dev" {
		log.Fatal("Windows 适配仅输出 DEV 资料")
	}
	if bundle == "" {
		log.Fatal("缺少工作台标识")
	}
	must(os.MkdirAll(*out, 0755))
	_, secret, e := ed25519.GenerateKey(rand.Reader)
	must(e)
	if keyFile := os.Getenv("RCODE_RELEASE_KEY"); *channel == "release" && keyFile != "" {
		seed, e := base64.StdEncoding.DecodeString(strings.TrimSpace(string(read(keyFile))))
		must(e)
		if len(seed) != ed25519.SeedSize {
			log.Fatal("签名种子应为 32 字节")
		}
		secret = ed25519.NewKeyFromSeed(seed)
	}
	pk := base64.StdEncoding.EncodeToString(secret.Public().(ed25519.PublicKey))
	targetsList := strings.Split(*targets, ",")
	// 同一版本号重复打包时，通过内容判断已部署的主机是否需要更新。
	digest := sha256.New()
	for _, dir := range []string{".", "web"} {
		must(filepath.WalkDir(dir, func(path string, ent os.DirEntry, err error) error {
			if err != nil {
				return err
			}
			if ent.IsDir() {
				if dir == "." && path != "." {
					return filepath.SkipDir
				}
				return nil
			}
			if dir == "." && (!strings.HasSuffix(path, ".go") || strings.HasSuffix(path, "_test.go")) && path != "go.mod" && path != "go.sum" {
				return nil
			}
			fmt.Fprintf(digest, "%s:%x\n", path, sha256.Sum256(read(path)))
			return nil
		}))
	}
	for _, target := range targetsList {
		dir := target
		if target == runtime.GOOS+"-"+runtime.GOARCH {
			dir = "host"
		}
		fmt.Fprintf(digest, "%s:%x\n", target, sha256.Sum256(read(filepath.Join(*root, dir, "rcode-host"))))
	}
	revision := fmt.Sprintf("%x", digest.Sum(nil)[:8])
	build := func(target, bin string) {
		platform, arch, ok := strings.Cut(target, "-")
		if !ok {
			log.Fatal("平台名称无效")
		}
		cmd := exec.Command("go", "build", "-trimpath", "-ldflags", "-w -s -X main.publicKey="+pk+" -X main.version="+*version+" -X main.channel="+*channel+" -X main.revision="+revision, "-o", bin, ".")
		cmd.Env = append(os.Environ(), "CGO_ENABLED=0", "GOOS="+platform, "GOARCH="+arch)
		cmd.Stdout = os.Stdout
		cmd.Stderr = os.Stderr
		must(cmd.Run())
	}
	local := runtime.GOOS + "-" + runtime.GOARCH
	build(local, filepath.Join(*out, "rcode-remote"))
	host := read(filepath.Join(*root, "host", "rcode-host"))
	must(os.WriteFile(filepath.Join(*out, "rcode-host"), host, 0755))
	var notices []byte
	for _, file := range []string{"../THIRD-PARTY-LICENSES.txt", "licenses/Go.txt", "licenses/Gorilla-WebSocket.txt", "licenses/go-qrcode.txt", "licenses/Go-Winio.txt", "licenses/Go-x-sys.txt", "web/vendor/xterm-LICENSE", "web/vendor/addon-fit-LICENSE"} {
		notices = append(notices, []byte("\n\n"+filepath.Base(file)+"\n\n")...)
		notices = append(notices, read(file)...)
	}
	must(os.WriteFile(filepath.Join(*out, "LICENSES.txt"), notices, 0644))
	if runtime.GOOS == "darwin" {
		for _, exe := range []string{"rcode-host", "rcode-remote"} {
			args := []string{"--force", "--identifier", bundle + "." + exe}
			if identity := os.Getenv("RCODE_SIGN_ID"); *channel == "release" && identity != "" {
				args = append(args, "--options", "runtime", "--timestamp", "--sign", identity)
			} else {
				args = append(args, "--sign", "-")
			}
			cmd := exec.Command("codesign", append(args, filepath.Join(*out, exe))...)
			cmd.Stderr = os.Stderr
			must(cmd.Run())
		}
	}
	files := map[string]any{}
	for _, target := range targetsList {
		bin := filepath.Join(*root, target, "rcode-remote")
		if target == local {
			bin = filepath.Join(*out, "rcode-remote")
		} else {
			build(target, bin)
		}
		name := filepath.Join(*out, target+".tar.gz")
		f, e := os.Create(name)
		must(e)
		z := gzip.NewWriter(f)
		tarball := tar.NewWriter(z)
		for _, item := range []string{"rcode-host", "rcode-remote"} {
			data := read(filepath.Join(filepath.Dir(bin), item))
			must(tarball.WriteHeader(&tar.Header{Name: item, Mode: 0755, Size: int64(len(data))}))
			_, e = tarball.Write(data)
			must(e)
		}
		must(tarball.WriteHeader(&tar.Header{Name: "LICENSES.txt", Mode: 0644, Size: int64(len(notices))}))
		_, e = tarball.Write(notices)
		must(e)
		must(tarball.Close())
		must(z.Close())
		must(f.Close())
		data := read(name)
		files[target] = map[string]any{"sha256": fmt.Sprintf("%x", sha256.Sum256(data)), "bytes": len(data)}
		fmt.Println(target, len(data))
	}
	manifest, e := json.MarshalIndent(map[string]any{"version": *version, "channel": *channel, "revision": revision, "files": files}, "", "  ")
	must(e)
	must(os.WriteFile(filepath.Join(*out, "manifest.json"), manifest, 0644))
	sig := ed25519.Sign(secret, manifest)
	must(os.WriteFile(filepath.Join(*out, "manifest.sig"), sig, 0644))
	if *windowsClient != "" {
		must(os.MkdirAll(*windowsClient, 0755))
		must(os.WriteFile(filepath.Join(*windowsClient, "public-key.txt"), []byte(pk), 0644))
		must(os.WriteFile(filepath.Join(*windowsClient, "manifest.json"), manifest, 0644))
		must(os.WriteFile(filepath.Join(*windowsClient, "manifest.sig"), sig, 0644))
		for _, target := range targetsList {
			name := target + ".tar.gz"
			must(os.WriteFile(filepath.Join(*windowsClient, name), read(filepath.Join(*out, name)), 0644))
		}
	}
}
