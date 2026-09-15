// 波形控件实现：PCM → 按列包络、选区手柄的拖动与键盘微调。
// 这里不做任何音频处理：画的是解码结果，改的只是"播放哪一段"的两个毫秒值。
#include "WaveformView.h"

#include "SoundLibrary.h"   // kMinTrimMs / durationMsOf：选区下限与时长算法与数据层共用一套

#include <QKeyEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <cstring>
#include <iterator>

namespace {
constexpr int kRulerH = 22;       // 底部时间刻度带高度
constexpr int kHandleHit = 6;     // 手柄命中半径（像素）
constexpr int kCapW = 11;         // 手柄顶部把手宽度
constexpr int kCapH = 7;          // 把手高度
constexpr int kPadY = 4;          // 波形上下留白，峰值不贴边
constexpr int kMaxSamplesPerCol = 64;  // 每列最多扫这么多采样（见 rebuildPeaks）
constexpr int kMaxTicks = 10;          // 刻度最多几根，超了就往大档位退
constexpr int kNudgeMs = 10;           // 方向键一次挪多少毫秒（Shift 为 1ms）
constexpr int kShiftNudgeMs = 1;

// 面板配色：深底 + 蓝波形，和按钮的置顶蓝同一套主题色
const QColor kPanel(0x1e, 0x1f, 0x22);
const QColor kWave(0x4a, 0xa3, 0xff);
const QColor kMask(0, 0, 0, 150);      // 选区外压暗
const QColor kAccent(0x2b, 0x6b, 0xf2);
const QColor kHandleIdle(0xf2, 0xf5, 0xf8);
const QColor kRulerBg(0x16, 0x17, 0x1a);
const QColor kRulerText(0x9a, 0xa0, 0xa6);
const QColor kGrid(255, 255, 255, 22);

// 刻度档位（毫秒）：从小到大挑第一个能让刻度数不超过 kMaxTicks 的
const int kTickSteps[] = {50,   100,   200,   500,   1000,   2000,   5000,
                          10000, 20000, 30000, 60000, 120000, 300000, 600000};
}  // namespace

WaveformView::WaveformView(QWidget *parent) : QWidget(parent) {
    setMinimumHeight(kRulerH + 80);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setFocusPolicy(Qt::ClickFocus);   // 点过手柄之后方向键才能微调
    setMouseTracking(true);           // 悬停换光标，提示哪根手柄能拖
}

void WaveformView::setSource(const std::shared_ptr<QByteArray> &pcm, const QAudioFormat &format) {
    // 切歌、改选区、恢复整段都会重新同步一次，这里必须便宜：同一块 PCM 直接返回，不重算包络
    if (m_pcm == pcm && m_format == format) return;
    m_pcm = pcm;
    m_format = format;
    m_peaks.clear();
    m_peaksCols = 0;
    m_grab = Grab::None;
    update();
}

void WaveformView::setSelection(int startMs, int endMs) {
    const int total = durationMs();
    m_startMs = qBound(0, qMin(startMs, endMs), total);
    m_endMs = qBound(m_startMs, qMax(startMs, endMs), total);
    update();
}

void WaveformView::setEditable(bool on) {
    if (m_editable == on) return;
    m_editable = on;
    if (!on) {
        m_grab = Grab::None;
        setCursor(Qt::ArrowCursor);
    }
    update();
}

int WaveformView::durationMs() const {
    return SoundEntry::durationMsOf(m_pcm, m_format);
}

QRect WaveformView::waveRect() const {
    return QRect(0, 0, width(), qMax(0, height() - kRulerH));
}

int WaveformView::xForMs(int ms) const {
    const QRect r = waveRect();
    const int total = durationMs();
    if (r.width() <= 0) return r.left();
    if (total <= 0) return r.left();
    return r.left() + int(qRound(double(ms) / total * r.width()));
}

int WaveformView::msForX(int x) const {
    const QRect r = waveRect();
    const int total = durationMs();
    if (r.width() <= 0 || total <= 0) return 0;
    return qBound(0, int(qRound(double(x - r.left()) / r.width() * total)), total);
}

QRect WaveformView::handleRect(Grab which) const {
    const int x = xForMs(which == Grab::Start ? m_startMs : m_endMs);
    return QRect(x - kCapW / 2, waveRect().top(), kCapW, kCapH);
}

