# RCode 插件和插件市场

写插件、上架插件看市场仓库 [rcode-plugins](https://github.com/rayelzz/rcode-plugins) 里的 `README.zh-CN.md` 和 `docs/format.zh-CN.md`。这里只写维护 RCode 这一侧要知道的事。

## 分工

- 插件是一个文件夹加一份 `rcode-plugin.json`。清单的读法、权限说明的写法在 `src/core/plugin/plugdef.c`，市场仓库的 `tools/market.py` 用同一套规则。改一边就改另一边，两边的测试用同一组样例（`tests/unit/test_plugin.c`、市场仓库 `tests/test_market.py`）。
- 市场是一份签过名的目录，放在 rcode-plugins 仓库的 `market` 分支。地址和公钥写在 `src/core/plugin/source.h`。应用只接受签名正确、序号不倒退的目录，下载的包按目录里的 SHA-256 核对。
- macOS 的工具箱是一个插件，见下文。Windows 的工具箱还编在应用里，入口在 `packaging/windows/toolbox.json`，可以停用，不能卸载。

## 插件自己的程序

程序写法在市场仓库的 `docs/format.zh-CN.md`，RCode 这一侧分在这几处：

| 文件 | 管什么 |
|---|---|
| `src/core/plugin/program.c` | 启动、结束、重启和日志。RCode 是 MCP 客户端，程序是服务端，用标准输入输出通信 |
| `src/core/plugin/progapi.c` | 程序能向 RCode 要的东西：问模型、读供应商、写草稿、打开面板、提示 |
| `src/core/plugin/paneldef.c` | 读面板内容。只收认识的控件，数量、层数和长度都有上限，有 fuzz 目标 `panel` |
| `src/ui/views/panelview.c` | 画面板，只用 `kit` 的控件 |

- 没有声明 `uses` 的请求一律拒绝。`providers` 会把供应商密钥交给程序，安装前单独列出。
- 程序的数据在 `<数据目录>/plugins/data/<所有者>.<名字>`，卸载时由用户选择是否删掉。工具箱例外，沿用 `<数据目录>/toolbox`，旧版的笔记和历史都在那里。
- 例子和测试用的插件在 `tests/plugins/todo`，自测是 `tests/run.sh` 的 plugin-program 组。

## 工具箱插件（macOS）

源码在 `src/toolbox/`，系统接口在 `src/os/` 的 `tool*` 和 `tools_mac.m`。它是单独的程序，不带后台和工作台界面，只借用任务调度（`core/sched.c`）、`ui/kit` 的控件和文案表，清单在 `packaging/plugins/toolbox/rcode-plugin.json`。`RCODE_TOOLBOX=OFF` 时不编译，应用安装包就是这样打的。

发布新版本：

1. 改清单里的 `version`，运行 `tools/package-toolbox.sh`，得到 `build-dev/toolbox/rcode-toolbox-<版本>-macos-arm64.zip`，末尾会打印 SHA-256。正式发布时用 `RCODE_SIGN_ID` 签名。
2. 先推送对应的源码（工具箱含 AGPL 代码，发布程序前源码要能拿到），再把安装包传到 RCode 仓库的 `toolbox-v<版本>` 发行页。创建时加 `--latest=false`，否则官网和 README 的“最新版”链接会指到工具箱上。
3. 在 rcode-plugins 仓库写 `plugins/rcode/toolbox.json`：`{"package": "<安装包地址>", "sha256": "<SHA-256>"}`。推送后自动进入市场，装过的人会自动更新。

从内置工具箱升级上来的人：`src/core/plugin/moved.c` 发现数据目录里有旧的工具箱设置或数据，就把设置写成插件的 `settings.json`，等市场里有工具箱时弹一次安装确认。装或不装都只问这一次，数据不动。原来就停用了工具箱的不问。

测试：打包脚本会让 RCode 把安装包装一遍（`tests/rcode-toolbox-package.py`）。`python3 tests/toolbox.py` 单独测这个程序，`tests/run.sh` 的 toolbox 组也会跑它；plugin-moved 组测升级提示。

## 自动上架和人工审核

主题和语法高亮只有数据，检查通过就自动上架。语言包、技能、MCP 服务和带程序的插件要由仓库所有者在提交的 issue 里回复 `/approve <完整提交号>`。语言包能改写权限提示的文字，所以也要看过再放行。

## 签名密钥

- 私钥在 rcode-plugins 仓库的 `market` 环境里，名字是 `MARKET_MINISIGN_KEY`，这个环境只允许 main 分支使用。
- 它和 DEV、正式版的更新密钥是分开的，三者不互用。
- 轮换时先发布带新公钥的应用版本，再换市场的签名。旧版应用从那时起看不到新目录，已经装好的插件照常可用。

## 测试

- `tests/run.sh` 的 plugins 组用本机的假市场，覆盖安装、升级、回退、停用、卸载、签名不对和连不上。需要 minisign 和 openssl，没有时跳过。
- 换市场地址：`RCODE_MARKET_URL` 加 `RCODE_MARKET_PUBKEY`，正式版不认。自测里不设它们就不连市场。
- 手动核对线上市场：上面两个变量填线上的地址和公钥，再设 `RCODE_SELFTEST_PLUGINS=real`。它会把官方插件装进测试数据目录，数据目录照 `tests/run.sh` 的写法指向临时位置。
- 不经过窗口的部分用 `tests/core_client.py` 直接和后台说话。三种供应商协议的模型请求在 `tests/rcode-providers.py`。
- 解析清单、语言包和面板的代码有 fuzz 目标 `plugin`、`langpack` 和 `panel`。
