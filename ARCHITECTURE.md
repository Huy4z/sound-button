# 架构说明（sound-button）

> 面向要改代码的人：这里讲清楚分层、依赖方向，以及点击路径为什么只做"换数据 + 起播"。
> 上手用法看 [README.md](README.md)，改代码前必读 [AGENTS.md](AGENTS.md)。
> 当前目标平台是 WSL2 Ubuntu 24.04（Qt 6.4），显示与声音经 WSLg；QAudioDecoder 在该版本走 GStreamer，DEB 显式依赖 playbin/编解码器插件。原 Windows 实测数字只用于说明设计动机。

## 一、整体结构

![项目架构图](docs/architecture.png)

```
用户操作：左键按下（按下即播）· 右键菜单 · 托盘图标 · 右上角图钉切换置顶 ·「编辑波形…」开波形窗口
└─ SoundButtonWidget —— UI 层（主线程，唯一持有界面与业务的地方）
   ├─ 界面 = QQ emoji 按钮（10 帧按下动画）+ 右上角图钉，窗口里一个文字都没有
   ├─ 状态用浓淡表达：解码中 55% 透明、失败 40% + 右下角红点；音效名走 tooltip / 切换气泡
   ├─ 素材：assets/button_0..9.png（离线烘焙的按钮帧）+ pin / pin_fill.png，编进 可执行文件
   ├─ mousePress 按下即播 · mouseMove 超 8px 判拖动并停声 · contextMenu 菜单
   ├─ QSystemTrayIcon 托盘 · 启动 300ms 后 prepareFormats() 预热
   ├─ WaveformDialog / WaveformView —— 波形窗口（普通窗口，跟随当前音效）
   │     按像素列算包络自绘整段波形，拖手柄选播放区间（试听复用同一条热流）
   │     只改"播哪一段"：解码 PCM 与磁盘文件都不碰
   ├─▶ SoundLibrary —— 数据层
   │     SoundEntry[]：path / name / format / pcm(shared_ptr) / ready / failed / 播放区间
   │     QAudioDecoder 后台整体解码 → 内存 PCM（原样保留）
   │     播放区间（trimStartMs/trimEndMs + trimmed 副本）：只影响播放，选区确定时切一次
   │     config.json（QSaveFile 原子写）：列表 / 当前项 / 音量 / 窗口位置 / 置顶 / trims
   │            └── entryReady 信号 ──▶ 回到 UI：重绘 + 对新格式顺手预热
   └─▶ AudioEngine —— 播放层
         Stream[] 热流池：按采样格式各一条（LRU 最多 8 条），始终保持在"已初始化"
         一条流 = QAudioSink + QBuffer（只引用 PCM，不复制）+ silence 预热数据
         prepare()/warmUp() 预热 · play() 起播 · stop() 只 suspend
                └──▶ Qt Multimedia → PulseAudio / WSLg → Windows 默认输出设备
```

`SoundLibrary` 与 `AudioEngine` 互不认识：PCM 以 `shared_ptr<QByteArray>` 的形式，
经 UI 层从数据层交到播放层（零拷贝）。

Mermaid 版（GitHub 与支持 Mermaid 的编辑器可直接渲染）：

```mermaid
flowchart TD
    U["用户操作<br/>按下 · 右键 · 托盘"] -->|鼠标事件| UI

    subgraph UI["SoundButtonWidget（UI 层 · 主线程）"]
        P["paintEvent 自绘按钮"]
        M["鼠标事件：按下即播 / 8px 拖动判定"]
        C["右键菜单 + 托盘图标"]
        T["预热定时器（启动 300ms）"]
        WF["WaveformDialog / WaveformView<br/>波形窗口：拖手柄选播放区间"]
    end

    subgraph DATA["SoundLibrary（数据层）"]
        E["SoundEntry 列表<br/>pcm = shared_ptr"]
        D["QAudioDecoder 后台解码"]
        S["解码 PCM 原样保留<br/>播放区间只生成派生副本"]
        J["config.json（QSaveFile 原子写 / trims）"]
    end

    subgraph AUDIO["AudioEngine（播放层）"]
        POOL["热流池 Stream[]<br/>按采样格式，LRU 8 条"]
        W["prepare / warmUp 预热"]
        PLAY["play：start 或 suspend 到 resume"]
    end

    UI -->|"addFiles / setCurrent / 音量 / setTrim"| DATA
    DATA -.->|"entryReady / entriesChanged"| UI
    UI -->|"play(playPcm(), format)"| AUDIO
    DATA -->|"共享 PCM（零拷贝）"| AUDIO
    AUDIO --> DEV["Qt Multimedia → PulseAudio / WSLg"]
    DEV --> OUT["Windows 默认输出设备"]
    LOG["LatencyLog.h 诊断打点"] -.-> UI
    LOG -.-> AUDIO
```

