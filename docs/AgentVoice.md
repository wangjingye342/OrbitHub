# 智能体语音播报

点击工具台的机器人图标就能开关本机播报。机器人睁眼、绿灯亮起表示开启，闭眼、灯熄灭表示关闭。右键点击打开设置。隐藏按键或关闭播报时，之前选好的来源和内容都会保留。

在「通用 → 智能体语音播报」中点「试听」，确认能听到中文。打开「语音播报」后，示例提醒为「Codex，星环工作台，任务已完成」或「Claude，需要你确认」。对话名缺失时省略。任务明确失败时也会提醒。要在公共场所使用，可以把「播报内容」改为「仅智能体」。

Mac 可在机器人图标上纵向滚动，或拖动「播报音量」滑块。普通滚轮每格调整 5 个百分点。初始为 100%，保持原来的朗读音量。新音量从下一句起生效，调到 0% 会立即停止播报和试听。恢复音量时不会补播静音期间收到的任务。此设置保存在这台 Mac，不改变系统音量。

切换到「仅智能体」时，Mac 会停止正在念对话名的语音，并从待播任务中去掉名字。关闭「等待确认时提醒」会同时移除等待播报的确认提醒。其他完成和失败提醒继续排队。

## 先用系统通知

Windows 开启播报后，默认同时启用「检测系统通知」。保持智能体的系统通知开启，发起一个新任务并切到其他窗口。显示「已接入」说明 OrbitHub 可以检查 Windows 通知中心。它不会替你关闭通知、修改智能体的配置或播放旧提醒。

