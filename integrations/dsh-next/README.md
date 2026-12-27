# DSH NEXT 接入 OrbitHub 语音播报

适配 DSH NEXT 2.0.24-next 内置的 DeepSeek Harness 0.2.2-rc.5。使用本机 Cordis 插件处理主会话的回合结束事件。无需读取系统通知或扫描会话文件。

## 启用

1. 确认本机运行的 OrbitHub 已支持 `--agent-event`，在「通用 → 智能体语音播报 → 语音播报」开启提醒。
2. 把这个目录复制到仅自己可修改的本机位置。编辑副本的 `cordis.patch.yml`，将 `executable` 设为可信的 OrbitHub 主程序绝对路径。留空时插件不工作。路径保留单引号，Windows 反斜杠无需转义。
3. 从 DSH NEXT 的「桌面工具」打开内置终端，使用对应 Profile 的 `dsh` 命令添加本地插件。将下面的目录替换为你的副本目录，路径要指向含 `package.json` 的文件夹。
4. 在 DSH NEXT 插件页确认 `dsh-plugin-orbithub-voice` 已启用。若提示需要重启，请在当前任务结束后重启 DSH NEXT。发起一个新的普通任务验证播报。

Windows 示例

```yaml
        executable: 'D:\MonitorInput\MonitorInput.exe'
        includeTitles: false
```

```powershell
dsh plugin add "D:\LocalPlugins\dsh-next"
```

Mac 示例

```yaml
        executable: '/Applications/OrbitHub.app/Contents/MacOS/OrbitHub'
        includeTitles: false
```

```sh
dsh plugin add "$HOME/LocalPlugins/dsh-next"
```

可随时在插件页停用，或在同一 Profile 的终端运行 `dsh plugin remove dsh-plugin-orbithub-voice`。若安装器已复制包文件，修改原目录需要重新安装才能生效。

## 播报范围与隐私

- 只处理由用户或定时任务发起的主会话。正常结束发送 `complete`，执行错误或达到输出上限发送 `failed`。不会把中断、取消、子智能体或等待操作推断成完成。
- 默认不传会话标题。将 `includeTitles` 改为 `true` 后仅使用 DSH 标题服务提供的手动命名或生成标题，最多 40 个字符。缺失标题、服务不可用或标题来自提问开头时，标题留空。
- 不使用问题、回答或通知正文。生成的标题也可能包含敏感信息，且作为命令行参数可能对本机进程查看工具可见。共享环境中建议保持关闭。
- 通过独立参数调用本机可执行文件，发送来源、事件类型、可选标题和由会话 ID 与轮次派生的短标识。插件不访问网络，不保存会话内容，不修改其他智能体的设置。
- 本地验证可运行 `node --test adapter.test.mjs`。测试使用模拟事件与模拟进程，无需启动 DSH 或 OrbitHub。实际语音需用已启用插件的 DSH NEXT 和支持该命令的 OrbitHub 验证。

## 接口依据

参见 [DSH NEXT 对应版本](https://github.com/anywhere-labs/dsh-desktop/releases/tag/v2.0.24-next)、[桌面插件开发指南](https://github.com/anywhere-labs/dsh-desktop/blob/v2.0.24-next/docs/plugin-development.md)、[主会话事件处理](https://github.com/anywhere-labs/dsh-desktop/blob/v2.0.24-next/dsh-desktop-next/src/notifications.ts#L69-L106)和[内置终端说明](https://github.com/anywhere-labs/dsh-desktop/blob/v2.0.24-next/dsh-desktop-next/README.zh.md#L71)。