int WaveformView::tickStepMs() const {
    const int total = durationMs();
    for (int step : kTickSteps)
        if (total / step <= kMaxTicks) return step;
    return kTickSteps[std::size(kTickSteps) - 1];
}

// 刻度文字：2 秒以内按毫秒（短音效对齐更直观），更长按秒
QString WaveformView::formatTime(int ms) const {
    const int total = durationMs();
    if (total < 2000) return QStringLiteral("%1ms").arg(ms);
    if (total < 10000) return QStringLiteral("%1s").arg(ms / 1000.0, 0, 'f', 1);
    return QStringLiteral("%1s").arg(ms / 1000.0, 0, 'f', 0);
}

bool WaveformView::applyDrag(Grab grab, int ms) {
    const int total = durationMs();
    if (total <= 0) return false;
    // 选区不能短于 kMinTrimMs（音效太短时以整段为限）
    const int minMs = qMin(SoundLibrary::kMinTrimMs, total);

    int start = m_startMs;
    int end = m_endMs;
    switch (grab) {
    case Grab::Start:
        start = qBound(0, ms, qMax(0, end - minMs));
        break;
    case Grab::End:
        end = qBound(qMin(total, start + minMs), ms, total);
        break;
    case Grab::Range: {
        // 整段平移：长度不变，撞到文件两端就停住（不缩短选区）
        const int len = end - start;
        const int shifted = qBound(0, start + (ms - m_grabMs), qMax(0, total - len));
        start = shifted;
        end = shifted + len;
        break;
    }
    case Grab::None:
        return false;
    }
    if (start == m_startMs && end == m_endMs) return false;
    m_startMs = start;
    m_endMs = end;
    update();
    return true;
}

void WaveformView::mousePressEvent(QMouseEvent *e) {
    if (!m_editable || e->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(e);
        return;
    }
    setFocus(Qt::MouseFocusReason);   // 之后的方向键微调要有焦点才收得到
    const int x = int(e->position().x());
    const int xStart = xForMs(m_startMs);
    const int xEnd = xForMs(m_endMs);
    const int dStart = qAbs(x - xStart);
    const int dEnd = qAbs(x - xEnd);

    // 手柄优先（两个挨得很近时挑更近的那个），其次选区内部 = 整段平移，空白处不做事（防误改）
    if (qMin(dStart, dEnd) <= kHandleHit) {
        m_grab = dStart <= dEnd ? Grab::Start : Grab::End;
        m_active = m_grab;
    } else if (x > xStart && x < xEnd) {
        m_grab = Grab::Range;
        m_grabMs = msForX(x);
    } else {
        m_grab = Grab::None;
        return;
    }
    update();
}

void WaveformView::mouseMoveEvent(QMouseEvent *e) {
    const int x = int(e->position().x());
    if (m_grab != Grab::None) {
        if (applyDrag(m_grab, msForX(x)))
            emit selectionChanged(m_startMs, m_endMs);
        return;
    }
    if (m_editable) {
        const bool onHandle =
            qMin(qAbs(x - xForMs(m_startMs)), qAbs(x - xForMs(m_endMs))) <= kHandleHit;
        setCursor(onHandle ? Qt::SizeHorCursor : Qt::ArrowCursor);
    }
}

void WaveformView::mouseReleaseEvent(QMouseEvent *e) {
    if (m_grab == Grab::None || e->button() != Qt::LeftButton) {
        QWidget::mouseReleaseEvent(e);
        return;
    }
    m_grab = Grab::None;
    update();
    emit selectionCommitted(m_startMs, m_endMs);   // 松手才真正生效（写盘 + 生成播放副本）
}

void WaveformView::keyPressEvent(QKeyEvent *e) {
    const int dir = e->key() == Qt::Key_Left ? -1 : (e->key() == Qt::Key_Right ? 1 : 0);
    if (dir == 0 || !m_editable) {
        QWidget::keyPressEvent(e);
        return;
    }
    // 微调最后碰过的那个手柄；还没碰过就调起点
    const Grab target = m_active == Grab::End ? Grab::End : Grab::Start;
    const int step = e->modifiers().testFlag(Qt::ShiftModifier) ? kShiftNudgeMs : kNudgeMs;
    const int from = target == Grab::End ? m_endMs : m_startMs;
    if (applyDrag(target, from + dir * step)) {
        emit selectionChanged(m_startMs, m_endMs);
        // 每按一次就落盘：配置很小，写入与播放路径无关，不做防抖反而简单可靠
        emit selectionCommitted(m_startMs, m_endMs);
    }
}

