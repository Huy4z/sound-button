# AGENTS.md — sound-button

WSL2/Linux 桌面悬浮音效按钮：点击即播音效。C++17 / Qt 6（Ubuntu 24.04 当前为 6.4.2）/ CMake + Ninja。显示与声音经 WSLg，音频后端为 Qt Multimedia → PulseAudio。git 仓库（`build/`、`dist/`、`.zcode/` 已在 .gitignore）。UI 与文档使用中文。

## 目录

- `src/` — 全部源码（12 个文件）；`build/` — Linux 开发构建产物；`sounds/` — 仓库根音效目录，构建后由 CMake 复制到可执行文件旁，DEB 则安装到 `/usr/share/sound-button/sounds/`。
- `assets/` — 按钮 10 帧动画与图钉，经 `qt_add_resources` 编进可执行文件，运行时不需要外部素材；`tools/` — Windows PowerShell 素材/文档脚本与 MSYS2 打包脚本；`packaging/` — Linux 桌面入口。
- `ARCHITECTURE.md` — 分层、启动/点击时序、历史延迟数据与不变量；配图 `docs/architecture.png` 由 `tools/gen-architecture-diagram.ps1` 生成。
- 依赖方向：`SoundButtonWidget`（UI）→ `SoundLibrary`（列表/预解码/播放区间/config.json）与 `AudioEngine`（QAudioSink 播放）。后两者互不相识，PCM 由 UI 以 `shared_ptr` 传递（零拷贝），UI 不直接碰音频 API。`WaveformDialog` + `WaveformView` 只读 PCM 画包络、调 `setTrim` 写播放区间，试听走 `AudioEngine::play()`，不自行处理音频。

## 构建 / 运行

在 WSL Ubuntu 24.04 安装依赖：

```bash
sudo apt update
sudo apt install build-essential cmake ninja-build qt6-base-dev qt6-multimedia-dev ffmpeg \
  gstreamer1.0-plugins-base gstreamer1.0-plugins-good gstreamer1.0-plugins-bad \
  gstreamer1.0-plugins-ugly gstreamer1.0-libav gstreamer1.0-pulseaudio
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
./build/soundbutton
```

最低 Qt 版本是 6.4。WSL 本地开发不要走 MSYS2 或复用原 Windows `build/`、`dist/`、`CMakeCache.txt`；开发运行直接执行 `build/soundbutton`。Windows 11 发行包由 GitHub Actions 的 UCRT64 环境构建，使用 `tools/package-windows-msys2.sh` 调 windeployqt 并递归补齐 DLL；Ubuntu 24.04 发行包由 CPack 生成 DEB。

WSL2/WSLg 需要有效的 `DISPLAY`/`WAYLAND_DISPLAY` 与 `PULSE_SERVER`。默认窗口平台异常时可对比 `QT_QPA_PLATFORM=xcb ./build/soundbutton`；托盘、任意移动顶层窗口与置顶行为受 WSLg/合成器影响，不能假定与 Windows 完全一致。

若工作树从 Windows 原目录复制且所有文件都显示换行差异，检查 `git config core.autocrlf`；当前副本设为 `true`，与原仓库一致。`.gitattributes` 强制 Shell/YAML/desktop 文件使用 LF，避免 Windows runner 上 MSYS2 Bash 读到 CRLF。编辑工具在 WSL 写出 LF 是正常现象，提交前看 `git diff` 的实际内容，避免制造整文件换行改动。

## 架构不变量（改代码前必读）

- **低延迟是核心需求**：点击路径上只能做“换数据 + 起播”。音效在添加/启动时由 `QAudioDecoder` 后台整体解码成内存 PCM（`SoundEntry::pcm`，`shared_ptr` 与播放端共享）。**不得修改音频数据本身**：不解码时增益、不改写采样，首尾静音原样播出。唯一例外是用户设置的播放区间：`SoundLibrary::setTrim()` 不改 `pcm` 和文件，只在选区确定时切一份 `SoundEntry::trimmed` 子区间副本；播放时换指针。禁止在点击路径引入 QMediaPlayer 或解码/媒体管线。播放触发在鼠标**按下**。
- **播放路径**：
  - `AudioEngine` 按采样格式各保留一条已初始化热 QAudioSink（最多 8 条，LRU）。启动 300ms 后由 `SoundButtonWidget` 调 `prepare()`，把设备枚举、建流和初始化挪出点击路径。
  - 当前重播路径是 `suspend()` → 换 PCM/QBuffer → `resume()`；空闲态用 `start()`。不要未经实测改回 `stop() + start()`：Windows/WASAPI 历史实测 stop/start 为 13~125ms，suspend/resume 为 0.6~1.5ms。
  - **Linux/PulseAudio 语义必须单独验证**：Qt 不保证所有后端的 `suspend()` 都丢弃已排队数据。重点测试快速重播、“无”、拖动取消后是否有旧音尾巴；若有问题，以目标后端实测选择 `reset()` 等适配，并更新本段与 `ARCHITECTURE.md`，不能照搬 Windows 数字。
  - 空闲流应停留 Idle 而非 Stopped。输出设备变化（`QMediaDevices::audioOutputsChanged`）时 `invalidateSinks()` 丢弃重建。
  - PCM `QByteArray` 必须与 QBuffer 同生命周期；现由 `Stream::pcm` + 条目共同持有。
