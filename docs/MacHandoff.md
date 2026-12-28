# OrbitHub · Mac 真机测试与开发交接

适用于接手 Mac 端的 Codex 和维护者。[用户指南](OrbitHub.md) · [语音接入](AgentVoice.md) · [界面规范](design/OrbitHub.md) · [v3.3.6 改动](releases/v3.3.6.md)

### v3.3.6 复测重点

- Mac 和 Windows 都要验证触碰本机屏幕接缝、无目标边缘和触发保护区域时不出现提示。实际切换结果正常显示，同一触边故障避免连续提醒。
- Mac 上复查授权生效、显式重开和只读检测恢复。升级前后对照签名身份与应用路径。本版仍使用临时签名，不能据此推断系统会沿用旧授权。

### v3.3.5 复测重点

- 第 3 节按当前源码描述键鼠行为。先用模拟设备和本机回环检查 K380 只切鼠标、旧版混用和两三台电脑的提示。保留原有设置和配对，不要移除真实组员来模拟失联。真实的 Mac ↔ Windows 快速往返仍需在获准实切、两端就绪且有备用输入的条件下另测。
- 两端都要看发起切换的屏幕底部。检查实际切换结果、无目标和跨屏时静默、工具台优先和普通点击拖拽，再检查有剪贴板进度或待确认按钮时两个胶囊能否共存。

### v3.3.4 复测重点

- 顶边工具台优先，先检查当前应用的「辅助功能」。验证工具台、左右菜单、图标临时出现、空白、斜推和按键松开时移入工具台。实际回切前请确认对端和备用输入均可用。
- 确认调节播报音量时水面自然回落至水平，移出后恢复按钮。对照高刷新率屏幕和减弱动态效果。
- 复查输入监控与辅助功能各自的状态。完全磁盘访问仅记录手动确认，具体文件被拒时仍需提示。核对小电脑图标是否只标记按设备设置的项目。

### v3.3.3 复测重点

