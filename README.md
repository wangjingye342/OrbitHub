# OrbitHub

把文件拖进屏幕顶部的工具台，换台电脑再拖出来。也可以在这里切换显示器输入源，或把刚截的图粘贴到另一台电脑上。

在「左侧星环 → 工具台」可调整[触发区域和触发屏幕](docs/OrbitHub.md#打开和收起)。切换控制对象时，显示器模块会按接口数自动调整宽度。

![OrbitHub 工具台，左侧为文件暂存区，右侧为显示器和剪贴板](docs/hub-preview.png)

**[下载 v3.1.0-beta.1](https://github.com/wangjingye342/OrbitHub/releases/tag/v3.1.0-beta.1)**　·　[使用指南](docs/OrbitHub.md)　·　[本版说明](docs/releases/v3.1.0-beta.1.md)　·　[反馈问题](https://github.com/wangjingye342/OrbitHub/issues)

## 下载与升级

| 平台 | 安装包 | 呼出工具台 |
| --- | --- | --- |
| Windows 10 / 11 x64 | [下载安装程序](https://github.com/wangjingye342/OrbitHub/releases/download/v3.1.0-beta.1/OrbitHub-Setup-3.1.0-beta.1.exe) | `Ctrl + Alt + 空格` |
| macOS 12 及以上 · Apple Silicon | [下载 DMG](https://github.com/wangjingye342/OrbitHub/releases/download/v3.1.0-beta.1/OrbitHub-3.1.0-beta.1.dmg) | `Control + Option + 空格` |

**测试版请手动下载安装。** 需要回退时，仍可下载[稳定版 v3.0.2](https://github.com/wangjingye342/OrbitHub/releases/tag/v3.0.2)。在[设备与同步](docs/OrbitHub.md#设备与同步)里选择创建或加入配置，之后可在任意成员电脑上修改共享设置。

Windows 安装程序未签名，Mac 应用使用临时签名，未经 Apple 公证。请在安装前[核对来源和 SHA-256](docs/OrbitHub.md#安装与升级)。

## 选一种用法开始

| 想做什么 | 第一次怎么用 |
| --- | --- |
| 一套键鼠控制两至三台电脑 | 在「键鼠切换」摆放屏幕，设置每台电脑上鼠标、键盘各自的通道。可同时使用[自动触边、按键触边和直接快捷键](docs/OrbitHub.md#键鼠切换实验)。 |
| 临时放几个文件 | 拖到屏幕顶部，等工具台展开后放进暂存区。默认只存在本机，保留 7 天。 |
| 在几台电脑间传文件 | 在「左侧星环 → 剪贴板与文件 → 文件暂存区」创建共享组，邀请其他电脑加入。选好共享空间再拖入文件，无需共用显示器。 |
| 两台电脑共用显示器 | 打开显示器的 DDC/CI，分别设置本机连接的端口。多屏时右键显示器模块选屏，再点接口切换输入。对端接口待用时亮绿灯，正在显示时亮暖杏色灯。 |
| 在另一台电脑粘贴 | 确认显示器联动连接的是自己的电脑，在两端点亮需要同步的图标键，再复制新内容。三个按键从左到右分别对应图片、文本和文件。 |

点工具台最左侧的星环打开设置。工具台也能用鼠标呼出。Mac 靠近刘海，Windows 默认靠近屏幕顶部中央。打开「左侧星环 → 工具台 → 模块布局」可以调换模块顺序、改变暂存区宽度，或加入设备状态和容量。

## 共享前请留意

- Windows 和 Mac 可以混用，也可以用两台同系统的电脑。文件通过局域网直传，无需云盘。
- 请只在可信局域网启用联动。首次连接会自动信任唯一匹配的电脑，同型号的显示器可能匹配到另一台设备。
- 剪贴板同步默认关闭，开启后复制就可能发送。共享组成员可以接收和移除组内的暂存文件。请保管好邀请密钥，重要文件另存一份。

更多细节见[共享范围、存储清理与常见问题](docs/OrbitHub.md)。反馈问题时请注明系统版本和复现步骤，隐去密钥、地址与私人文件名。

## 开发与许可

[界面与模块设计规范](docs/design/OrbitHub.md) · [构建与测试](docs/OrbitHub.md#构建与测试) · [MIT 许可证](LICENSE) · [Monocypher 许可](shared/monocypher/LICENCE.md)