- **播放区间**：
  - 归一化全在 `SoundLibrary::setTrim()`：帧对齐、钳到 `[0, 整段时长]`、两端至少 `kMinTrimMs`（10ms）、拖满整段 = 删除 `trims` 键；值没变不写盘，改完立即 `saveConfig()` 并发 `trimChanged`。
  - 毫秒 → 帧 → 毫秒往返必须四舍五入（`msAtFrame`）。截断会让显示终点与实际播放差 1ms，方向键按住会持续漂移（Windows 历史实测 30 次漂 4ms）。
  - 子区间副本只在选区确定时生成；`finish()` 也要 `rebuildTrim()`，因为异步配置可能先于 PCM 到达。退化区间（超范围/换文件）归一为未裁剪，不能界面显示已裁剪却播放整段。
  - 波形按像素列缓存包络（`m_peaksCols`，宽度变化才重算，每列最多扫 64 个采样），不要改成全量遍历。`setSelection()` 只重绘、不发 `selectionCommitted`，避免与 `trimChanged → syncToCurrent()` 打回环。
- **配置位置**：开发版和 Windows 便携版的 `config.json` 位于 `QCoreApplication::applicationDirPath()`，开发运行即 `build/config.json`。Linux 下程序目录存在旧配置或当前可写时继续便携模式；DEB 安装到 `/usr/bin` 后不可写，自动改用 `QStandardPaths::AppConfigLocation`（通常 `~/.config/sound-button/config.json`）。首次运行优先导入可执行文件旁 `sounds/`，没有该目录时回退到 CMake 写入的 `/usr/share/sound-button/sounds/`。列表、`lastPlayed`、音量、窗口位置、置顶、`trims`（绝对路径 → `[起点ms, 终点ms]`）都在这里。旧 Windows 配置的 `D:/...` 路径不可直接用；`sounds` 数组结构保持兼容。

## 交互契约（`SoundButtonWidget`）

- 悬浮窗口只有 emoji 按钮与右上角图钉，不放文字。音效名走 tooltip 和 `flashName()` 气泡；解码中 55% 透明度，失败 40% + 右下红点。
- 左键按下即播；移动超过 8px 判拖动并停掉误播。菜单顶部「无」= `m_current == -1`，按下动画照常。
- 按下动画只在按下时播一次（`animatePress()`）；按住不续播，松开/拖动 `resetPress()` 瞬时复位，无回弹。
- 图钉（`pinRect()`）只切置顶，不播音效/动画；与右键菜单共用 `m_lib->alwaysOnTop()`，两态必须同步。切窗口 flags 后必须重新 `show()`。
- 窗口尺寸 = `kButtonSize + 2*kWindowPad`；改大小只动这两个常量，帧缓存按 DPR 重建。
- 右键「编辑波形…」打开单例 `WaveformDialog`（owner 为悬浮窗，关闭不退出程序）。当前项不存在/解码中/失败时禁用；已裁剪 tooltip 附注区间。
- 波形窗口是普通带标题栏窗口，可有文字、按钮和数值。主窗口标题为应用名「音效按钮」；波形标题由 Qt 自动显示「波形编辑 — 音效名 - 音效按钮」属正常。
- Linux 下系统托盘可能不可用；核心退出路径必须保留在主窗口右键菜单，不能让托盘成为唯一出口。

## 界面素材

