# Lyric Linux & Lyric Windows

[English](README.md) | **简体中文**

[![CI](https://github.com/cyo57/lyrics-spotify/actions/workflows/ci.yml/badge.svg)](https://github.com/cyo57/lyrics-spotify/actions/workflows/ci.yml)
[![Latest release](https://img.shields.io/github/v/release/cyo57/lyrics-spotify)](https://github.com/cyo57/lyrics-spotify/releases/latest)
[![License: GPL-3.0-only](https://img.shields.io/badge/license-GPL--3.0--only-blue.svg)](LICENSE)

一款面向 **Linux（Wayland）** 与 **Windows 11** 的原生桌面歌词伴侣。它跟随你正在使用的
外部音乐播放器，自动从 QQ 音乐和网易云音乐搜索带时间轴的歌词，在阅读主窗口和可选的透明
桌面歌词浮层中同步显示。软件本身不播放音频、不需要账号，也不使用 Spotify API。

## 功能特性

- **自动跟随播放** —— Linux 通过 MPRIS 读取播放器状态；Windows 11 通过系统媒体控制
  （SMTC）读取 QQ 音乐、网易云音乐、Spotify、浏览器等接入 Windows 媒体浮窗的应用。
  同时有多个播放器时可以在设置中手动选择。
- **多源同步歌词** —— 自动搜索 QQ 音乐和网易云音乐，按歌名、歌手、专辑、时长和版本特征
  综合排序（播放器未标明 Live 时优先非 Live 录音）；有时轴歌词优先于纯文本歌词，歌曲翻译
  按时间戳对齐显示。
- **阅读窗口 + 桌面歌词** —— 主窗口采用封面取色的沉浸式排版：大圆角封面、宽松的左对齐
  歌词列与边缘渐隐；桌面歌词是透明置顶浮层，支持单行歌词、双行歌词（当前句 + 下一句）、
  双行歌词（原文 + 翻译）三种模式。
- **便捷交互** —— 点击带时间标记的歌词可让播放器跳转（播放器支持时）；提供上一首、播放/
  暂停、下一首控制；支持导入本地 LRC、手动搜索歌词、纠正歌曲匹配以及按歌曲调整时间偏移。
- **桌面歌词控制** —— 在主窗口直接开关桌面歌词；解锁后可拖动到任意显示器上的任意位置，
  锁定后鼠标穿透。Windows 上浮层不会出现在任务栏，也不会抢走焦点。
- **独立外观设置** —— “窗口歌词”和“桌面歌词”分别记忆各自的字体、字号、粗细、高亮/非高亮/
  翻译颜色和翻译显示开关；桌面歌词还支持阴影颜色、透明度、模糊和水平/垂直偏移。
- **本地与隐私** —— 歌词库（SQLite）、设置和缓存都保存在本机，没有遥测。

## 下载

前往
[**Releases**](https://github.com/cyo57/lyrics-spotify/releases/latest)
下载最新版本。每个版本都附带 `SHA256SUMS.txt` 用于校验。

| 平台 | 文件 | 说明 |
| --- | --- | --- |
| Windows 11 x64 | `lyric-windows-<version>-setup.exe` | 安装版：开始菜单快捷方式与卸载程序 |
| Windows 11 x64 | `lyric-windows-<version>-win64.zip` | 便携版：解压后直接运行 `lyric-windows.exe` |
| Arch / CachyOS | `lyric-linux-<version>-1-x86_64.pkg.tar.zst` | pacman 包 |
| Arch / CachyOS（调试符号） | `lyric-linux-debug-<version>-1-x86_64.pkg.tar.zst` | 可选的 pacman 分离调试符号包 |
| Debian testing/sid | `lyric-linux_<version>_amd64.deb` | 基于 Qt 6.8+ 与 LayerShellQt 6.6+ 构建 |
| Fedora | `lyric-linux-<version>-1.x86_64.rpm` | RPM 包 |

### Windows 11

运行安装版，或解压便携版后启动 `lyric-windows.exe`。安装版会在开始菜单创建主窗口和桌面
歌词两个入口；便携版也可以直接带桌面歌词启动：

```powershell
.\lyric-windows.exe --overlay
```

Windows 安装包未做代码签名，首次运行时 SmartScreen 可能提示风险，请选择
**更多信息 → 仍要运行**。

### Linux

按发行版安装：

```sh
# Arch / CachyOS
sudo pacman -U lyric-linux-0.1.0-1-x86_64.pkg.tar.zst

# Debian / Ubuntu（25.10+ 或 Debian testing/sid，需 Qt >= 6.8 且 LayerShellQt >= 6.6）
sudo apt install ./lyric-linux_0.1.0_amd64.deb

# Fedora
sudo dnf install ./lyric-linux-0.1.0-1.x86_64.rpm
```

从应用菜单启动 **Lyric Linux 桌面歌词**，或直接运行：

```sh
lyric-linux --overlay
```

卸载：Arch 执行 `sudo pacman -Rns lyric-linux`，Debian/Ubuntu 执行
`sudo apt remove lyric-linux`，Fedora 执行 `sudo dnf remove lyric-linux`。个人设置和歌词库
保留在你的用户目录中。

## 环境要求

- **Windows 11 x64**：播放器需要接入 Windows 系统媒体控制（SMTC）；当前主流版本的 QQ 音乐、
  网易云音乐、Spotify 和浏览器均已支持。
- **Linux Wayland 会话**：桌面歌词需要合成器提供 `zwlr_layer_shell_v1`（Layer Shell）协议
  （如 KDE Plasma、labwc 及其他 wlroots 系合成器）。没有该协议时主窗口仍可正常使用；
  不支持 GNOME 专用浮层和 X11。播放器需要支持 MPRIS。
- 歌词搜索需要访问 QQ 音乐和网易云音乐的接口，不使用 Spotify Web API。

## 使用说明

- **启动** —— 直接运行会打开主窗口；加 `--overlay` 启动时同时显示桌面歌词。
- **选择播放器** —— **设置 → 通用**（齿轮图标）列出当前可用的播放器。自动模式会保持正在
  播放的播放器，直到必须切换为止。
- **查找或纠错歌词** —— 放大镜按钮（**查找歌词**）打开手动搜索、导入本地 LRC 和歌曲纠错；
  窗口底部的状态栏显示当前歌词来源，悬停可查看完整信息。
- **播放控制** —— 上一首、播放/暂停、下一首默认淡出隐藏，鼠标靠近底部中央或键盘聚焦时
  显现；可在 **设置 → 通用** 中完全关闭。
- **桌面歌词** —— 主窗口的 **桌面歌词** 开关显示或隐藏浮层，**锁定桌面歌词** 开启鼠标穿透；
  解锁后可拖动浮层，悬停或拖动时显示细边框与右上角锁图标，点击即可重新锁定。
  **设置 → 桌面歌词** 中可切换显示模式（单行歌词、双行歌词、双行歌词（原文+翻译））、调整
  外观与阴影。
- **时间偏移** —— **设置 → 歌词** 及纠错面板中可调整当前歌曲的时间偏移；点击带时间标记的
  歌词时，若播放器声明支持跳转则会请求跳转到对应位置。

## 常见问题与已知限制

- **列表里没有我的播放器** —— 播放器必须接入 MPRIS（Linux）或 SMTC（Windows）；请确认它
  正在播放，必要时重启播放器后再试。
- **VLC 播放的本地音频没有歌名** —— Linux 下，播放器未提供歌名时，应用会尝试从音频文件名
  提取歌名和歌手用于在线歌词搜索。搜索词不含目录路径。若文件名不符合“歌手 - 歌名”的格式，
  可用放大镜手动搜索。
- **点击歌词没有反应** —— 播放器未声明支持跳转/进度控制，或当前歌曲缺少有效标识；不支持的
  按钮会保持禁用并给出提示。
- **歌词不对或搜不到** —— 使用放大镜手动搜索或更换候选来源；目前只接入 QQ 音乐和网易云
  音乐，冷门歌曲可能没有可用结果。
- **Windows 全屏游戏** —— 桌面歌词可以盖住无边框全屏窗口，但无法盖住独占全屏游戏；需要
  游戏时显示歌词请使用无边框窗口模式。
- **Windows 同步进度看起来不准** —— SMTC 进度精度取决于播放器上报；未知进度会显示为同步
  不可用而不会伪造进度，时间轴不更新的播放器可能产生漂移。
- **GNOME / X11 没有桌面歌词** —— 这些会话不支持第三方 Layer Shell 浮层，主窗口仍可使用。
- **屏幕上的繁体中文没有被转成简体** —— OpenCC 转换只用于搜索和元数据匹配，界面显示的
  元数据与歌词保持原文。

## 从源码构建

Linux 与 Windows 的构建步骤、测试、打包方法、CI 与发布流程见
[docs/DEVELOPMENT.md](docs/DEVELOPMENT.md)。Windows 包由
`scripts/build-windows-package.ps1` 生成；Linux 包由 `scripts/build-arch-package.sh`
（Arch）和 CPack 的 `DEB`/`RPM` 生成器（Debian testing、Fedora）生成。持续集成会构建并
测试两个平台，推送 `v*` 标签时自动发布 Release 资产。

## 许可证

本项目原创应用代码采用 **GNU General Public License 第 3 版（仅此版本）**
（`GPL-3.0-only`）授权，详见 [LICENSE](LICENSE)。改编自 Lyricify-Lyrics-Helper 的 QRC
解码与服务适配代码保留 Apache-2.0 许可；Qt、LayerShellQt、Wayland、OpenSSL、zlib 与
OpenCC 的声明见 [THIRD_PARTY.md](THIRD_PARTY.md) 及随包分发的 `licenses/` 目录。

QQ 音乐、网易云音乐和 Spotify 是其各自所有者的商标，本项目与它们无关联，也未获其认可。