- 只识别已知的 Codex、Claude、Gemini、Antigravity 和 DSH 应用标识，以及明确的中英文完成、失败、待确认标记。普通浏览器通知、应用内铃声、进度消息和没有任务状态的回复可能无法识别。
- 显示「收到通知，未识别到任务状态」时，说明收到了对应应用的通知，但没找到可信的状态。此时可选用下文的本机任务识别或应用回调。
- 若显示「请检查系统权限」，请检查 Windows 的通知和通知访问权限。系统禁用此接口时仍可使用其他接入方式。接口说明见[微软文档](https://learn.microsoft.com/en-us/windows/apps/develop/notifications/app-notifications/notification-listener)。
- Mac 的[通知中心公开接口](https://developer.apple.com/documentation/usernotifications/unusernotificationcenter/getdeliverednotifications(completionhandler:))只返回本应用的通知。Mac 端请选下面的接入方式，无需为此开启屏幕录制或完全磁盘访问。

## 可选的本机任务识别

打开「自动识别本机任务」可补充检测 Codex 和 Antigravity 桌面版。这个开关默认关闭。它只在本机查询兼容版本的任务状态、标识、时间和可选对话名，不查询提问、回答或会话文件。开始检测时先记下当前状态，不补播以前完成的任务。

Mac 在「自动识别本机任务」下分别显示两个来源。Codex 显示「可用」、Antigravity 列出「App / IDE / CLI」中的可读来源时，表示能读取对应格式的任务记录。若只显示 App 但你正在用 IDE，不能据此判断 IDE 已接入。「未检测到」表示该来源暂时没有可读取的兼容记录。两者互不影响。「语音播报」下显示当前播放状态或上次播完的时间、应用和任务状态。「试听」使用固定示例，只检查系统语音。

- Codex 使用用户主目录下的 `.codex/thread_history_1.sqlite` 与 `.codex/state_5.sqlite`。按完成时间查找新回合，同一对话可以连续提醒。若对话记录尚未写入，短暂等候后仍能确认属于主回合的任务会省略名称，不用提问开头代替。
- Antigravity 分别检查 `.gemini` 下 `antigravity`、`antigravity-ide` 和 `antigravity-cli` 目录中的 `conversation_summaries.db`。识别主任务从运行变为完全空闲，以及两次检查之间已结束的新回合。忽略取消和子任务，合并能确定属于同一回合的记录。
- Mac 先用普通只读连接检查数据库。对于已关闭的 WAL 格式数据库，如果系统在读取表结构时报告无法打开，且没有日志和共享内存文件，才尝试单次只读快照。读取期间文件发生变化会放弃这一轮，下一轮重新检查。
- 这些本机数据格式可能随应用更新而变化。应用使用自定义数据目录或格式不匹配时，优先使用应用回调。等待确认需要系统通知或对应回调。

## 接入应用回调

已能正常提醒的应用不需要重复配置。以下仅在应用支持相应事件时可用。保持 OrbitHub 已启动，并使用本机可执行文件的绝对路径。配置时只合并新增条目，保留原有通知、命令和信任设置。

| 应用 | 命令结尾 | 可接收的事件 |
| --- | --- | --- |
| [Codex](https://developers.openai.com/codex/hooks/) | `--agent-hook codex` | `Stop`、`PermissionRequest` |
| [Gemini CLI](https://geminicli.com/docs/hooks/reference/) | `--agent-hook gemini` | `AfterAgent`、`Notification` 中的 `ToolPermission` |
| [Claude Code](https://code.claude.com/docs/en/hooks) | `--agent-hook claude` | `Stop`、`StopFailure`、`PermissionRequest` 或 `Notification` 中的 `permission_prompt` |
| [Antigravity](https://antigravity.google/docs/hooks/) | `--agent-hook antigravity` | 主对话完全空闲后的 `Stop` |
| [DSH NEXT](../integrations/dsh-next/README.md) | `--agent-event dsh` | 可选本地插件发送完成与失败事件 |

Claude Desktop 的普通聊天和 Gemini 网页版不一定提供这些代码工具的回调。DSH NEXT 有时会直接把用户提问放在通知标题里，OrbitHub 跳过这类标题。其插件默认不传标题。

以 Codex 的 `~/.codex/hooks.json` 为例，假设 Windows 主程序位于 `D:\MonitorInput\MonitorInput.exe`。路径或命令解释器不同时按实际情况修改。配置后在宿主应用中按提示核对并信任新增命令。

```json
{
  "hooks": {
    "Stop": [
      {"hooks": [{"type": "command", "command": "D:\\MonitorInput\\MonitorInput.exe --agent-hook codex"}]}
    ],
    "PermissionRequest": [
      {"hooks": [{"type": "command", "command": "D:\\MonitorInput\\MonitorInput.exe --agent-hook codex"}]}
    ]
  }
}
```

Mac 可在「接入智能体」选择来源并复制当前路径的命令。安装于「应用程序」目录时，Codex 的示例命令如下。

```sh
'/Applications/OrbitHub.app/Contents/MacOS/OrbitHub' --agent-hook codex
```

命令从标准输入接收一条 JSON 事件，返回空对象，不替用户作出审批决定。仅保留支持的事件元数据，不打开会话记录。可在命令末尾添加固定的工作区名称。没有指定时使用明确提供的对话名。不要把动态消息拼进命令行。

## 验证与停用

在 Windows PowerShell 中可用以下合成事件验证播报。第一条会发声，第二条需要打开「等待确认时提醒」。这只测试本机事件接收和语音，不会给任何智能体发送请求。

```powershell
& 'D:\MonitorInput\MonitorInput.exe' --agent-event codex complete '星环工作台'
& 'D:\MonitorInput\MonitorInput.exe' --agent-event claude attention
```

播报偏好按电脑保存。语音使用操作系统的本机合成服务。通知内容不上传、不转发给其他设备，界面不保留会话历史。Mac 的回调会使用用户私有目录中的短期事件文件，读取后删除。通过命令行直接传递的标题可能出现在进程查看工具中。

关闭「语音播报」可停止检测和播放。若曾手动安装回调或插件，可在对应应用中单独移除该条配置。
