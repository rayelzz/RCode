# RCode

[English](README.md) · **简体中文** · 作者 Rayel

RCode 是一款原生桌面编程工作台。你可以在同一个窗口里和 Claude Code、Codex 等编程助手对话，打开它们改过的文件，逐行批注，再到终端运行测试。

在 Mac 上，遇到报错可以直接截图取字，把错误信息放进会话草稿。离开电脑后，也可以在手机浏览器里打开同一条会话，查看进度、确认请求或继续提问。

[快速开始](#第一次打开项目) · [手机端预览](#手机端预览) · [技术架构](#技术架构) · [源码构建](#在-mac-上从源码构建)

[代码签名政策（Code signing policy）](README.md#code-signing-policy) · [隐私说明](PRIVACY.md#隐私说明)

[![RCode 工作台左侧是会话和文件，中间是北斗七星，右侧是侧聊里的仙后座](assets/screenshots/side-chat.zh.png)](assets/screenshots/side-chat.zh.png)

*在 Luna 演示项目里，主会话保留北斗七星，侧聊用仙后座试配色。点击桌面截图查看 3440 × 1440 原图。*

## 第一次打开项目

从本仓库开始，按[构建步骤](#在-mac-上从源码构建)运行 `make dev`。需要 SSH 或手机访问时，运行 `make package`，解压后将 `RCode DEV.app` 和 `RCode DEV 组件` 放在同一目录。

1. **接入编程助手**　在运行项目的电脑上安装并登录 Claude Code、Codex 或支持 ACP 协议的命令行客户端。打开「设置 → 命令行客户端」查看 RCode 找到了哪些助手。要添加其他账号或 API 供应商，进入「设置 → 模型与账号」。
2. **打开项目**　点击「添加项目文件夹」，选择代码目录。按 `⌘N` 新建会话，在输入框里选好助手、模型和权限模式。
3. **给助手一个具体任务**　以 Luna 为例，输入「给星图加一个星等筛选器，默认显示 4 等及更亮的星。」
4. **检查改动**　打开本轮的代码差异，看看 `src/sky.ts` 里的筛选条件是否从 `<` 改成了 `<=`。点这一行写下「请补一条测试，确认星等正好为 4.0 的星也会显示」，选「发送给 agent」。按 `⌘J` 打开终端运行测试，再到 Git 面板暂存和提交。

[![左侧勾选 Git 文件，中间查看星图，右侧核对星等上限和筛选条件的改动](assets/screenshots/git-review.zh.png)](assets/screenshots/git-review.zh.png)

按 `⇧⌘P` 打开命令面板，输入操作名称。刚安装的助手没有出现时，运行「重新查找 Agent」。按 `⌘,` 打开设置，在「通用 → 界面语言」切换中英文。

## 同时处理几件事

| 你想做什么 | 怎么做 | 对项目文件的影响 |
| --- | --- | --- |
| 跑测试时顺便试个配色 | 输入 `/side 换成仙后座，试试青绿色的连线。`，也可以用 `/btw`。点「引用到主会话」把答案放回草稿 | 侧聊和主会话共用当前文件 |
| 从之前的回复试另一种思路 | 在那条回复下点「从这条回复分叉」 | 新会话从那条回复接着聊，文件仍是当前版本 |
| 并行实现两种方案 | 在 Git 项目的命令面板里选「在工作树中新建会话」 | 每个工作树有独立的工作目录和分支，选定方案后再把改动带回原分支 |

桌面端固定使用工作台。在「设置 → 外观」里可以分别选择浅色和深色主题，调整项目 Dock 的位置和项目图块样式。Dock 默认显示在聊天输入框上方。

在「设置 → 外观 → 背景图片」中，浅色和深色各有一张流光背景，可分别更换或恢复默认。拖动「背景透明度」可实时预览文字对比度。数值越高，图片越淡，100% 等同于「关闭」。两个模式共用同一透明度，自选图片仅保存在当前设备上。

把鼠标移到输入框上方的圆点上，Dock 就会展开。点图标切换项目，停在图标上可以查看哪些会话正在执行、等你确认或待验收。

[![工作台的玻璃 Dock 从输入框上方展开，鼠标经过的 Mint 图标随之放大](assets/screenshots/project-dock.zh.png)](assets/screenshots/project-dock.zh.png)

<details>
<summary>查看侧边 Dock 如何显示待验收的会话</summary>

[![在左侧 Dock 悬停查看 Mint 的待验收会话，当前窗口仍显示 Luna 星图](assets/screenshots/dock-hover.zh.png)](assets/screenshots/dock-hover.zh.png)

</details>

## 桌面侧栏

- **文件**　用 ⌘ 或 Shift 多选，右键比较两个文件、复制为提示词或打开终端。拖动可移动，按住 ⌥ 拖动可复制，目标位置已有同名项时停止。按住 ⌥ 点开目录可展开子目录。点「⋯」筛选文件名、切换排序或隐藏忽略项。
- **搜索**　右键目录选择「在目录中查找」。可按大小写、全字、正则和范围过滤，点「⋯」切换树形、仅打开的文件或放大搜索。展开替换栏后，右键匹配行或文件名可预览局部替换。批量替换只处理保留的结果，遇到文件变化会停止，保留已写入的修改。
- **Git**　点分支名切换，右键分支或标签查看更多操作。改动面板「⋯ → 显示与排序」可以切到暂存区布局，勾选直接修改 Git 暂存区。右键回滚会保留储藏，可在「历史与储藏」中恢复。「提交并同步」依次提交、快进拉取、推送。
- **项目和大纲**　项目名下可打开最近项目和附加目录。附加目录从已信任项目中选择，取消勾选只移除引用。大纲的「⋯」可把大纲放在文件树下方、编辑区下方或右侧，折叠状态按文件记忆。

## 预览、编辑和自动化

- **交互预览**　支持可视化回复的助手可以直接在对话里展示可操作的页面。试试「画一张北斗七星图，用滑块调节星等上限，再给网格和星名各加一个开关」。点预览右上角可全屏查看。
- **文件和终端**　按 `⌘P` 打开文件，按 `⇧⌘F` 搜索项目。编辑器支持分屏、跳转到定义、Markdown 和 Mermaid 预览。终端可以直接运行项目命令。

[![左侧大纲列出观测手册的章节，中间可以调节星等，右侧预览 Markdown 手册和示例代码](assets/screenshots/split-view.zh.png)](assets/screenshots/split-view.zh.png)

- **重复任务**　可以让 Bot 按计划执行任务，例如每天汇总提交。
- **用量统计**　在命令面板里选「用量统计」，按项目和模型查看 Token 用量和预估费用。

## Windows 11 x64 测试版

安装包和免安装 ZIP 都使用 RCode DEV。工作台底栏和系统托盘都可打开「工具箱」。在「设置 → 工具箱」开启快捷键后，可以用 `Ctrl + Alt + A` 截图、`Ctrl + Alt + O` 截图取字、`Ctrl + Alt + T` 读取选中的文字。识别结果可以先修改，再翻译、解释或加入当前会话草稿。听写、剪贴板历史和录屏使用 Windows 系统工具。

[Windows 构建、更新条件和验收范围](docs/windows-dev-port.md)

## macOS 工具箱

在其他应用里选中文字，就能翻译、解释、润色或保存到笔记本。遇到无法复制的报错，从菜单栏打开「工具箱 → 截图」，框选报错后点「取字」。校对文字后点「问 AI」，在会话草稿中补充复现步骤再发送。

[![macOS 工具箱设置中的截图与取字、语音输入、划词与翻译选项](assets/screenshots/toolbox.zh.png)](assets/screenshots/toolbox.zh.png)

| 设置入口 | 可以调整什么 |
| --- | --- |
| 工具箱 | 截图与录屏、自动划词、翻译、语音输入、剪贴板历史 |
| 全局快捷键 | 给截图、听写等操作设置单击、双击或长按 |
| 环境与权限 | 为划词授权辅助功能，为截图授权录屏，为听写授权麦克风 |

截图取字在本机完成。语音输入可使用本地模型，开启文字润色后，转写文本会交给选定的润色模型。系统翻译需要 macOS 26 和已安装的语言包。

## 在另一台电脑或手机上继续

完整安装包包含远程组件。工作主机负责保存项目文件、运行终端和编程助手。可以用搭载 Apple 芯片的 Mac，也可以用 x64 或 arm64 架构的 Linux 电脑。

1. 在标题栏打开「本机」。使用远端项目时，选「通过 SSH 添加环境」，检查主机并打开远端目录。本机项目可直接进入下一步。
2. 在「环境与远程访问」中选中工作主机，打开「手机和网页」，配置手机能访问的 HTTPS 地址，开启访问并点「检查入口」。
3. 选择项目和权限，生成一次性二维码。手机扫码申请后，核对两端的六位数字，在电脑上批准配对。

默认只读，可以查看会话、文件和代码差异。选「可操作」后，还可以发消息、审批请求和接管终端。手机断网后，任务会在保持运行的工作主机上继续。[远程安装与配对](remote/README.md)

## 手机端预览

以下四套九宫格展示了同一组演示场景。手机浏览器连接隔离的工作主机，项目、对话、账号和用量均为模拟数据。点击图片可查看 **3888 × 7686** 无损原图。

| 浅色 · 无壁纸 | 纯黑 · 无壁纸 |
| :---: | :---: |
| [![浅色背景的手机工作台](assets/screenshots/mobile-light.webp)](assets/screenshots/mobile-light.webp) | [![纯黑背景的手机工作台](assets/screenshots/mobile-black.webp)](assets/screenshots/mobile-black.webp) |

| 流光壁纸 | 星夜 · 无壁纸 |
| :---: | :---: |
| [![流光壁纸下的手机工作台](assets/screenshots/mobile-aurora.webp)](assets/screenshots/mobile-aurora.webp) | [![星夜深蓝主题的手机工作台](assets/screenshots/mobile-midnight.webp)](assets/screenshots/mobile-midnight.webp) |

从左到右，第一行是会话列表、交互星图和操作审批，第二行是 Markdown 预览、Git 差异和终端，第三行是模型选择、用量统计和外观设置。

## 技术架构

RCode 把界面和任务执行分开。你在 Mac 上让助手改一行代码，再用手机批准请求，两次操作都交给同一台工作主机。文件、终端、助手进程和会话记录都留在那台主机上。手机断网后，只要主机和后台仍在运行，任务就能继续。

```mermaid
flowchart TD
    Desktop["原生桌面 · CUI"] <-->|本机连接| Core["工作主机 · C99 核心"]
    Desktop <-->|远程项目| SSH["SSH 连接助手"]
    SSH <--> Core
    Mobile["手机浏览器"] <-->|HTTPS / WSS| Gateway["Go 网关"]
    Gateway <--> Core
    Core <--> Agents["Codex · Claude Code · ACP"]
    Core <--> Workspace["文件 · Git · 终端"]
    Core <--> DB[("SQLite 会话库")]
```

| 模块 | 实现与职责 |
| --- | --- |
| [桌面界面](src/ui/) | C99 和 CUI 绘制工作台、聊天、编辑器和差异视图。macOS 优先使用 Metal。终端通过 libghostty-vt 解析输出。 |
| [通信协议](src/proto/) | 界面发送命令，后台返回事件。重新连接时，界面订阅当前状态并重新接入终端。 |
| [任务与数据](src/core/) | libuv 驱动事件循环，统一管理项目、会话、Git 和终端。SQLite 保存会话和消息。 |
| [助手适配](src/core/agent/) | Codex 和 Claude Code 使用各自的驱动，其他兼容客户端走 ACP。各驱动把流式回复、工具调用和审批转换成工作台事件。 |
| [远程主机](src/host/) · [连接与网页](remote/) | 无界面主机复用桌面核心。Go 组件负责 SSH 接入、设备配对和网页网关，手机端由 HTML、CSS 和 JavaScript 实现。 |
| [系统能力](src/os/) | macOS 通过 Objective-C 调用屏幕采集、文字识别和音频等系统能力。系统翻译由独立的 Swift 助手完成。 |

以一次手机审批为例，网关先核对设备和项目权限，再把你的选择交给核心。核心将结果发回等待中的助手，随后把新的执行状态同步给打开这条会话的设备。

## 在 Mac 上从源码构建

在搭载 Apple 芯片的 Mac 上，准备好 CMake、Python 3 和带 macOS 26 SDK、`swiftc` 的 Xcode 开发工具。在项目根目录运行以下命令，构建并启动 **RCode DEV**。

```sh
make dev
```

| 命令 | 结果 |
| --- | --- |
| `make app` | 构建桌面应用 `build-dev/RCode DEV.app` |
| `make package` | 生成含 SSH 和手机访问组件的 `build-dev/RCode DEV.zip` |
| `make install` | 构建并安装完整套件，应用位于 `/Applications/RCode DEV.app` |
| `make unit` | 构建并运行单元测试 |

完整打包和安装还需要 Go 1.25 或更高版本，以及能运行 `linux/amd64` 和 `linux/arm64` 容器的 Docker。更新安装前，先退出正在运行的 DEV 应用和后台服务。

DEV 使用 `~/.rcode-dev/`，正式版使用 `~/.rcode/`。两版分别保存会话、偏好和设备配对。用两版打开同一个项目目录时，编辑的是同一份文件。

## 代码签名政策

RCode 正在向 [SignPath Foundation](https://signpath.org/) 申请 Windows 代码签名。**0.1.0 正式版和 DEV 版的 Windows 安装包及可执行文件均未签名**。更新清单的签名用于校验更新信息，不能作为 Windows 发布者身份证明。

申请范围为本仓库通过 [GitHub Actions](.github/workflows/desktop-release.yml) 从源码构建的 RCode Windows 程序和安装器，不包含微软 WebView2 加载器等第三方二进制文件。[@rayelzz](https://github.com/rayelzz) 负责维护、提交和审核。若获批，每次签名请求都由该维护者核对提交、构建和待发布文件后手动批准。

详见 [Code signing policy](README.md#code-signing-policy) 和[隐私说明](PRIVACY.md#隐私说明)。

## 致谢

RCode 基于 [YCode](https://github.com/yaibest/ycode) 的工作台源码开发。感谢 YCode 作者和贡献者。macOS 工具箱包含从 RayType 移植和修改的代码。

[T3 Code](https://github.com/pingdotgg/t3code)、[Orca](https://github.com/stablyai/orca) 和 [Cindy](https://github.com/makecindy/cindy) 为工作台布局、工作树和助手协作提供了设计参考。编辑器和语法高亮使用了从 [Winc](https://github.com/DEEIX-AI/Winc) 移植的代码。

[工作台许可](LICENSE) · [版权声明](NOTICE) · [第三方许可](THIRD-PARTY-LICENSES.txt) · [原生工具许可](native/macos/LICENSE)