void WaveformView::resizeEvent(QResizeEvent *e) {
    QWidget::resizeEvent(e);
    m_peaksCols = 0;   // 列数变了，包络要按新宽度重算（paintEvent 里按需重建）
}

// 每列最多扫 kMaxSamplesPerCol 个采样：看到的是包络不是单点，视觉上没有区别，
// 但重建耗时与文件长度解耦（三分钟的音频也只要几毫秒）
void WaveformView::rebuildPeaks(int cols) {
    m_peaks.clear();
    m_peaksCols = cols;

    const int bpf = m_format.bytesPerFrame();
    const int channels = m_format.channelCount();
    const int bytesPerSample = m_format.bytesPerSample();
    const QAudioFormat::SampleFormat sampleFormat = m_format.sampleFormat();
    if (!m_pcm || cols <= 0 || bpf <= 0 || channels <= 0 || bytesPerSample <= 0) return;
    const qint64 frames = m_pcm->size() / bpf;
    if (frames <= 0) return;
    const qint64 step = qMax<qint64>(1, qint64(double(frames) / cols / kMaxSamplesPerCol));
    const char *base = m_pcm->constData();

    // 采样值统一归一化到 ±1：现在解码器给的是 Float，但别把后端实现当成契约
    const auto sampleAt = [&](qint64 frame, int channel) -> float {
        const char *s = base + frame * bpf + qint64(channel) * bytesPerSample;
        switch (sampleFormat) {
        case QAudioFormat::Float: {
            float v = 0;
            std::memcpy(&v, s, sizeof(float));
            return v;
        }
        case QAudioFormat::Int16: {
            qint16 v = 0;
            std::memcpy(&v, s, sizeof(qint16));
            return v / 32768.0f;
        }
        case QAudioFormat::Int32: {
            qint32 v = 0;
            std::memcpy(&v, s, sizeof(qint32));
            return float(v / 2147483648.0);
        }
        case QAudioFormat::UInt8:
            return (quint8(*s) - 128) / 128.0f;
        default:
            return 0.0f;
        }
    };

    m_peaks.resize(channels);
    for (int c = 0; c < channels; ++c) {
        m_peaks[c].lo.resize(cols);
        m_peaks[c].hi.resize(cols);
    }
    for (int x = 0; x < cols; ++x) {
        const qint64 f0 = qint64(double(x) * frames / cols);
        const qint64 f1 = qMax(f0 + 1, qint64(double(x + 1) * frames / cols));
        for (int c = 0; c < channels; ++c) {
            float lo = 1.0f;
            float hi = -1.0f;
            for (qint64 f = f0; f < f1; f += step) {
                const float v = sampleAt(f, c);
                lo = qMin(lo, v);
                hi = qMax(hi, v);
            }
            if (lo > hi) lo = hi = 0.0f;   // 空列（理论上不会发生）
            m_peaks[c].lo[x] = qBound(-1.0f, lo, 1.0f);
            m_peaks[c].hi[x] = qBound(-1.0f, hi, 1.0f);
        }
    }
}

void WaveformView::drawGrid(QPainter &p, const QRect &wave) {
    if (durationMs() <= 0) return;
    const int step = tickStepMs();
    p.setPen(QPen(kGrid, 1));
    for (int ms = step; ms < durationMs(); ms += step)
        p.drawLine(xForMs(ms), wave.top(), xForMs(ms), wave.bottom());
}