- 按钮动画源自 QQ emoji「续标识」的 Lottie，已离线烘焙为 `assets/button_0..9.png`（10 帧 256×256，0=松开、9=完全按下）。Qt 没有适合这份 16 图层/遮罩/渐变动画的现成运行时渲染器，所以只贴位图，不要在运行路径引入 Lottie。
- 原素材位于 Windows `D:\Projects\icon-source\QQ emojis\续标识\`。重新烘焙需在 Windows 运行 `pwsh -File tools/bake-button-frames.ps1`（首次下载 lottie-web 到 `build/lottie/`，Chrome/Edge 无头逐帧截图）。烘焙页 `DOMLoaded` 回调中必须用 `anim` 引用实例，不能用 `this`；帧号经 `?frame=N` 传入。
- 图钉为 Ant Design `pushpin` / `pushpin-fill`，即 `assets/pin.png` / `pin_fill.png`，运行时 `tinted()` 染灰/主题蓝。
- 换素材后在 Windows 重跑 `tools/gen-preview.ps1` 与 `tools/gen-architecture-diagram.ps1`；这些脚本尚未迁到 WSL。

## 文档与注释

- 头文件是接口文档：类/函数用 `///` 一句话写用途与关键约束，非显然参数补 `\param`，成员用 `///<`；改接口先改注释。
- 实现注释一律中文，讲为什么（实测数字、坑、不能回退的原因），不复述代码字面；改逻辑时同步同处注释。
- 动分层、依赖方向或延迟路径时更新 `ARCHITECTURE.md`，有条件时重跑架构图脚本。面向使用者的变化写 `README.md`；本文件只记录改代码需要知道的事。

## CI/CD 与发行

`.github/workflows/build.yml` 在 push、PR 和手动触发时分别构建 Windows 11 x64 便携 ZIP 与 Ubuntu 24.04 x86_64 DEB。Windows 任务在精简 PATH 下启动打包目录，确保不是意外加载开发机 UCRT64 DLL；Ubuntu 任务会实际安装 DEB、导入全部音效并检查用户配置目录。

推送 `v*` 标签时，两个构建都成功后自动创建/更新同名 GitHub Release，上传固定文件名 `sound-button-windows-x64.zip` 与 `sound-button-ubuntu-24.04-amd64.deb`。发版流程：更新 `project(VERSION ...)` 与文档 → 提交并推送 main → 推送 `vX.Y.Z` 标签。普通分支构建不会创建 Release。

本地生成 Ubuntu 包：

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
cmake --build build --parallel
cpack --config build/CPackConfig.cmake -G DEB -B build/package
```

Windows 包必须在 MSYS2 UCRT64 中构建，然后执行 `bash tools/package-windows-msys2.sh`；不要只在开发机 PATH 下验证 dist，CI 的精简 PATH 冒烟才是缺 DLL 的判据。

## 验证与排障

```bash
SOUNDBUTTON_LATENCY_LOG=1 ./build/soundbutton 2> lat.log
pactl info
pactl list short sinks
QT_DEBUG_PLUGINS=1 ./build/soundbutton
ldd build/soundbutton
```

每次点击日志打印「按下 → 推流 x ms」、路径（`start` / `suspend→resume`）和「音频=xxx ms」。这只测应用内耗时，不等于 WSLg 到扬声器的端到端延迟；裁剪后音频长度可用来验证只播选区。

至少验证：首次启动导入/后台解码、首次与后续点击、播放中快速重播、停声、裁剪/恢复整段、配置重启恢复、中文/空格路径、透明无边框窗口、拖动、图钉与右键同步、波形窗口、文件多选。进程存活和解码成功不代表真的出声，听感与旧音尾巴必须真人确认。

原 Windows 的 `set`、`EnumWindows/PostMessage/PrintWindow/SetCursorPos`、`.exe` 与 UCRT64 PATH 流程全部不可复用。WSLg 下优先人工操作或新增 Qt 测试；不要把 Windows 的截图坐标和首条鼠标消息 10ms 结论当作 Linux 事实。

## Qt / 平台坑

- `QAudioDecoder` 信号是 `error(QAudioDecoder::Error)`，与取值函数 `error()` 同名，connect 需 `static_cast<void (QAudioDecoder::*)(QAudioDecoder::Error)>`；没有 `errorOccurred`。
- `QAudioBuffer` 非模板 `constData()/data()` 是 private，取字节用模板 `constData<char>()`。
- 头文件里 `std::unique_ptr<QAudioSink/QBuffer>` 成员要直接 include 对应头，moc 会实例化完整类型。
- `QAudioSink::stop()` 不是暂停；暂停用 `suspend()/resume()`，但清队列语义依后端实测。PCM 缓冲与 QBuffer 必须同寿命。
- `QMediaDevices::audioOutputs()/defaultAudioOutput()` 首次枚举可能昂贵，别放在点击路径或首帧前。
- 默认解码格式不要写死为 Float，使用首个 `QAudioBuffer` 的实际格式；波形控件支持 Float/Int16/Int32/UInt8。
- GUI 日志统一用 `LatencyLog.h` 的 `fprintf(stderr, ...)` + `fflush`，不要把日志 I/O 放在点击→推流之间。
- Linux 文件扩展名大小写敏感；当前自动导入/文件对话框的小写过滤器可能漏 `.MP3` 等大写后缀，增强时不要影响解码路径。
- 中文文件名/路径经 `QUrl::fromLocalFile` 处理；`config.json` 为 UTF-8。