## 二、模块职责

| 文件 | 层 | 职责 | 关键点 |
| --- | --- | --- | --- |
| `src/main.cpp` | 入口 | 起 `QApplication`、显示窗口、进事件循环 | 十几行；所有逻辑都在窗口里 |
| `src/SoundButtonWidget.*` | UI | 无边框置顶小窗、自绘、鼠标/右键、托盘、预热调度 | 只调用数据层与播放层，不碰音频 API |
| `src/WaveformView.*` | UI | 波形控件：按像素列算包络自绘、选区手柄的拖动与键盘微调 | 只认识 PCM + 采样格式；不引解码/播放 |
| `src/WaveformDialog.*` | UI | 波形窗口：标题栏/按钮/数值行，把选区写进数据层、试听走播放层 | 普通窗口（不是那扇"没有文字"的悬浮窗） |
| `src/SoundLibrary.*` | 数据 | 音效列表、后台预解码（原样 PCM）、播放区间（裁剪）、`config.json` 持久化 | `QAudioDecoder` → 内存 PCM（`shared_ptr`）；裁剪只生成播放副本 |
| `src/AudioEngine.*` | 播放 | 按采样格式维护热流池、推流、停声、音量 | `QAudioSink` + `QBuffer`，零拷贝 |
| `src/LatencyLog.h` | 诊断 | 「按下 → 推流」耗时打点 | 直接 `fprintf(stderr)`，环境变量开关 |
| `assets/` | 素材 | 按钮 10 帧动画 + 图钉图标 | 编进 可执行文件（`qt_add_resources`），运行时零外部依赖 |
| `tools/bake-button-frames.ps1` | 素材 | 把 QQ emoji 的 Lottie 动画烘焙成 `assets/button_*.png` | Chrome/Edge 无头 + lottie-web，离线跑一次 |
| `tools/gen-preview.ps1` | 文档 | 生成 `preview.png` | 与程序同一套绘制规则 |
| `tools/gen-architecture-diagram.ps1` | 文档 | 生成本文开头那张架构图（`docs/architecture.png`） | 只用 System.Drawing，无第三方依赖 |

依赖方向单向：`main → SoundButtonWidget → { SoundLibrary, AudioEngine }`。

## 三、两条关键路径

### 1）启动：把昂贵的事一次做完

```mermaid
sequenceDiagram
    participant W as SoundButtonWidget
    participant L as SoundLibrary
    participant A as AudioEngine
    W->>L: loadConfig()
    L->>L: 读 config.json（恢复音效；或首次导入 exe 旁 / 系统共享 sounds/）
    L->>L: 每个音效启动一次 QAudioDecoder（异步）
    W->>W: 显示窗口（界面立刻可画）
    Note over W: 300ms 后
    W->>A: prepareFormats()
    A->>A: 枚举输出设备 + 建流 + 5ms 静音预热
    L-->>W: entryReady(i)（每条解码完成时）
    W->>A: prepare(新格式)（若预热已完成）
```

Windows 历史实测的代价分布：设备枚举 1~3 秒、建流与流初始化 13~125ms/条、解码 0.1~1.3 秒/条——
全部发生在启动阶段，且不阻塞首次点击（点击时若还没解码完，`entryReady` 会自动补播）。

### 2）点击：只剩「换数据 + 起播」

```mermaid
sequenceDiagram
    participant U as 用户
    participant W as SoundButtonWidget
    participant A as AudioEngine
    U->>W: 鼠标左键按下（按下即播，不等松开）
    W->>W: 记下 m_pressUs（仅诊断）
    W->>W: 播放按下动画（10 帧 / 150ms，只有按下触发；按住/松开都不播，松开瞬时复位）
    W->>A: play(playPcm(), format)（裁剪过就是子区间副本，未裁剪就是原 pcm）
    A->>A: streamFor(format)：命中热流（线性查找）
    A->>A: QBuffer 换源（指针替换，不拷贝）
    alt 正在播放
        A->>A: suspend() → resume()（丢弃旧音频）
    else 空闲
        A->>A: start()（流已初始化）
    end
    A-->>U: 出声
```

