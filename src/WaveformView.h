#pragma once

#include <QAudioFormat>
#include <QByteArray>
#include <QColor>
#include <QVector>
#include <QWidget>
#include <memory>

/// 波形总览控件（UI 层，全自绘）：把整段 PCM 按像素列聚合成包络画出来，用两条手柄标出播放区间。
/// 只认识 PCM 与采样格式（shared_ptr 持有，音效条目被删掉也能继续画），不认识音效列表与播放层。
/// 这里只负责"选区间"这件事本身：拖动过程发 selectionChanged 供界面刷新数值，
/// 松开/按键结束时发 selectionCommitted，由窗口决定怎么写进配置、怎么生成播放副本。
class WaveformView : public QWidget {
    Q_OBJECT
public:
    explicit WaveformView(QWidget *parent = nullptr);

    /// 绑定要画的音频（pcm 为空 = 没有可编辑的内容）。同一块 PCM 重复调用是空操作，不会重算包络
    void setSource(const std::shared_ptr<QByteArray> &pcm, const QAudioFormat &format);
    /// 从外部同步选区（切歌、恢复整段、配置回填）：只重绘，不发 selectionCommitted，避免打回环
    void setSelection(int startMs, int endMs);
    /// 是否允许编辑：解码中 / 解码失败 / 当前是「无」时置 false，此时只画内容、不画手柄、不响应拖动
    void setEditable(bool on);

    int startMs() const { return m_startMs; }
    int endMs() const { return m_endMs; }
    /// 整段时长（毫秒）；没有内容时返回 0
    int durationMs() const;

signals:
    void selectionChanged(int startMs, int endMs);    ///< 拖动/微调过程中持续发出：窗口刷新数值显示
    void selectionCommitted(int startMs, int endMs);  ///< 一次调整结束（松开鼠标/按一次方向键）：窗口据此落盘

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    /// 一次拖动抓住的东西：起点手柄 / 终点手柄 / 整段平移
    enum class Grab { None, Start, End, Range };

    /// 一个声道的包络：每像素列一份归一化到 ±1 的 [min, max]
    struct Channel {
        QVector<float> lo;
        QVector<float> hi;
    };

    QRect waveRect() const;              ///< 波形区（去掉底部刻度带）
    int xForMs(int ms) const;            ///< 毫秒 → 波形区横坐标
    int msForX(int x) const;             ///< 波形区横坐标 → 毫秒
    QRect handleRect(Grab which) const;  ///< 手柄顶部把手：绘制与命中判定共用
    int tickStepMs() const;              ///< 刻度档位：挑一个让刻度数不超过上限的
    QString formatTime(int ms) const;    ///< 刻度文字（短音效按毫秒、长音效按秒）
    /// 按列重算包络。每列最多扫 kMaxSamplesPerCol 个采样，长音效重建也是常数级
    void rebuildPeaks(int cols);
    /// 把抓取对象挪到 ms 处（两端与最短区间都在这里钳住）。返回是否真的变了
    bool applyDrag(Grab grab, int ms);
    void drawGrid(QPainter &p, const QRect &wave);      ///< 刻度位置的竖向淡线（画在波形之下）
    void drawWaveform(QPainter &p, const QRect &wave);  ///< 逐声道画包络，声道之间自动分栏
    void drawSelection(QPainter &p, const QRect &wave); ///< 选区外压暗 + 两条手柄（含把手）
    void drawRuler(QPainter &p);                        ///< 底部时间刻度带

    std::shared_ptr<QByteArray> m_pcm;  ///< 与音效条目共享持有；条目被删也不悬空
    QAudioFormat m_format;              ///< 解码后的采样格式
    QVector<Channel> m_peaks;           ///< 包络缓存：每声道一份，按像素列
    int m_peaksCols = 0;                ///< 缓存对应的列数（= 波形区宽度）；0 = 需要重算

    int m_startMs = 0;           ///< 选区起点（毫秒）
    int m_endMs = 0;             ///< 选区终点（毫秒）
    bool m_editable = false;     ///< 不可编辑时不画手柄、不响应拖动
    Grab m_grab = Grab::None;    ///< 正在拖动的东西；None = 没在拖
    Grab m_active = Grab::Start; ///< 键盘微调的对象：最后碰过的那个手柄（默认起点）
    int m_grabMs = 0;            ///< 按下时的鼠标位置（毫秒），整段平移按它与当前值的差来移
};
