# 桌面音效按钮（Sound Button）

一个常驻桌面的悬浮小按钮，点击即播音效。C++17 / Qt 6 / CMake 构建；当前项目位于 WSL Ubuntu，界面与音频通过 WSLg 输出到 Windows。

![预览](preview.png)

## 下载与安装

从 [GitHub Releases](https://github.com/Huy4z/sound-button/releases/latest) 下载对应平台的版本：

### Windows 11 x64

下载 **`sound-button-windows-x64.zip`**，完整解压后运行 `soundbutton.exe`。这是免安装便携版，已包含 Qt、FFmpeg 和所需 DLL；请保留同目录的文件与 `sounds/`，不要只单独移动 exe。

首次运行导入 `sounds/` 中的音效，配置保存在 exe 旁的 `config.json`。整个目录可以移动到其他位置继续使用，但移动后旧配置中的音效绝对路径会失效；此时删除 `config.json` 可重新导入。

### Ubuntu 24.04 x86_64

下载 **`sound-button-ubuntu-24.04-amd64.deb`**，安装并启动：

```bash
sudo apt install ./sound-button-ubuntu-24.04-amd64.deb
soundbutton
```

也可以从应用菜单启动「音效按钮」。系统音效安装在 `/usr/share/sound-button/sounds/`，配置保存在 `~/.config/sound-button/config.json`；升级或卸载不会主动删除这个用户配置。该 DEB 面向 Ubuntu 24.04，其他 Ubuntu 版本建议从源码构建。

WSL2 用户同样可以使用这个 DEB，界面与声音由 WSLg 提供。若 Linux 桌面不显示托盘图标，仍可使用悬浮按钮的右键菜单退出。

## 功能

- **界面**：只有一个按钮和一个图钉。按钮是 QQ emoji「续标识」的红按钮（按下会播 10 帧的按压动画，松开瞬时复位，没有回弹动画），右上角图钉用来开关窗口置顶（实心蓝=置顶，空心灰=不置顶）。其余设置全部在右键菜单里。
- **点击即播**：解码在添加时后台完成（解码结果原样保留，设过播放区间时另存一份播放副本），输出设备在启动时预热；点击路径只换 PCM 指针并起播，不解码、不复制整段音频。
- **再次点击**：停止并从头重播。
- **波形与播放区间**：右键「编辑波形…」打开波形窗口，看整段波形（单声道一条、立体声上下两条），拖两端手柄圈出要播的一段，或拖选区中间整体平移，方向键微调 10ms（按住 Shift 1ms）；「试听选区」「停止」「恢复整段」随取随听。只影响播放——原文件与解码数据都不动，没试听过瘾随时恢复整段。
- **右键菜单**：
  - 「无」（列表最上方）：不播放音效（按下动画照常）
  - 音效列表（点选切换并播放）
  - 添加音效…（多选文件）
  - 移除当前音效
  - 编辑波形…（打开波形窗口，改当前音效的播放区间）
  - 音量（滑杆）
  - 窗口置顶 开/关（和右上角图钉是同一个开关）
  - 退出
- **拖动**：按住按钮拖动可移动位置，自动保存；位移不超过 8px 仍算点击，不会打断音效。
- **托盘图标**：单击显示/隐藏按钮，右键可退出；是否显示托盘由 WSLg/桌面环境支持情况决定。
- **格式**：mp3 / wav / ogg / flac / m4a / aac / opus / wma 等，实际支持范围由 Qt Multimedia 后端决定；Ubuntu 24.04 DEB 使用 GStreamer 插件，Windows 发行版使用 FFmpeg。
- **记忆**：音效列表、当前音效（重启后自动恢复，选择「无」也会记住；配置里存为 `lastPlayed`）、音量、窗口位置、置顶状态、各音效的播放区间（`trims`，只记裁剪过的）都会保存。开发版与 Windows 便携版使用 exe 旁 `config.json`；Ubuntu DEB 安装版使用 `~/.config/sound-button/config.json`。

## 在 WSL Ubuntu 中构建

已在 Ubuntu 24.04 的系统 Qt 6.4 环境下适配。进入项目目录：

```bash
cd /home/huy/Projects/sound-button
sudo apt update
sudo apt install -y cmake g++ ninja-build qt6-base-dev qt6-multimedia-dev ffmpeg \
  gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-bad \
  gstreamer1.0-plugins-ugly gstreamer1.0-libav gstreamer1.0-pulseaudio
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

构建完成后会自动把仓库根的 `sounds/` 复制到 `build/sounds/`，首次启动即可导入。

## 运行

从 Ubuntu/WSL 终端启动：

```bash
cd /home/huy/Projects/sound-button
./build/soundbutton
```

WSLg 会自动提供 `DISPLAY`、`WAYLAND_DISPLAY` 和 `PULSE_SERVER`，不要把这些变量改成 Windows 主机地址。若按钮或声音没有出现，先检查：

```bash
printf 'DISPLAY=%s\nPULSE_SERVER=%s\n' "$DISPLAY" "$PULSE_SERVER"
```

也可以把新的音效放进可执行文件旁的 `sounds/`，删除 `build/config.json` 后重新启动以重新执行首次导入；已有配置时，直接用右键「添加音效…」即可，不必删除配置。

## 延迟与日志

设计原则与平台无关：启动时预解码和预热，点击时只做「换数据 + 起播」；重播用 `suspend()` → 换源 → `resume()`，避免 `stop()` 销毁音频流后再重建。

原项目的 Windows / Qt 6.10 / WASAPI 实测数据如下，保留用于说明优化动机，**不直接当作 WSL 性能数据**：

| 环节 | 优化前 | 优化后 |
| --- | --- | --- |
| 首次点击 | 设备枚举 + 建流 + 流初始化，1~3s 全卡在点击里 | 启动后 300ms 预热，点击不再付 |
| 播放中再点（重播） | `stop()+start()`：13~125ms | `suspend()+resume()`：0.6~1.5ms |
| 播完后再点 | 0.1ms | 0.1ms（流保持热） |
| PCM 拷贝 | 每次点击拷贝整段 | 零拷贝；裁剪副本只在选区确定时生成一次 |

WSL 中 Qt Multimedia 经 PulseAudio/WSLg 输出，后端与设备缓冲仍有额外延迟。本次 Ubuntu 24.04 / Qt 6.4.2 冒烟测试中，15 个自带音效全部解码成功；首次实际点击的「按下 → 推流」为 2.544ms，随后 6 次播放中重播为 0.947~1.348ms。这只是单次应用内数据，不是端到端听感保证。

查看应用内「按下 → 推流」耗时：

```bash
SOUNDBUTTON_LATENCY_LOG=1 ./build/soundbutton 2> lat.log
```

音效文件自带的开头/结尾静音会原样播出；设过播放区间时只播选定段，原文件与完整 PCM 都保持原样。日志中的 `音频=xxx ms` 是实际推流长度，可用来核对裁剪是否生效。声音听感仍需真人确认。

## 代码结构

```text
src/main.cpp              入口：起 QApplication、显示窗口、进事件循环
src/SoundButtonWidget.*   悬浮按钮窗口：绘制/命中、按下播放、拖动、右键菜单、托盘、预热调度
src/SoundLibrary.*        音效列表：QAudioDecoder 预解码、播放区间、config.json 持久化
src/WaveformView.*        波形控件：按像素列算包络、自绘波形、选区手柄拖动与微调
src/WaveformDialog.*      波形窗口：按钮/数值显示，把选区写进数据层、用播放引擎试听
src/AudioEngine.*         QAudioSink 播放封装：热流、suspend/resume 重播、零拷贝推流
src/LatencyLog.h          点击→推流的耗时打点（SOUNDBUTTON_LATENCY_LOG=1 时输出）
assets/                   按钮 10 帧动画 + 图钉，编译进可执行文件
sounds/                   音效源文件；构建后复制到可执行文件旁
tools/                    素材/文档生成脚本与 Windows 便携包依赖收集脚本（运行程序不需要）
packaging/                Linux 桌面入口；DEB 元数据由 CMake/CPack 生成
.github/workflows/        Windows/Ubuntu 构建、安装冒烟测试与标签 Release 自动发布
```

## 架构

![架构图](docs/architecture.png)

分层与依赖方向、启动预热/点击播放两条关键路径、延迟预算和必须守住的不变量，见 [ARCHITECTURE.md](ARCHITECTURE.md)。改代码前建议先阅读 [AGENTS.md](AGENTS.md)。