## 四、延迟预算（Windows 历史实测，Qt 6.10 / WASAPI；WSL 需重新测量）

| 环节 | 实测 | 能否优化 |
| --- | --- | --- |
| 进程内第一条鼠标消息的系统投递 | ~10ms | 否，Windows 侧行为 |
| Qt 事件派发到处理函数 | 0.2~1.4ms | 否 |
| 按下 → 推流（应用内） | 0.08~0.9ms | 已经是"换数据 + 起播" |
| 音效文件自带开头静音 | 原样播出（不改动音频数据） | 不消除，属预期行为 |
| 音频后端 + 设备缓冲 | 十几~上百 ms | 否，蓝牙/HDMI 自身缓冲 |

WSL 下复测：`SOUNDBUTTON_LATENCY_LOG=1 ./build/soundbutton 2> lat.log`，每次点击打印一行；该日志只覆盖应用内耗时，不包含 WSLg 到扬声器的全部延迟。当前 Ubuntu 24.04 / Qt 6.4.2 单次冒烟测试记录为首次点击 2.544ms、播放中重播 0.947~1.348ms，旧音残留与端到端听感仍需人工验证。

## 五、状态与生命周期

- **热流池**：`AudioEngine::Stream{format, deviceId, sink, buffer, silence, pcm, lastUsedUs, warmed}`。
  按采样格式区分（`44100Hz/2ch` 与 `48000Hz/2ch` 是两条流），最多 8 条，超出淘汰最久未用的。
- **PCM 所有权**：`SoundEntry::pcm` 与 `Stream::pcm` 共享同一个 `shared_ptr<QByteArray>`；
  `QBuffer` 只引用这块内存，所以「播放中删掉音效条目」也不会悬空，且点击路径零拷贝。
  设过播放区间时，`SoundEntry::trimmed`（子区间副本）顶替 `pcm` 进入播放端，
  同样与条目、`Stream` 共享持有——播放中改选区只是换个 `shared_ptr`，旧数据不会悬空。
  同一 `Stream` 的 `silence`（预热静音）必须与 `QBuffer` 同生命周期。
- **设备变化**：`QMediaDevices::audioOutputsChanged` → `invalidateSinks()` 丢弃全部热流
  → `prepareFormats()` 在新设备上重建（旧设备上的流已无意义）。
- **窗口层状态**（音量/位置/置顶/列表/上次播放的音效）统一由 `SoundLibrary` 写入 `config.json`：开发版和 Windows 便携版位于可执行文件旁；Ubuntu DEB 安装版在程序目录不可写时使用 `~/.config/sound-button/config.json`。
  启动时按 `lastPlayed`（存路径，列表增删也不会错位）恢复当前音效；空串表示上次选的是菜单顶部的「无」，保持不播放。

## 六、必须守住的不变量

1. **点击路径上只能有「换数据 + 起播」**：不解码、不枚举设备、不建流、不拷贝、不打日志 I/O。
2. **重播不要用 `stop() + start()`**（Windows/WASAPI 历史实测会重建流，13~125ms），当前路径用 `suspend() → resume()`；WSL 后端是否有旧音残留必须另测，不能照搬该数字。
3. **停声（拖动取消误播）用 `suspend()`**，保住热流的初始化状态。
4. **流要停在 Idle 而不是 Stopped**：空闲态起播才只要 0.1ms。
5. **`QAudioSink` 只在主线程使用**；解码在 Qt 内部线程，主线程只收信号。
6. **拖动判定阈值 8px** 是交互契约的一部分（超阈值停掉误播），改交互时要保留。
7. **界面不放文字**：窗口里只有按钮和图钉，音效名/状态一律走 tooltip、切换气泡与浓淡；图钉命中区只负责置顶，不播音效、不触发按下动画。
8. **按钮动画是离线烘焙的位图**：运行时不做 Lottie 渲染（改素材见 `AGENTS.md` 的「界面素材」一节）。
9. **按下动画只在按下那一刻播一次**：`animatePress()` 只由 `mousePressEvent` 调用；按住不续播，松开/拖动一律 `resetPress()` 瞬时复位，不做倒放回弹（`stop()` 会把值冻结在最后一帧，复位必须再 `setCurrentTime(0)`）。
10. **播放区间不碰原始数据**：解码出的 PCM 与磁盘文件永远原样保留，裁剪只影响"播哪一段"——
    子区间副本在**选区确定时**切一次（不在点击路径上），点击路径依旧只是"换指针 + 起播"。