void WaveformView::drawWaveform(QPainter &p, const QRect &wave) {
    const int channels = qMax(1, m_format.channelCount());
    const int cols = wave.width();
    const bool havePeaks = m_peaks.size() == channels && !m_peaks.isEmpty() &&
                           m_peaks.first().hi.size() == cols;
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(Qt::NoPen);

    for (int c = 0; c < channels; ++c) {
        // 声道分栏：单声道占满，立体声上下各半
        const int top = wave.top() + wave.height() * c / channels;
        const int bottom = wave.top() + wave.height() * (c + 1) / channels;
        const double mid = (top + bottom) / 2.0;
        const double amp = qMax(1.0, (bottom - top) / 2.0 - kPadY);

        // 中线：静音段也看得见参照，不会让人以为没画出来
        p.setPen(QPen(kGrid, 1));
        p.drawLine(wave.left(), int(mid), wave.right(), int(mid));
        if (c > 0) p.drawLine(wave.left(), top, wave.right(), top);   // 声道分界线
        if (!havePeaks) continue;

        // 每列一根竖线（上沿走 hi、下沿走 lo）合成包络：填充路径比逐列画线更干净
        QPainterPath path;
        for (int x = 0; x < cols; ++x) {
            const double y = mid - m_peaks.at(c).hi.at(x) * amp;
            if (x == 0) path.moveTo(wave.left(), y);
            else path.lineTo(wave.left() + x, y);
        }
        for (int x = cols - 1; x >= 0; --x) {
            const double y = mid - m_peaks.at(c).lo.at(x) * amp;
            path.lineTo(wave.left() + x, y);
        }
        path.closeSubpath();
        p.setPen(Qt::NoPen);
        p.fillPath(path, kWave);
    }
}

void WaveformView::drawSelection(QPainter &p, const QRect &wave) {
    const int xStart = xForMs(m_startMs);
    const int xEnd = xForMs(m_endMs);
    p.setRenderHint(QPainter::Antialiasing, false);

    // 选区外压暗：一眼看出"只会播这一段"
    if (xStart > wave.left())
        p.fillRect(QRect(wave.left(), wave.top(), xStart - wave.left(), wave.height()), kMask);
    if (xEnd <= wave.right())
        p.fillRect(QRect(xEnd, wave.top(), wave.right() + 1 - xEnd, wave.height()), kMask);
    if (!m_editable) return;

    for (Grab which : {Grab::Start, Grab::End}) {
        const int x = xForMs(which == Grab::Start ? m_startMs : m_endMs);
        const bool active = m_active == which || m_grab == which;
        p.setPen(QPen(kAccent, 2));
        p.drawLine(x, wave.top(), x, wave.bottom());
        p.setPen(Qt::NoPen);
        p.setBrush(active ? kAccent : kHandleIdle);
        p.drawRoundedRect(handleRect(which), 3, 3);
    }
}

void WaveformView::drawRuler(QPainter &p) {
    const QRect wave = waveRect();
    const QRect ruler(0, wave.bottom() + 1, width(), height() - wave.bottom() - 1);
    if (ruler.height() <= 0) return;
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(QPen(kGrid, 1));
    p.drawLine(ruler.left(), ruler.top(), ruler.right(), ruler.top());
    const int total = durationMs();
    if (total <= 0) return;

    QFont f = p.font();
    f.setPointSizeF(qMax(7.0, f.pointSizeF() - 1.0));
    p.setFont(f);
    const int step = tickStepMs();
    int lastLabelEnd = -1000;   // 上一个刻度文字的右边缘，用来躲叠字
    for (int ms = 0; ms <= total; ms += step) {
        const int x = xForMs(ms);
        p.setPen(QPen(kGrid, 1));
        p.drawLine(x, ruler.top() + 1, x, ruler.top() + 5);
        const QString label = formatTime(ms);
        const int w = p.fontMetrics().horizontalAdvance(label);
        // 末尾的刻度往左挪，别被窗口边缘裁掉
        const int tx = x + 4 + w > width() ? x - w - 4 : x + 4;
        // 相邻刻度挤在一起时只画刻度线、不画文字：短音效末尾的"900ms / 1000ms"会叠成一团
        if (tx < lastLabelEnd + 6) continue;
        lastLabelEnd = tx + w;
        p.setPen(kRulerText);
        p.drawText(QRect(tx, ruler.top() + 5, w, ruler.height() - 6),
                   Qt::AlignLeft | Qt::AlignVCenter, label);
    }
}

void WaveformView::paintEvent(QPaintEvent *) {
    QPainter p(this);
    const QRect wave = waveRect();
    p.fillRect(rect(), kRulerBg);
    if (wave.isEmpty()) return;
    p.fillRect(wave, kPanel);

    const bool hasData = m_pcm && !m_pcm->isEmpty() && m_format.isValid();
    if (hasData) {
        if (m_peaksCols != wave.width()) rebuildPeaks(wave.width());
        drawGrid(p, wave);
        drawWaveform(p, wave);
        drawSelection(p, wave);
    }
    drawRuler(p);
}