以下交接记录保留了 [v3.3.2](https://github.com/wangjingye342/OrbitHub/releases/tag/v3.3.2) 和 [v3.3.1](https://github.com/wangjingye342/OrbitHub/releases/tag/v3.3.1) 的历史基线。复测 v3.3.3 时，另请检查以下场景。

- 在机器人上纵向滚动，分别检查 0%、中间值和 100%。移出、停调和单击都应恢复图标。确认系统音量、播报开关与识别来源不受调音影响。切到「仅智能体」时，排队的完成提醒应保留并省略名字。
- Codex 匿名回调与有标识的回合同时到达时，每个独立主回合分别提醒。Antigravity 关闭数据库、重新运行、补写步骤或时间后，检查 App、IDE、CLI 的可读来源及完全空闲状态。请勿为了测试修改真实数据库或删除辅助文件。
- Unifying 上的 MX Vertical 闲置后首次检测可能需要唤醒时间。先测只读通道，分开记录 K380 和 MX Master 3 的实际连接状态。系统拒绝输入监控后，返回应用或手动复查均应恢复「重新授权」入口。
- 对照普通屏和高刷屏时，分开记录显示时钟、窗口绘制间隔、首次冷启动及收起。只测显示时钟或离屏位图不足以判断可见窗口的流畅度。检查连续反向开合、侧栏快速切页和减弱动态效果。

## 先读这一页

[语音漏播复现与检查](#4-智能体语音连续播报) · [键鼠回切与输入监控](#3-输入监控k380-和键鼠切换) · [本地测试与回退](#2-本地构建验证与恢复) · [记录模板](#8-输出可复查的结果)

**第一轮先用已安装的正式版复现。** 当前先查 Codex 侧边任务能播、主任务结束没声音和 Antigravity 没通知，然后再查 Mac 回切 Windows 及输入监控与 HID 访问不一致。语音可独立复现，无需等待键鼠和另一台电脑就绪。先记录现象，再决定改哪层。没有复现时写清条件和待补的证据，别把曾经报告的问题当作本版必现故障。

| 顺序 | 先做什么 | 如何决定下一步 |
| --- | --- | --- |
| 1 | 核对正在运行的副本、版本、系统和各客户端来源。 | 从第 1 节开始，先记录升级前后状态。 |
| 2 | 若允许外放，分开试系统试听、合成事件、Codex 主任务与侧边任务、Antigravity 短任务。 | 记录最后成功的一层。仅试听成功不能说明自动识别有效。 |
| 3 | 记录输入监控状态和「检测设备」原文。通过后，若有备用输入设备且允许切换，分别试直接快捷键和两种触边路由。 | 直接切换也失败就查设备或快捷键。只有排列模式失败才优先查几何和路由。 |
| 4 | 在外接高刷屏和内建屏上复查顶部工具台、侧栏和收回动作。 | 记录实际刷新率、缩放和减弱动态设置。分开测触发等待与动画耗时。 |
| 5 | 只对能复现的缺陷做小改动，补回归测试，最后核对双端行为和用户设置。 | 报告复现条件、改动、证据、还没测到的场景及恢复状态。 |

本次交接本身**不授权下一次发布**。后续以用户当次要求为准。默认在本地分支修复和验证，不推送、不触发远程构建、不打标签。不要因为看到了旧版发布说明就自动发布。

### 建议给 Mac 端 Codex 的第一条任务

> 阅读本仓库的 docs/MacHandoff.md、docs/OrbitHub.md 和 docs/design/OrbitHub.md。先核对当前分支、已安装副本和版本，做只读检查与独立样例测试。优先定位 Codex 侧边任务能播、主任务结束漏播和 Antigravity 无通知，再看 Mac 回切、K380 识别和高刷屏。保留现有配对、设置、登录项、键盘映射和通知配置。运行会切走键鼠、改变显示器、写真实剪贴板、发声、重置权限或替换正式版的测试前，确认用户本次已允许相应操作。能复现的缺陷在本地修好，补回归并记录结果。不要发布。

## 1. 建立可对照的基线

GitHub 项目为 [wangjingye342/OrbitHub](https://github.com/wangjingye342/OrbitHub)。旧名称 MonitorInput 仍用于部分兼容路径、偏好域和 Windows 可执行文件。不要全局替换旧名称。

全新工作区可执行以下命令。已有仓库时跳过克隆，先看本地改动。交接文档位于 `main`，可能晚于安装包标签提交。

```bash
git clone https://github.com/wangjingye342/OrbitHub.git
cd OrbitHub
git status -sb
git describe --tags --always --dirty
git rev-parse HEAD
git diff --stat v3.3.2..HEAD
python3 -B tests/release-version.py
```

需要改代码时从干净的基线建本地分支。若已在其他任务的工作树里，另建独立目录，保留原分支和未提交改动。不要直接重置工作树。精确对照发行代码可用 `git worktree add --detach ../OrbitHub-332-check v3.3.2`，此时从原仓库读取交接文档。

### 只读检查 Mac

下面默认安装在「应用程序」。若路径不同，先确认实际位置，再调整变量。只把脱敏后的结论写进报告。

```bash
sw_vers -productVersion
uname -m
xcode-select -p
xcrun swiftc --version
app=/Applications/OrbitHub.app
plist="$app/Contents/Info.plist"
for key in CFBundleIdentifier CFBundleExecutable OrbitHubReleaseVersion CFBundleVersion; do
  /usr/libexec/PlistBuddy -c "Print :$key" "$plist"
done
/usr/bin/codesign --verify --deep --strict "$app"
/usr/bin/codesign -dv --verbose=4 "$app" 2>&1 | grep -E '^(Identifier|TeamIdentifier|Signature)='
/usr/bin/pgrep -x OrbitHub | while read -r pid; do
  /bin/ps -p "$pid" -o pid=,comm=
done
```

- 核对正在运行的进程路径、访达中当前副本、设置的版本号三者一致。上面检查应用包的命令不会证明进程一定来自它。没有进程时也不会自动启动。
- 官方 Mac 包面向 Apple Silicon、macOS 12 及以上。可执行文件名为 `OrbitHub`，Bundle ID 为 `cn.monitorinput.switcher`。本版临时签名，未公证。验签通过不能证明输入监控权限已授予。刚更新、移动应用或有多份副本时，先记录差异。
- 先记录「通用 → 开机自动启动」、语音两个开关、当前连接和键鼠型号/通道。避免整份导出偏好，里面可能有密钥。不要把设备名、IP、序列号、对话名、通知正文、配对码或原始日志提交到仓库。
- 两台电脑的设备身份、输入源编号、鼠标通道、键盘通道是四种独立信息。下面的 A、B 是示例。先在系统「显示器」记录每台电脑内部的屏幕相对位置，再记 OrbitHub 内各整组屏幕之间的相对位置。

### 本版与前一版的边界

- v3.3.1 已调整同一对话多轮识别、语音队列、共用接收器误判、非目标鼠标静默、设备数量变化时保留排列、快速复制和设置侧栏动效。详见 [v3.3.1 说明](releases/v3.3.1.md)。
- v3.3.2 处理 Codex 显式根路径和 Antigravity 状态写入中断，并在 Mac 列出各可读来源。详见第 4 节。发行代码为 [`1aa4d28`](https://github.com/wangjingye342/OrbitHub/commit/1aa4d28b78177a24f354dc3bac407e4bce7177b3)。
- v3.3.2 修复首次申请被拒后手动复查仍不显示「重新授权」的问题。只恢复入口，实际重置仍要单独确认。开发预览改用构建包版本、隔离旧的端口配置，并增加从 3.3.1 升级的回归。
- [双端构建与测试](https://github.com/wangjingye342/OrbitHub/actions/runs/52118320952)已通过。Mac 测试在 Intel Mac 上运行，包含模拟 HID、合成任务、临时目录升级和 AppKit 渲染。发行应用编译为 arm64，已核对安装包架构。另一次 [Apple Silicon 原生测试](https://github.com/wangjingye342/OrbitHub/actions/runs/52118533990) 排队后未获得构建机，没有执行测试步骤。请优先在用户的 Apple Silicon Mac 验证实际进程，真机 TCC、键鼠重新连接、DDC/CI、真实语音和高刷屏帧时间仍待核对。
- [发布后在线升级验证](https://github.com/wangjingye342/OrbitHub/actions/runs/52120120585)已通过，两端均验证了公开下载、两条通道和历史版本升级。安装包和升级包的校验值见 [SHA256SUMS.txt](https://github.com/wangjingye342/OrbitHub/releases/download/v3.3.2/SHA256SUMS.txt)。

## 2. 本地构建、验证与恢复

### 先跑独立测试

在仓库根目录、已登录的 Mac 图形桌面执行。先确认 Xcode 命令行工具可用。下列命令不要求启动第二份正式应用。

```bash
python3 -B tests/agent-events.py
(
  unset ORBITHUB_SIGNING_TEAM ORBITHUB_SIGNING_IDENTITY ORBITHUB_SIGNING_KEYCHAIN
  unset ORBITHUB_SIGNING_P12_BASE64 ORBITHUB_SIGNING_P12_PASSWORD
  /bin/bash macos/preview.command --no-open
)
```

第一条使用临时 SQLite 样例，不读真实会话。第二步仅在子进程内排除正式签名变量，在临时目录编译，验证签名，运行布局、键鼠模拟、暂存区回环和 AppKit 预览测试，在 `build/OrbitHub-XXXXXX/` 下输出 `OrbitHub.app` 与 `Previews/`。会短暂显示样例窗口。`--no-open` 只跳过自动打开访达。不要直接运行 `tests/preview.swift`，它和 `tests/mac-hub.swift` 需要由脚本拼入预览入口。

**生成应用与启动应用有不同影响。** 预览脚本不替换或启动正式应用。生成的 `.app` 是真实应用，运行后会用同一偏好和共享目录，可能广播、同步和更新已开启的登录项。预览进程使用样例权限和设备，不应据此认定真机已授权。

### 按改动范围补测

以下命令在同一子 shell 中执行，临时目录只保存测试产物。剪贴板测试用独立命名的粘贴板，网络测试使用回环，更新测试用模拟传输。缺少任一工具或断言失败时先定位失败行。

```bash
(
  set -eu
  t=$(mktemp -d)
  trap 'rm -rf "$t"' EXIT
  xcrun swiftc -import-objc-header shared/clip_png.h \
    macos/Sources/ClipboardItems.swift macos/Sources/ImageClipboard.swift \
    tests/mac-clipboard.swift -framework Cocoa -framework ImageIO -lz -o "$t/mac-clip"
  "$t/mac-clip"
  xcrun clang -O2 -dynamiclib tests/clipboard.c shared/wire.c \
    shared/monocypher/monocypher.c -o "$t/clip.dylib"
  python3 -B tests/clipboard.py "$t/clip.dylib"
  xcrun swiftc macos/Sources/DisplayMemory.swift tests/display-memory.swift -o "$t/memory"
  "$t/memory"
  xcrun swiftc macos/Sources/Update.swift tests/mac-update.swift -o "$t/update"
  "$t/update"
  /bin/bash tests/mac-signing.sh
)
```

只改原生界面可先跑预览。改共享设置或路由时还应跑第 7 节的多端测试。完整命令和链接参数以 [构建工作流](../.github/workflows/build.yml) 为准。

### 真机开发版与回退

1. 先用安装版做对照，记录是否开启登录启动。仅在确实要测原生能力时才切换副本。确认没有文件正在传输，保留原 DMG 或已验证的安装包和原安装路径。
2. 单独运行 `/bin/bash macos/build.sh` 会**重建工作树里的** `macos/OrbitHub.app`，默认 arm64。一般优先用预览脚本的独立产物。不要从已挂载的 DMG 或随机转移路径做权限排查。
3. 真机切换前正常退出 OrbitHub，核对没有旧进程。保留可用的内建键盘、触控板和手动改通道方法。只开一个明确路径的副本，记录其版本和签名。开发版能否访问系统资源需要单独确认。
4. `main.swift` 的 `Autostart.repair()` 可能让已启用的登录项指向可写的开发副本。若存在 `~/Library/LaunchAgents/cn.monitorinput.switcher.plist`，仅在本地核对 `ProgramArguments` 的第一项，不输出其余参数。测试后退出开发版，重开原安装路径的正式版，确认登录路径已恢复再处理临时产物。若仍指向开发副本，先保留该副本并按测试前的状态恢复登录项路径。
5. 若需回到上一版，使用保留的正式包恢复同一路径并复核偏好和权限。应用内升级的启动失败回滚不覆盖启动后才发生的故障，也不会恢复已同步到其他设备的设置。不要清空偏好、删除暂存区、停用系统安全机制或批量重置 TCC。

## 3. 输入监控、K380 和键鼠切换

**要定位的现象**　Windows → Mac 可以成功，但 Mac → Windows 可能无响应。K380 可以打字，应用却找不到它，或提示键鼠访问受限。打字成功、普通按键监听可用、HID++ 能读通道这三件事要分别验证。

### 3.1 先看权限，不急于重置

打开「左侧星环 → 通用 → 权限检查」。代码入口为 [Permissions.swift](../macos/Sources/Permissions.swift) 的 `inputAccess`、`InputAccess.state` 和 `GuidePanel.refresh`。前者同时调用 `IOHIDCheckAccess` 与 `CGPreflightListenEventAccess`。

| 界面状态 | 应用观察到的结果 | 下一步 |
| --- | --- | --- |
| 已允许 | HID 输入监控授权和按键监听检查均通过 | 若仍失败，直接查指定设备的接口和通道。 |
| 待复查（3.3.3 显示「已授权」） | HID 授权已通过，普通键监听暂不可用 | 离开密码框，复查。分开试不依赖普通键的路径。 |
| 部分可用（3.3.3 显示「监听可用」或「访问受限」） | 按键监听检查通过，HID 授权仍可能未决定或已拒绝 | 用「检测设备」另外核实键鼠通道。 |
| 访问受限 | 当前副本收到拒绝，按键监听也未就绪 | 核对应用路径、签名与系统列表，返回应用后复查。 |
| 未确认 | 系统暂未给出明确授权结果，监听也未就绪 | 通过应用的「打开设置」申请，再回来复查。 |

**v3.3.6 权限回归**　用两版经过校验的正式包比较 `codesign -dr -` 的结果。临时签名的要求随构建变化，重复重启无法恢复旧身份。正式签名连续性可先跑 `python3 -B tests/mac-update-identity.py` 离线测试。已有授权、等待只读复测或重复启动时，检查不会无故弹页。权限页打开后观察两分钟内的自动复查，关闭后停止轮询。

用预览模拟首次未决定 → 请求 → 拒绝 → 手动重新检查。在已安装的副本上，手动复查后系统仍明确拒绝且上次重置未失败时，应显示「重新授权」，而且不会因复查而自动重置。真实电脑上不要为了重现而撤销已经有效的授权。「重启复查」会退出并重开应用。「重新授权 → 重置并重开」只针对当前账号下同一应用标识的输入监控记录，会影响同标识的其他副本，须由用户确认。没有必要为键鼠或语音统一开启完全磁盘访问。

### 3.2 检测与切换分开

先只在「键鼠切换」选中实际鼠标和键盘，核对本机与目标的各自通道，再点「检测设备」。如果要改变共享设置，先记下原值和其他端影响。两款鼠标分别测，最好每次只让一款参与移动。切换前确认两台电脑都已在对应硬件通道配对。

| 实测项目 | A 本机 | B 对端 | C 可选 |
| --- | --- | --- | --- |
| 设备角色与在线状态 | 待填 | 待填 | 待填 |
| MX Vertical 连接方式 / 通道 | 待填 | 待填 | 待填 |
| MX Master 3 连接方式 / 通道 | 待填 | 待填 | 待填 |
| K380 连接方式 / 通道 | 待填 | 待填 | 待填 |
| 内建与外接屏相对位置、缩放、刷新率 | 待填 | 待填 | 待填 |

通道按硬件上的 1、2、3 记。鼠标和键盘可分别指定，不能从鼠标通道推断键盘通道。成功显示「鼠标 n · 键盘 m 已就绪」表示当前检测结果，尚未证明另一台可以接收。若只有一件设备成功，保留另一件的具体错误文字。

- [Handoff.swift](../macos/Sources/Handoff.swift) 中 `HubHandoff.probe()` 调 `run(test:true)`，通过 `mi_desk_probe_route` 选择路由，只读探测 `MI_HANDOFF_PROBE`。真实切换时，K380 用 `MI_HANDOFF_SEND_WITH_FALLBACK`，MX Keys 用 `MI_HANDOFF_SEND`。两者都经 [shared/handoff.c](../shared/handoff.c) 和 [macos/handoff_hid.c](../macos/handoff_hid.c)。
- `HandoffProbeRetry` 只在手动检测返回 8 且 HID 授权未通过时登记。已获授权但接口受限、单纯切换失败均不登记。在五分钟内获授权且所选型号、通道和目标未变化时，允许只读复测一次。检查 `restorePendingProbe`、`refreshInputAccess`、`probeFinished`。绝不重放旧的切换命令。
- macOS 能发现键盘而控制接口不可用时，看 `mi_handoff_scan`、`probe`、`mi_handoff_receiver`、`mi_handoff_finish`。K380 蓝牙路径要分清系统枚举、打开接口、发送读请求和返回匹配报告。记录是否有其他外设管理软件运行，不自动结束它们。
- v3.3.5 会同时检测独立的蓝牙键盘和接收器。每次都重新核对型号、功能和当前通道。同一接收器上的探测仍按顺序执行。接收器本地配对表的回复等待预算为 16 毫秒，超时后逐槽核验。不要把该时限用于外设唤醒或实际切换。Windows 的双报告和回退测试在 [handoff-windows-io.cpp](../tests/handoff-windows-io.cpp)。
- 测速时分别记录首次触边、开始探测、满足停留、完成预检和对端实际连上。100、180、300、500 毫秒四档自动触边分别从第 32、32、60、260 毫秒起允许提前探测。计时重叠，不能直接相加。只有原手势达到设定时长并通过最终复核才允许发出指令。模拟回归应覆盖提前离开、换鼠标、修改通道、菜单栏激活变化及已取消的手势再次到达。
- 可在本机查看最近五分钟的协议结果。命令只过滤 OrbitHub 指定诊断行。对外只保留数字结果和计数，勿上传整份系统日志。

```bash
/usr/bin/log show --last 5m --style compact \
  --predicate 'process == "OrbitHub" AND eventMessage CONTAINS "OrbitHub handoff result="'
```

[错误码定义](../shared/handoff.h) 以当前源码为准。成功、被静默过滤或尚未进入设备扫描都可能没有这行日志。不能用日志为空推断硬件正常或手势未触发。

| result | 定位方向 |
| --- | --- |
| 0 | 本次调用成功。发送成功后仍需在对端确认鼠标移动和键盘输入。 |
| 1 / 2 / 3 | 缺鼠标 / 缺键盘 / 两者均缺。核对型号、通道、连接方式、设备是否唤醒。 |
| 4 / 5 | 当前通道不符 / 存在同型号重复设备。先对照「检测设备」读出的实际值。 |
| 6 / 7 | 失败 / 部分成功。先手动找回键鼠，避免盲目重试。 |
| 8 / 9 | 设备访问受限 / 不支持的型号或配置。先排查授权和接口。 |
| 10 | 其他鼠标。触边时保持安静，保留上次手动检测结果。 |
| 11 / 12 / 13 / 14 | 键盘被占用 / 未找到控制接口 / 未回复 / 写入报告失败。不要统一归因为输入监控。 |
| 15 | 触边手势在设备预检期间失效，已取消。两台外设均未收到切换指令。 |
| 16 | 仅发送了鼠标切换指令。检查目标通道和 K380 提示，手动检测不应返回此码。 |

`found` 位掩码中鼠标为 1，键盘为 2，两者为 3。结合 `direct`、`receivers`、`paired`、`fallback`、`timeouts`、`io` 和耗时看原因。应用通过 HID++ 指令切换外设的硬件通道，不通过网络转发按键内容。双设备发送顺序为键盘、鼠标，因此要准备手动恢复。

**K380 快速回切**　模拟鼠标已到 B、键盘仍在 A，马上从 B 切回 A。B 上的「检测设备」仍应报告键盘缺失。真实发送路径在首次写入前判断，只有所选鼠标通过型号和通道检查、K380 缺失或暂时无响应且没有明确阻止原因时，才允许单发鼠标。设备被占用、访问受限、接口不兼容、重复设备或通道不符时应停止。已向键盘发出切换指令后，失败也不能改走仅鼠标路径或重发。

**状态核对**　[desk.cpp](../shared/desk.cpp) 的 `mi_desk_k380_watch` 在受信共享配置选用 K380、已有其他成员且本机启用切换时，在后台约每秒检查一次设备元数据。检测或切换时暂停，恢复后先等 500 毫秒。状态只保存在内存中。结果为 16 时才用 `mi_desk_k380_location` 读取最近报告，既不等待对端，也不据此决定是否写入 HID。

- [desk-model.cpp](../tests/desk-model.cpp) 覆盖两三台电脑。目标报告已连接时应显示「目标端已检测到 K380」。只有第三台报告已连接时显示「其他电脑检测到 K380」。所有已加入的对端都明确报告未检测到才显示「K380 未连接」，空槽不参与判断。只接受同组成员的直接报告，满 6 秒失效。没有确切位置且报告不全、已过期或互相冲突时显示「K380 位置未知」。
- [desk-api.cpp](../tests/desk-api.cpp) 检查采样时机和中途停用。[desk-sync.cpp](../tests/desk-sync.cpp) 用本机回环复测新旧端同时在线。仅支持新扩展的对端收到加密设置快照里的 `K1` 行。v3.3.4 仍收 `D1` 与 `P2`，更早的单行读取端只收 `D1`。旧端没有报告时仍能正常交换原有设置。

### 3.3 区分三种触发机制

每次只改变一个变量。保留当前共享设置的记录，测完恢复。若快捷键会导致鼠标离开本机，先确保能通过触控板或物理按键恢复。

1. **直接快捷键**。先确认总开关、快捷键已注册、没有冲突或录制中。按下再松开。共享模式下直接快捷键优先在在线成员中循环，三台时要看实际目标。记录笔记本内键和外接 K380 的差别，核对「兼容互换键位」。不要擅自改系统的 Control / Command 映射。
2. **指定方向的自动触边**。暂时关闭按排列路由，选「上边缘」和正确的「触边屏幕」。从屏内至少 16 个逻辑点的位置靠近最上方外屏，避开四角 30 点和工具台悬停区，进入最外约 1 点，按设置停留。默认 180 毫秒。停在边缘不动再开启设置，不等价于一次从内侧进入。
3. **按键触边**。核对实际按键、修饰键和输入监控。保持按键移动到有效外沿，达到 45 毫秒的停留阈值后，在 1.2 秒内原地松开。中途换鼠标、额外击键、移出有效区域会取消。
4. **按排列切换**。保持至少一种触边模式开启。Mac 内建屏下、外屏上时，要从上方外屏的顶边去 Windows，需在 OrbitHub 内将 Windows 整组屏幕放在 Mac 组上方，并保证横向有重叠。从重叠区进入。Mac 系统的屏幕相对位置与 OrbitHub 的跨设备位置是两层坐标。
5. **非目标鼠标**。来源可识别时，用另一只鼠标从屏内推到已启用的边缘并停稳。预期不弹提示，通道和上次检测结果保持不变。缺少输入监控或有效来源时可能回退到单鼠标判断。共用接收器时，两个在线设备可能难以区分。对照另一只在线、已切走和关机的情况。设备超时不等于明确离线。
6. **多屏负例**。两块本机屏幕的接缝不应触发。验证未选屏、镜像、拔插后重排、外接屏非整数缩放。两台 → 三台 → 两台的测试优先使用模拟配置，不能移除真实组员来制造空槽。

**底部胶囊（v3.3.6）**　对照 [共享文案与触边判定](../shared/handoff_feedback.h)、[Mac 提示](../macos/Sources/ClipboardHUD.swift) 和 [Windows 提示](../windows/cliphud.cpp)。屏幕接缝、未选屏、方向上没有目标等情况，各从屏内推到边缘并停稳，检查多次往返均不弹提示，也不覆盖上次检测结果。通道不符、授权失败等相同故障在 30 秒内只弹一次，不阻止重试。成功、仅鼠标和部分切换的结果每次都提示。停在边缘才启动、操作工具台、普通按下鼠标或拖拽时不应弹出切换提示。切换结果与剪贴板提示分开显示，不应互相覆盖、抢焦点或遮住确认按钮。手动检测只在设置里更新结果。

**顶边避让**　工具台的悬停区由 `DesktopHub.hoverTarget` 统一判定，覆盖最外一线。工具台外的顶边需要当前 OrbitHub 副本拥有「辅助功能」权限。用 `HandoffMenuSpot` 在对应屏幕的菜单栏中线做[辅助功能命中测试](https://developer.apple.com/documentation/applicationservices/1462077-axuielementcopyelementatposition)，检查落点及左右各 10 点。菜单、状态图标、返回其他屏幕的菜单栏、权限不足或查询超时都应拦截。核对左右菜单、空白、工具台、图标动态增减、松开按键、轻点和拖动。被拦截后回到屏内至少 16 点再试。设备预检完成、首次切换指令发出前再核对一次，避免唤醒等待期间误切。

快捷键可用而自动触边失效时，先核对按键时间判定。两种事件的计时器可能共用起点，先查松开再查按下，避免把两次查询的耗时判成一直按住。只读预检可将当前鼠标来源传给 `mi_handoff_route_from` 并指定 `MI_HANDOFF_PROBE`，不发送切换。

若直接快捷键可用而触边失效，顺着 `Hub.swift → configureTriggers`、`Handoff.swift → check / HandoffGate.eligibleFrame / desktopPoint / sample`、`shared/desk.cpp → mi_desk_route`、`shared/desk_model.hpp → adjacent / route` 往下查。AppKit 的 Y 轴向上，传给共享模型时转换为向下的逻辑坐标。手动方向看整个桌面的最外沿，排列模式按指针所在的投影范围检查遮挡。工具台触发屏幕和键鼠触边屏幕是两套选择。菜单、模态窗口、录制按键、正在输入、拖动和切换冷却都可能阻止触发。

## 4. 智能体语音连续播报

起点是「通用 → 智能体语音播报」。记录总开关、自动识别、是否隐藏对话名和等待确认提醒。Mac 上自动识别仅覆盖已兼容的本机来源。应用回调走另一条输入路径。不要将 Windows 通知中心的排查方法套到 Mac。

### 这次优先复现的两种漏播

**Codex 主任务和侧边任务。** 保持应用打开和自动识别开启，等 Codex 显示「可用」。在测试会话 A 启动长一点的任务。另开一条用户发起的侧边任务 B，让 B 先结束，A 后结束。两次间隔先留 10 秒，再测同一秒结束和 A 继续追问。记录 A、B 完成的先后、OrbitHub 上次播报是否更新、有没有听到每一句。再单测内部生成的子任务，子任务不应额外播。要区分用户独立开的第二条对话和代理派生的工作线程。

- v3.3.2 之前会排除所有非空的 `agent_path`，路径为 `/root` 的主线程也可能被排除。用临时库复现了「B 播、A 不播」。本版允许空路径与精确的 `/root`。嵌套路径、子任务来源、明确的父子边、归档和不匹配的根回合仍会过滤。先不要假定用户的真实线程一定写入了这个路径。
- 若 B 已播、A 未播，核对 A 是否确实完成，主线程是否还在等待工具或继续运行，完成时间是否在读取窗口内，是否缺少最终标记，是否在 A 结束前开关过自动识别。两个独立回合即使没有标题也应该各播一次。不要把去重规则改成每个对话只播一次。

**Antigravity 完全无通知。** 先看正在使用的客户端。Mac 现在会列出能读到的 App、IDE、CLI。只显示 App 时，IDE 并没有通过读取检查。即使显示了正确来源，也可能是一个不再更新的旧库。对正在使用的同一个客户端，分别在任务开始前、运行时、完全结束后记录来源和播报状态。等来源可读后再发第二轮，排除首次读取静默的影响。

- v3.3.2 会保留此前已读到有效回合标记的运行状态，防止长任务在标记暂时缺失后漏报。首次读取就没有步骤和输入时间的记录仍会跳过。补充了微秒和纳秒数值时间戳支持。原先只支持秒和毫秒。两项都用合成数据检查过。实际版本是否采用这些写入方式待确认。
- 如果来源一直没有出现，先查本机路径、表结构和访问情况。如果来源可读却从未更新，优先检查实际使用的客户端及配置目录。如果确认有写入但没有完全空闲的根会话，先看后台任务、取消、父会话和时间字段。不要把普通空闲或一次打开窗口当作完成。

### 在 Mac 本地做不含对话内容的检查

交接所附的 [诊断脚本](../tools/mac-agent-check.py) 和 [离线测试](../tests/mac-agent-check.py) 位于 `main`。它们仅供开发排查，使用已安装的正式版不依赖脚本。先在仓库根目录运行合成数据自测，再在已获准的 Mac 上运行第二条命令检查文件状态和表结构。

```bash
python3 -B tests/mac-agent-check.py
python3 -B tools/mac-agent-check.py
```

如需验证上述两种漏播，在用户同意查看匿名任务状态后，可在复现前后各运行一次 `python3 -B tools/mac-agent-check.py --recent 5`。这会对近 5 分钟的任务做本地 SQL 计数，参数允许 1 至 15 分钟。表间匹配仅用于统计，不输出标识、路径、对话名、提问或回答。不使用真实任务内容编写测试。

| 结果 | 解释 |
| --- | --- |
| 未找到、链接已跳过、结构不兼容 | 只说明固定位置的检查结果。先查版本和实际存放位置，不能据此要求开启完全磁盘访问。 |
| 显式根路径、根回合不同、有父线程、缺少最终标记 | 比较相邻两次汇总，判断是哪类候选记录增加。计数可能重叠，不能直接相减推断播报次数。 |
| 主会话仍忙、完全空闲、无轮次信息 | 结合上次用户输入和本轮状态变化判断。现有空闲记录的数量不等于刚完成的任务数。 |
| 存在 WAL、超出扫描预算、快照不可读 | 工具只读主库快照，尚未写回主库的更新可能不可见。无结果不能证明没有事件。不要删除 WAL、强制合并、停用安全机制或直接上传数据库。 |

工具与 OrbitHub 运行在不同进程，权限和观察时间也可能不同。若还不能确定原因，建议在本地开发分支只为各过滤分支添加计数，按「来源读取 → 候选识别 → 去重 → 入队 → 开始 → 完成」逐步定位。计数保留在内存，复测后移除，不把对话、标识或文件路径写入日志。

### 从语音输出向上游排查

| 层次 | 怎么测 | 通过的证据 |
| --- | --- | --- |
| 系统语音 | 在允许外放的环境连续点两次「试听」，等第一句播完 | 两次都能听到。若失败先检查本机中文朗读声音和输出设备。 |
| 显式事件 | 正式应用正在运行且总开关打开时，用下方示例模拟完成 | 同 ID 重发只播一次，新 ID 再播。 |
| 应用回调 | 发送合成 Antigravity Stop，依次用未空闲、已空闲两个事件 | 未空闲不播，已空闲后播一次。 |
| 自动识别 | 打开后等 Codex「可用」再发新任务。同一 Codex 对话连续完成三轮，再新开对话一轮 | 每轮完成时间对应一次提醒。没有可用名称时只报应用和状态。 |
| Antigravity | 分别记 App、IDE 或 CLI。试一个极短任务、一次长任务、一次取消 | 短任务不漏，长任务真正空闲后播一次，取消和子任务保持安静。 |

以下命令会请求**真实播报**，不改任何智能体配置。使用已核对的应用路径和固定无隐私示例。若不适宜发声，先只做第 2 节的离线测试。

```bash
bin=/Applications/OrbitHub.app/Contents/MacOS/OrbitHub
turn=$(uuidgen)
"$bin" --agent-event codex complete OrbitHub "$turn"
"$bin" --agent-event codex complete OrbitHub "$turn"
"$bin" --agent-event codex complete OrbitHub "$(uuidgen)"
```

对同一个会话，先送一个仍在后台运行的事件，再送已空闲事件。每次测试使用新的会话标识以免被上一次去重。

```bash
bin=/Applications/OrbitHub.app/Contents/MacOS/OrbitHub
session=$(uuidgen)
for idle in false true; do
  printf '{"hookEventName":"Stop","conversationId":"%s","lastUserInputStepIndex":8,"fullyIdle":%s,"error":"","terminationReason":"NO_TOOL_CALL"}\n' \
    "$session" "$idle" | "$bin" --agent-hook antigravity
done
```

`--agent-hook` 返回 `{}` 是中性响应，被过滤的事件也会返回它。关闭播报时显式事件也可能退出 0。看「正在播报」和完成时间，结合实际听感判断。命令测试不会验证自动识别。

### 代码与时间边界

1. [AgentVoice.swift](../macos/Sources/AgentVoice.swift) 的 `AgentVoiceCommand.run`、`AgentVoiceEvent.hook`、`AgentVoiceInbox` 负责命令输入。接收目录是 `~/Library/Application Support/OrbitHub/AgentEvents`。只查目录状态，不打开真实事件文件。主程序未运行时不应自动启动或补播。
2. 自动检测由 `AgentVoiceWorker.check` 调 [shared/agent_events.cpp](../shared/agent_events.cpp) 的 `oh_agents_poll`。约每秒一次，每轮最多取 12 个数据库事件，其余排队。首次成功读取先建立基线。「可用」只表示兼容来源可以读取，不表示本轮已经完成。来源持续三次读取失败才撤下已显示的可用状态。
3. `Watch::codex` 使用当前用户主目录下的 `.codex/thread_history_1.sqlite` 和 `.codex/state_5.sqlite`，按 `thread_turns` 的完成时间筛选最近约 90 秒，状态为 completed 或 failed。以回合 ID 去重。缺少对应 `threads` 行时，约等 3 秒，仅在能判断是主回合时无标题提醒。不会取首条提问作为标题。不要把「找不到一行」和「整个数据库缺失」混为一谈。
4. `Watch::gravitySource` 分别检查 `.gemini/antigravity`、`.gemini/antigravity-ide`、`.gemini/antigravity-cli` 下的 `conversation_summaries.db`。检查用户输入时间、步骤、运行状态、完全空闲、取消、父会话和镜像来源。当前每库最多看 96 条近期摘要。重点对照「上一步还显示空闲但输入时间已变」「运行结束与时间戳分开写入」。
5. `AgentVoiceRecent.accept`、`AgentSpeechQueue`、`AgentVoice.playNext` 和 `released` 是两条输入路径汇合处。强 ID 保留 120 秒。会话弱 ID 只短时匹配。等待队列上限 64，超过 120 秒的旧任务不继续播。启动超时约 10 秒，开始朗读后超时约 60 秒。只记录匿名计数和阶段时间，不打印播报文本。

若桌面客户端升级后不稳定，先确认版本、数据根目录和必要列是否变化。当前 Mac 扫描用 `NSHomeDirectory()`，启动环境中设置自定义 `CODEX_HOME` 不会自动让它跟随。需要读取本机元数据时，只查已获授权的来源，使用只读连接和表结构，先在临时库重建兼容性用例。不要扫描其他账户、解析对话、读取凭据或自动修改 hooks。只用测试数据验证时无需访问真实数据库。

## 5. 顶部工具台和高刷屏

[设计规范](design/OrbitHub.md) 以图标单元等宽、单行紧凑、星环入口、模块间距、接口主体对齐和每键一条状态灯为准。触发范围与收回速度是不同参数。

- 在系统显示器设置查看当前输出的实际刷新率和缩放。记录是否接电、是否开启减弱动态效果。分别在内建刘海屏和外接高刷屏，比较首次悬停、连续进出、快捷键、滚动、拖文件和快速反向收回。检查是否只有首次展开慢，还是每一帧都抖。
- [Hub.swift](../macos/Sources/Hub.swift) 的 `configureTriggers`、`checkTrigger`、`show(on:hover:)`、`reveal`、`HubFrameClock`、`HubMotion` 分别涉及选屏、进入判定、面板准备、动画和帧时间。当前悬停判定约 65 毫秒、离开等待 100 毫秒、展开约 245 毫秒、关闭动画约 165 毫秒。不要将 100 毫秒理解为全部收回过程。
- 160 Hz 的理论帧间隔约 6.25 毫秒。按实际屏幕刷新节奏测回调间隔与首帧耗时。区分主线程卡顿、跨屏时钟未跟随、图标解码、布局重算和动画曲线。需要采样时只记录时间与计数，调试结束移除高频日志。
- [Glass.swift](../macos/Sources/Glass.swift) 的 `SettingsTabs.selectionPosition` 与 `marker(at:)` 控制选中背景和键盘焦点框。用鼠标、方向键、连续反向点击各测一次。两者应同帧，减弱动态时直接到位。保留键盘焦点的可见性。
- 在预览目录对照 `mac-general-settings-dark.png`、`mac-permissions-inactive.png`、`mac-handoff-detection.png`、`mac-desk-layout.png` 和 `mac-hub-voice-on.png`。按实际显示尺寸复查长中文、暗色对比、图标基线、罗马数字角标、状态灯和窄屏溢出。可用时按 Taste Skill 复审，不要用截图推断帧率。

## 6. 显示器、HDR 与桌面恢复

显示器切输入源、桌面镜像、键鼠切通道是三项不同操作。共享屏可以同时接着两台主机，线缆存在并不保证任一端都能写 DDC/CI。

1. 先确认共享屏对应的显示器、两端本机端口、面板 OSD 实际输入源、局域网对端和 DDC/CI 开关。保持另一块非共享屏不变，记录切换前后其桌面模式。Mac 内建屏加一块外接屏，与同时连接两块外接屏是不同情况。当前共享切换在 Mac 遇到多台外接屏且无法可靠匹配时会暂停。
2. [main.swift](../macos/Sources/main.swift) 的 `DisplayScanner.scan`、`AppDelegate.scanDisplays`、`refreshCurrentInput`、`switchDisplay` 和 `DDCDisplay.switchInput` 负责真实显示器、当前读取、目标路由和写入回读。确认本机读到的源、缓存的源与对端声明是否冲突。不能只凭「对端在线」就把请求发给它。
3. 本机不可达且请求切回本机时，核对共享屏身份、本机端口、对端活动状态和对端端口，再跟踪 `Link.requestSwitch` → `applyRemoteSwitch`。收到的远程命令不应再转发。用 OSD 实际源和画面确认，切走后读不到 DDC 回执并不等于失败。
4. 检查 [DisplayMemory.swift](../macos/Sources/DisplayMemory.swift)、`DisplayMirror` 和 [HDR.m](../macos/Sources/HDR.m)。记录每台设备主动使用时最后选择的镜像/扩展和 HDR。切走时自动收拢不能覆盖切回偏好。分别覆盖先开 Mac、先开 Windows、对端稍后上线和睡眠恢复。屏幕不支持某一 HDR 模式时不能强制判成功。

## 7. 设置同步、局域网、剪贴板和暂存区

### 先分清三种共享范围

| 功能 | 使用范围 | 默认联机端口 |
| --- | --- | --- |
| 共享显示器与剪贴板内容 | 同一显示器联动配对的两台电脑。可在多个平台组合间测试。 | 发现和显示器指令 UDP 47823，剪贴板 TCP 47823 |
| 暂存区 | 本机、配对空间或邀请加入的可信组。选中的空间决定文件去向。 | UDP / TCP 47824 |
| 设置 | 仅本机，或创建/加入同一个共享配置。共享项和设备专属项分开。 | UDP / TCP 47825 |

端口表是默认值。若使用自定义端口，按两端实际配置核对。同一共享配置中，其他端能修改开关，不表示其他端一定成为剪贴板内容接收者。首次连接仅在可信局域网测试。不要开放公网端口，不要自动关闭防火墙或删除配对。

**排查设置回弹**　先记录当前角色、`mi_desk_self()`、目标槽位、是否真实成员及在线状态。配置创建者和加入者都可修改共享项，屏幕位置占位框不能当成已加入设备。改一个非敏感选项，观察另一端显示，再反向改回。仅用独立测试配置检查离线并发、两台和三台切换。对设备专属项验证「选中 B → 改 B → A 不变 → B 确认 → 重启仍在」。登录启动、系统授权、语音偏好等仍属本机。

代码入口为 [Hub.swift](../macos/Sources/Hub.swift) 的 `syncDesk`、`requestDeskSync`、`HubShelf.update`，以及 [desk.h](../shared/desk.h)、[desk.cpp](../shared/desk.cpp) 和 [desk_model.hpp](../shared/desk_model.hpp)。分开判断 UI 是否写入正确字段、共享模型是否合并、接收端是否应用、本机快照是否又把旧值写回。多端默认使用模拟设备回环。

```bash
(
  set -eu
  t=$(mktemp -d)
  trap 'rm -rf "$t"' EXIT
  xcrun clang -O2 -c shared/monocypher/monocypher.c -o "$t/mono.o"
  for unit in desk shelf_store shelf_sync; do
    xcrun clang++ -std=c++17 -O2 -DMI_SHELF_TEST -c "shared/$unit.cpp" -o "$t/$unit.o"
  done
  for suite in desk-sync desk-model desk-api desk-labels desk-devices; do
    xcrun clang++ -std=c++17 -O2 -DMI_SHELF_TEST "tests/$suite.cpp" \
      "$t/desk.o" "$t/shelf_store.o" "$t/shelf_sync.o" "$t/mono.o" -o "$t/$suite"
    "$t/$suite"
  done
)
```

### 剪贴板测试矩阵

使用新建的无隐私样例，双向分别记录源应用、目标应用、开关、复制时间、两端状态、能否粘贴。测试真实剪贴板会覆盖用户当前内容，先确认可以执行。只粘贴到空白草稿，不能实际发给联系人。

| 样例 | 验收重点 |
| --- | --- |
| 短文本、中英文和换行 | 同步开关、回传抑制、其他输入法是否再次覆盖。 |
| 系统截图、小 PNG、微信中复制图片 | 先在通用目标应用确认图片，再在微信草稿验证。观察是否被误识别为缓存文件。 |
| 访达同时复制两个普通文本文件 | 在对端文件夹粘贴，核对两个文件、文件名和内容。不要只测复制文件中的文字。 |
| 微信附件与访达中同一份已下载的附件 | 区分聊天应用的私有引用、文件 URL、权限和云端未落盘。不要假设所有文件都要求完全磁盘访问。 |
| 两次快速复制、先大后小 | 旧请求卡在网络等待时，新内容应优先。接收端已有更新的本地复制时，不能用旧请求覆盖它。 |
| 文件合计刚好 50 MiB 和超过 50 MiB | 前者可自动发，后者需要发送端确认。再测取消、30 秒超时和重新复制。只在有足够空间并获允许时做真实大文件测试。 |

- 两端先配对且在线，开好对应类型，再**新复制**。重新连接、切换类型或修改上限可能建立新会话，既有剪贴板内容不会因此自动回放。
- [main.swift](../macos/Sources/main.swift) 的 `ClipboardSync.tick` 决定绑定、授权和会话。`ImageClipboard.poll` 观察变化，`advertisedKind` 负责提示，`classify` 才决定实际读取类型。微信可能同时提供文件、图片和私有格式，检查前台应用匹配与类型优先级。代码见 [ImageClipboard.swift](../macos/Sources/ImageClipboard.swift)。
- 发送路径为 `ClipboardSync.read` → [clipboard.c](../shared/clipboard.c) 的 `sender / upload / valid`。接收端对照 `write`、`beginFiles / appendFiles / endFiles` 和 `commitFiles`。已发送但不能粘贴时，先看接收端是否随后被另一应用覆盖，再看 `mayRepair` 和序号检查。不要用无条件重复写入解决。
- 微信输入法和其他键鼠共享工具可能也在同步。先观察，若用户同意再暂时关闭单个重复通道做对照，测试后恢复。不要影响手机与其他电脑的文字同步。
- 图片上限与文件确认阈值是独立配置。通过剪贴板收到的文件在 `~/Library/Caches/cn.monitorinput.switcher.Clipboard` 下暂存，满 24 小时且能确认未被编辑的副本才进入清理范围。运行中约每 15 分钟检查。不要直接删除整目录。

### 暂存区

用独立测试空间验证同名文件、空文件、批量拖入、拖出、断线重连与保留期。拖入已共享的暂存区就会发送，不受剪贴板 50 MiB 确认规则约束。拖出后编辑不会自动双向更新原暂存条目。删除可能传播到组内，禁止用已有文件测试删除。

入口是 `HubShelf.update / add / refresh`、[shelf.cpp](../shared/shelf.cpp)、[shelf_store.cpp](../shared/shelf_store.cpp)、[shelf_sync.cpp](../shared/shelf_sync.cpp)。暂存根目录为 `~/Library/Application Support/cn.monitorinput.switcher/Shelf`。它与剪贴板临时缓存独立，不能当垃圾清除。切换共享范围不等于迁移旧文件。

## 8. 输出可复查的结果

每个问题单独保留一个最小复现。把报告放在本地 `build/`，分享前脱敏。不要改动正式发布版本号来区分测试轮次，用 Git 短提交号和测试时间即可。

```text
问题及影响
版本、提交、macOS、架构、应用来源和副本位置类别
环境与前置条件（使用 A/B/C，型号、通道、显示器相对位置）
最少复现步骤
期望结果与实测结果（成功次数 / 总次数）
最后成功的阶段、第一处异常、脱敏错误码
已确认原因与仍待验证的假设
改动文件、最小回归用例、执行命令和结果
未测试范围、设置恢复、是否仍有第二份应用或登录路径变化
```

**交付前**　查看 `git status -sb` 和 `git diff --check`，逐个核对改动文件与测试。涉及共用协议、通道、设置合并或数据传输时，注明另一平台需要跑的项目。涉及 UI 的改动，按 [设计评审清单](design/OrbitHub.md) 复查真实尺寸、焦点、减弱动态和连续操作。仅做本地改动时不要声称另一台设备已经更新。

**升级专项**　仅在需要排查升级时查看 [Update.swift](../macos/Sources/Update.swift)、[旧版升级用例](../tests/mac-legacy-update.sh) 和 [发布后验证工作流](../.github/workflows/verify-updates.yml) 和 [v3.3.2 下载检查记录](https://github.com/wangjingye342/OrbitHub/actions/runs/52120120585)。旧版脚本需要历史标签和匹配的归档包。迁移测试由脚本注入临时目录和模拟启动器，不要单独运行。新旧更新器分别取 `OrbitHub-3.3.2-macOS.zip` 和 `OrbitHub-3.3.2.zip`。手动安装用 DMG。发布刚结束时主通道可能短暂命中缓存，核对 GitHub 最新正式版和下载校验值后再判断。

后续只有在用户明确提出新发布要求时才进入版本发布流程。此前发布过 v3.3.2 不代表已获得后续发布授权。
