# RCode privacy policy

[简体中文](#隐私说明) · [Code signing policy](README.md#code-signing-policy)

This policy covers the RCode desktop applications and optional remote access. The computer running a project can be your own computer or a remote host you select.

### Storage and control

RCode stores conversations, settings, usage records, attachments, logs and device pairing information on the relevant host. The default data directories are `.rcode` for stable and `.rcode-dev` for DEV under the user's home directory. Both editions can edit the same project files if you open the same folder. External clients may keep their own histories.

You can remove conversations, revoke paired devices, stop remote access and remove configured accounts. Uninstalling may leave local data in place. To remove the remaining local profile, quit the app and its background services, back up anything you need and remove only the intended edition's data directory. This does not delete copies held by other devices or service providers.

### Network access

- **Updates and model information.** By default, RCode checks GitHub for updates and can download packages automatically. The update request identifies the app version and platform. Change these settings under **Settings → Updates & about**. RCode also refreshes the public [models.dev catalog](https://models.dev/) when its cache is missing or stale. These requests do not include your chat history or project contents. Network services receive connection information such as the IP address.
- **Agents and integrations.** Coding clients, model providers, tools and scheduled tasks can process prompts, code, files, command output and other context according to your configuration and permissions. RCode can query configured providers for models, usage limits or balances using account credentials. External services apply their own data retention and privacy rules.
- **Desktop tools.** Screenshots, selected text, clipboard contents and audio may be processed when you use or enable the corresponding features. Windows screenshot OCR runs locally. Sending text for translation or explanation passes it to the selected model. System dictation and cloud speech or translation services may send audio or text to their providers.
- **Remote access.** SSH connections and paired browsers exchange authorized project data, messages, attachments and terminal input or output with the selected host. Hosts store pairing and request records. A configured gateway or proxy may also process traffic. Review device permissions and [remote access controls](remote/README.md).

Review the policies of the services you use, including [GitHub](https://docs.github.com/en/site-policy/privacy-policies/github-general-privacy-statement), [Microsoft](https://privacy.microsoft.com/en-us/privacystatement), [Apple](https://www.apple.com/legal/privacy/), [OpenAI](https://openai.com/policies/privacy-policy/) and [Anthropic](https://www.anthropic.com/legal/privacy). Signing a release does not require uploading an end user's workspace to the signing provider.

For general questions contact [@rayelzz](https://github.com/rayelzz) through the [project repository](https://github.com/rayelzz/RCode). Keep private code, credentials, logs and personal information out of public issues.

## 隐私说明

本说明适用于 RCode 桌面应用及可选的远程访问。项目可以运行在本机，也可以运行在你选择的远程主机上。

### 数据保存与管理

会话、设置、用量记录、附件、日志和设备配对信息保存在相应主机。正式版默认使用用户主目录下的 `.rcode`，DEV 版使用 `.rcode-dev`。两个版本打开同一项目时，会修改同一份项目文件。外部编程客户端可能另行保存历史记录。

你可以删除会话、撤销设备授权、关闭远程访问或移除已配置的账号。卸载后可能仍保留本地数据。如需清理，请先退出应用和后台服务，备份需要保留的内容，再删除对应版本的数据目录。其他设备和服务商保存的副本需单独处理。

### 联网行为

- **更新和模型信息**　RCode 默认向 GitHub 检查更新并可自动下载安装包。更新请求包含版本和平台，在「设置 → 更新与关于」可调整。模型目录缓存缺失或过期时，程序会向 [models.dev](https://models.dev/) 请求公开数据。这些请求不携带会话正文或项目内容。网络服务会收到 IP 地址等连接信息。
- **编程助手和集成**　编程客户端、模型、工具和定时任务会按配置与权限处理提示词、代码、文件、命令输出等上下文。程序可使用账号凭据向已配置的服务商查询模型、额度或余额。各服务商有各自的数据保留规则。
- **桌面工具**　使用或启用相应功能时，程序可能处理截图、选中文字、剪贴板内容和音频。Windows 截图取字在本机运行。翻译或解释会把待处理文字交给所选模型。系统听写、云端语音和翻译服务可能将音频或文本发送给相应服务商。
- **远程访问**　SSH 和配对浏览器按授权与工作主机交换项目数据、消息、附件和终端输入输出。主机保存配对和请求记录。自行配置的网关或代理也可能处理流量。详见[远程访问说明](remote/README.md)。

请查看上方所列服务及你自行选择的服务商的隐私政策。发布签名无需向签名服务商上传用户工作区。一般问题可通过[项目仓库](https://github.com/rayelzz/RCode)联系 [@rayelzz](https://github.com/rayelzz)，请勿在公开问题中提交私有代码、密钥、日志或个人信息。
