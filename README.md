# OrbitHub

把文件拖进屏幕顶部的工具台，换台电脑再拖出来。也可以在这里切换显示器输入源，或把刚截的图粘贴到另一台电脑上。

![OrbitHub 工具台，左侧为文件暂存区，右侧为显示器和剪贴板](docs/hub-preview.png)

**[下载 v3.0.0-beta.1](https://github.com/wangjingye342/OrbitHub/releases/tag/v3.0.0-beta.1)**　·　[使用指南](docs/OrbitHub.md)　·　[本版说明](docs/releases/v3.0.0-beta.1.md)　·　[反馈问题](https://github.com/wangjingye342/OrbitHub/issues)

## 下载与升级

| 平台 | 安装包 | 默认快捷键 |
| --- | --- | --- |
| Windows 10 / 11 x64 | [下载安装程序](https://github.com/wangjingye342/OrbitHub/releases/download/v3.0.0-beta.1/OrbitHub-Setup-3.0.0-beta.1.exe) | `Ctrl + Alt + 空格` |
| macOS 12 及以上 · Apple Silicon | [下载 DMG](https://github.com/wangjingye342/OrbitHub/releases/download/v3.0.0-beta.1/OrbitHub-3.0.0-beta.1.dmg) | `Control + Option + 空格` |

**从 MonitorInput 升级**时，请先退出旧版，在每台电脑上手动安装一次。OrbitHub 沿用原有设置和安装标识，因此程序文件仍叫 `MonitorInput.exe` 和 `MonitorInput.app`。后续可在「齿轮 → 通用 → 检查更新」获取新仓库的 Beta 版本。

这是测试版。Windows 安装程序未签名，Mac 应用使用临时签名，未经 Apple 公证。请在安装前[核对来源和 SHA-256](docs/OrbitHub.md#安装与升级)。

## 选一种用法开始

| 想做什么 | 第一次怎么用 |
| --- | --- |
| 临时放几个文件 | 拖到屏幕顶部，等工具台展开后放进暂存区。默认只存在本机，保留 7 天。 |
| 在几台电脑间传文件 | 在「齿轮 → 工具台 → 文件暂存区」创建共享组，邀请其他电脑加入。选好共享空间再拖入文件，无需共用显示器。 |
| 两台电脑共用显示器 | 打开显示器的 DDC/CI，分别设置本机连接的端口。在工具台点「显示器」，选择要切换的输入源。 |
| 在另一台电脑粘贴 | 确认显示器联动连接的是自己的电脑，在两端分别开启所需的图片、文本或文件同步，再复制新内容。 |

<p>
  <img src="docs/hub-display.png" width="49%" alt="选择显示器输入源">
  <img src="docs/hub-clipboard.png" width="49%" alt="分别控制图片、文本和文件同步">
</p>

工具台也能用鼠标呼出。Mac 靠近刘海，Windows 默认靠近屏幕顶部中央。打开「齿轮 → 工具台 → 模块布局」可以调换模块顺序、改变暂存区宽度，或加入设备状态和容量。

## 共享前请留意

- Windows 和 Mac 可以混用，也可以用两台同系统的电脑。文件通过局域网直传，无需云盘。
- 请只在可信局域网启用联动。首次连接会自动信任唯一匹配的电脑，同型号的显示器可能匹配到另一台设备。
- 剪贴板同步默认关闭，开启后复制就可能发送。共享组成员可以接收和移除组内的暂存文件。请保管好邀请密钥，重要文件另存一份。

更多细节见[共享范围、存储清理与常见问题](docs/OrbitHub.md)。反馈问题时请注明系统版本和复现步骤，隐去密钥、地址与私人文件名。

## 开发与许可

[构建与测试](docs/OrbitHub.md#构建与测试) · [MIT 许可证](LICENSE) · [Monocypher 许可](shared/monocypher/LICENCE.md)
