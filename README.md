# RCode

**English** · [简体中文](README.zh-CN.md) · By Rayel

RCode is a native desktop workspace for coding with agents. Work with Claude Code, Codex, or another agent in the same window where you edit files, comment on individual lines, and run tests.

On a Mac, you can capture an error from another app and put the text straight into a chat draft. When you step away, open the same thread in your phone’s browser to check progress, approve a request, or ask a follow-up question.

[Quick start](#open-your-first-project) · [Mobile gallery](#mobile-gallery) · [Architecture](#architecture) · [Build](#build-from-source-on-macos)

[Code signing policy](#code-signing-policy) · [Privacy policy](PRIVACY.md)

[![RCode Workbench with threads and files on the left, the Big Dipper in the main thread, and Cassiopeia in a side chat](assets/screenshots/side-chat.en.png)](assets/screenshots/side-chat.en.png)

*In the Luna demo project, the Big Dipper stays in the main thread while a side chat tries a new palette on Cassiopeia. Click a desktop screenshot for the 3440 × 1440 original.*

## Open your first project

Follow the [build instructions](#build-from-source-on-macos) and run `make dev` to launch the desktop app. For SSH or mobile access, run `make package`, unzip the result, and keep `RCode DEV.app` together with the `RCode DEV 组件` folder.

1. **Connect an agent.** On the computer where the project runs, install and sign in to Claude Code, Codex, or a command-line client that supports the Agent Client Protocol (ACP). Open **Settings → Command-line clients** to see what RCode found. Add extra accounts or API providers under **Settings → Models & accounts**.
2. **Open a project.** Click **Add a project folder** and select your code directory. Press `⌘N` to start a thread. Choose an agent, model, and permission mode in the message box.
3. **Give the agent a specific task.** For Luna, try “Show stars of magnitude 4 or brighter. Add a slider to adjust the limit.”
4. **Review the changes.** Open the diff for that turn and check whether the filter in `src/sky.ts` changed from `<` to `<=`. Click the line, write “Add a test to confirm that a star at magnitude 4.0 still appears,” and choose **Send to the agent**. Press `⌘J` to open the terminal and run the tests. Then stage and commit your changes in the Git panel.

[![Select files in Git on the left and compare the star chart with changes to the magnitude limit and filter on the right](assets/screenshots/git-review.en.png)](assets/screenshots/git-review.en.png)

Press `⇧⌘P` to find a command by name. If a newly installed agent is missing, run **Scan for agents again**. Press `⌘,` to open Settings, then choose **General → Interface Language** to switch between English and Simplified Chinese.

## Work on several things at once

| What you want to do | How to do it | What happens to the files |
| --- | --- | --- |
| Try a new palette while tests run | Type `/side Try teal lines with Cassiopeia.` or use `/btw`. Choose **Quote in main chat** to add the answer to your draft. | The side chat shares the main thread’s files. |
| Explore a different idea from an earlier reply | Choose **Fork from this response** below the reply. | The new thread starts with the conversation up to that reply. The files stay at their current versions. |
| Build two approaches in parallel | Open the command palette in a Git project and choose **New thread in a worktree**. | Each worktree has its own directory and branch. Bring the changes you want back to your original branch. |

RCode opens in Workbench. In **Settings → Appearance**, choose separate light and dark themes, adjust project tiles, and move the project Dock. It appears above the chat input by default.

Under **Settings → Appearance → Background**, choose a separate image for light and dark modes or restore either default. Drag **Background transparency** to preview text contrast in both modes. Higher values fade the image. At 100%, the background is off and your images are preserved. Custom images stay on this device.

Hover over the dots above the message box to expand the Dock. Click an icon to switch projects, or hover over it to see which threads are running, waiting for approval, or ready for review.

[![The glass Dock expands above the message box and enlarges the Mint icon on hover](assets/screenshots/project-dock.en.png)](assets/screenshots/project-dock.en.png)

<details>
<summary>See how the side Dock shows threads ready for review</summary>

[![Hovering over Mint in the side Dock reveals a thread ready for review while Luna stays open](assets/screenshots/dock-hover.en.png)](assets/screenshots/dock-hover.en.png)

</details>

## Desktop sidebar

- **Files** — Use ⌘ or Shift to select several entries. Right-click to compare two files, copy text as a prompt or open a terminal. Drag to move or ⌥-drag to copy. An existing destination stops the operation. ⌥-click a directory to expand its children. The ⋯ menu controls filtering, sorting and ignored entries.
- **Search** — Right-click a folder to scope a search. Use ⋯ to group by directory, limit results to open files or expand the search panel. Open the replace field and right-click a match or file to preview replacements. Batch replacement skips dismissed results and stops on a changed file. Earlier writes remain in place.
- **Git** — Right-click a branch or tag for actions. In the changes panel, ⋯ → View and sort → Staging area makes checkboxes update the Git index. Revert saves a stash, recoverable from History and stashes. Commit and sync commits, pulls with fast-forward only and pushes.
- **Projects and outline** — Use the project menu to reopen recent projects or link folders from trusted projects. Unchecking a folder only removes its link. Place the outline below the file tree, below the editor or on its right. Folding is remembered per file.

## Previews, editing, and automation

- **Interactive previews.** Agents that support visual replies can put a working preview directly in a thread. Try “Draw the Big Dipper with a slider for the magnitude limit and buttons to toggle the grid and star labels.” Use the button in the upper right to go full screen.
- **Files and terminal.** Press `⌘P` to open a file or `⇧⌘F` to search the project. Split the editor, jump to a definition, or preview Markdown and Mermaid diagrams. Run project commands in the terminal.

[![The outline on the left lists sections of the Luna observing guide, with the interactive chart beside the Markdown preview and code sample](assets/screenshots/split-view.en.png)](assets/screenshots/split-view.en.png)

- **Recurring tasks.** Schedule a bot to summarize commits each morning.
- **Usage.** Choose **Usage statistics** in the command palette to see token counts and estimated costs by project and model.

## Windows 11 x64 development build

Both the installer and portable ZIP run RCode DEV. Open Toolbox from the status bar or system tray. Enable shortcuts in Settings → Toolbox to capture a region (`Ctrl + Alt + A`), recognize text (`Ctrl + Alt + O`), or read the current selection (`Ctrl + Alt + T`). Review the text before translating it, asking for an explanation, or adding it to a draft. Dictation, clipboard history, and screen recording use Windows system tools.

[Windows build and verification notes (Chinese)](docs/windows-dev-port.md)

## macOS Toolbox

Select text in another app to translate it, get an explanation, rewrite it, or save it as a note. If you can’t copy an error message, choose **Toolbox → Screenshot** from the menu bar, select the error, and click **Text**. Check the text and click **Ask AI** to add it to your draft. Add the steps to reproduce the error before sending.

[![macOS Toolbox settings for screenshots, text recognition, dictation, and translation](assets/screenshots/toolbox.en.png)](assets/screenshots/toolbox.en.png)

| Settings page | What you can configure |
| --- | --- |
| Toolbox | Screenshots, screen recording, the selection toolbar, translation, dictation, and clipboard history |
| Global shortcuts | Single presses, double presses, and long presses for actions such as capture and dictation |
| Environments & permissions | Accessibility for text selection, screen recording for screenshots, and microphone access for dictation |

Text recognition runs on your Mac. Dictation can use a local model. If you enable rewriting, RCode sends the transcript to the model you chose for that step. Apple’s translation service requires macOS 26 and installed language packs.

## Continue on another computer or phone

The full package includes remote access. The host stores your files and runs your terminal and coding agents. The host can be an Apple silicon Mac or an x64 or arm64 Linux machine.

1. Open **Local** in the title bar. For a remote project, choose **Add SSH environment**, check the host, and open the remote folder. For a local project, go straight to the next step.
2. Open **Environments and remote access**, select the host, and open **手机和网页** (Mobile and web). Enter an HTTPS address your phone can reach, enable access, and click **检查入口** (Check endpoint).
3. Select a project and access level, then generate a one-time QR code. Scan it on your phone, request access, and compare the six digits on both screens before approving the device on your computer.

Read-only access is the default. It lets you view threads, files, and diffs. Choose **可操作** (interactive access) to send messages, approve requests, and take over terminal input. If your phone disconnects, tasks continue as long as the host stays awake and running. [Remote setup and pairing (Chinese)](remote/README.md)

## Mobile gallery

These four grids show the same demo scenarios on an isolated host. The projects, conversations, accounts, and usage figures are simulated. The mobile interface is shown in Chinese. Click a grid for its **3888 × 7686** lossless original.

| Light · No wallpaper | Black · No wallpaper |
| :---: | :---: |
| [![Mobile workspace in light mode without wallpaper](assets/screenshots/mobile-light.webp)](assets/screenshots/mobile-light.webp) | [![Mobile workspace on a black background](assets/screenshots/mobile-black.webp)](assets/screenshots/mobile-black.webp) |

| Aurora wallpaper | Midnight · No wallpaper |
| :---: | :---: |
| [![Mobile workspace with the Aurora wallpaper](assets/screenshots/mobile-aurora.webp)](assets/screenshots/mobile-aurora.webp) | [![Mobile workspace in the dark blue Midnight theme](assets/screenshots/mobile-midnight.webp)](assets/screenshots/mobile-midnight.webp) |

Read each row from left to right. The first shows the thread list, an interactive star chart, and an approval request. The second shows Markdown, a Git diff, and the terminal. The third shows the model picker, usage, and appearance settings.

## Architecture

You can ask an agent to change a line of code on your Mac and approve the edit from your phone. Both actions reach the same host. It owns the files, terminal sessions, agent processes, and thread history. If your phone disconnects, work continues while the host and its core process stay up.

```mermaid
flowchart TD
    Desktop["Native desktop · CUI"] <-->|Local connection| Core["Host · C99 core"]
    Desktop <-->|Remote project| SSH["SSH bridge"]
    SSH <--> Core
    Mobile["Mobile browser"] <-->|HTTPS / WSS| Gateway["Go gateway"]
    Gateway <--> Core
    Core <--> Agents["Codex · Claude Code · ACP"]
    Core <--> Workspace["Files · Git · Terminal"]
    Core <--> DB[("SQLite")]
```

| Module | How it works |
| --- | --- |
| [Desktop](src/ui/) | C99 and CUI render the workspace, chat, editor, and diffs. The macOS renderer prefers Metal. The terminal uses libghostty-vt to interpret its output. |
| [Protocol](src/proto/) | Clients send commands and receive events. On reconnect, the desktop subscribes to current state and reattaches to terminals. |
| [Core](src/core/) | A libuv event loop coordinates projects, threads, Git operations, and terminals. SQLite stores conversations and messages. |
| [Agent drivers](src/core/agent/) | Codex and Claude Code have dedicated drivers. Other compatible clients use ACP. Each driver maps streamed replies, tool calls, and approvals to workspace events. |
| [Headless host](src/host/) and [remote access](remote/) | The headless host reuses the desktop core. Go handles SSH connections, pairing, and the web gateway. The mobile client uses HTML, CSS, and JavaScript. |
| [System integration](src/os/) | On macOS, Objective-C connects the toolbox to screen capture, text recognition, and audio services. A separate Swift helper handles system translation. |

When you approve a request on your phone, the gateway checks device and project permissions, then forwards your choice to the core. The core passes it to the waiting agent and sends the resulting state to clients viewing the thread.

## Build from source on macOS

On an Apple silicon Mac, install CMake, Python 3, and Xcode developer tools with the macOS 26 SDK and `swiftc`. From the project root, run this command to build and launch **RCode DEV**.

```sh
make dev
```

| Command | Result |
| --- | --- |
| `make app` | Builds the desktop app at `build-dev/RCode DEV.app` |
| `make package` | Creates `build-dev/RCode DEV.zip` with SSH and mobile access components |
| `make install` | Builds and installs the full package, with the app at `/Applications/RCode DEV.app` |
| `make unit` | Builds and runs the unit tests |

Packaging and installing the full suite also require Go 1.25 or later and Docker with support for both `linux/amd64` and `linux/arm64` containers. Quit the running DEV app and its background services before updating the installation.

DEV stores its data in `~/.rcode-dev/`. The release build uses `~/.rcode/`. The two builds keep separate threads, preferences, and device pairings. If you open the same project directory in both, they edit the same files.

## Code signing policy

RCode is applying to the [SignPath Foundation](https://signpath.org/) for Windows code signing. **The 0.1.0 Windows installer and executables are unsigned**, both DEV and stable. The signatures on the update manifests verify update information. They do not identify a Windows publisher.

RCode builds on the [YCode](https://github.com/yaibest/ycode) workspace. The application covers the RCode Windows executables and installer built from this repository by [GitHub Actions](.github/workflows/desktop-release.yml). Third-party binaries such as Microsoft's WebView2 loader are excluded from the signing request.

- **Maintainer, committer and reviewer** — [@rayelzz](https://github.com/rayelzz) maintains the source and build scripts and reviews external contributions.
- **Signing approver** — [@rayelzz](https://github.com/rayelzz) will manually approve each signing request after checking the source revision, build and intended release files.

If approved, releases signed through the program will carry the credit “Free code signing provided by SignPath.io, certificate by SignPath Foundation”.

See the [privacy policy](PRIVACY.md) for local storage, automatic connections and third-party services.

## Acknowledgments

RCode builds on the [YCode](https://github.com/yaibest/ycode) workspace source. Thank you to the YCode authors and contributors. The macOS Toolbox includes code adapted from RayType.

[T3 Code](https://github.com/pingdotgg/t3code), [Orca](https://github.com/stablyai/orca), and [Cindy](https://github.com/makecindy/cindy) informed the workspace layout, worktrees, and agent collaboration. The editor and syntax highlighter include code ported from [Winc](https://github.com/DEEIX-AI/Winc).

[Workspace license](LICENSE) · [Notices](NOTICE) · [Third-party licenses](THIRD-PARTY-LICENSES.txt) · [Native tools license](native/macos/LICENSE)
