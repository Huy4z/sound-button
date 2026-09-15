#pragma once

#include <QDialog>

class AudioEngine;
class SoundLibrary;
class WaveformView;
class QLabel;
class QPushButton;

/// 波形编辑窗口（UI 层，独立普通窗口）：看整段波形、拖手柄选播放区间、试听、恢复整段。
/// 跟随"当前音效"——主菜单切歌时它自动切过来；选到「无」/还在解码/解码失败时置灰并给一句提示。
/// 只影响播放：这里改的是播放区间，解码数据与磁盘文件都不动（见 SoundLibrary::setTrim）。
/// 窗口里有文字和按钮是刻意的：悬浮按钮那条"界面不放文字"的契约只管主窗口。
class WaveformDialog : public QDialog {
    Q_OBJECT
public:
    WaveformDialog(SoundLibrary *library, AudioEngine *engine, QWidget *parent = nullptr);

public slots:
    /// 跟随当前音效刷新界面（打开窗口与主菜单切歌、条目增删、解码完成时都走这里）
    void syncToCurrent();

private:
    void applyTrim(int startMs, int endMs);  ///< 一次调整结束：写进数据层（立即落盘并生效）
    void previewSelection();                 ///< 试听选区：用主播放引擎的热流播当前区间
    void updateReadout();                    ///< 刷新"起点/终点/时长"与三个按钮的可用性
    static QString seconds(int ms);          ///< 毫秒 → "0.350s"

    SoundLibrary *m_lib = nullptr;    ///< 数据层：读当前音效、写播放区间
    AudioEngine *m_audio = nullptr;   ///< 播放层：试听与停声（与主按钮共用同一条热流）
    QLabel *m_name = nullptr;         ///< 音效名（窗口标题也用它）
    QLabel *m_readout = nullptr;      ///< 起点 / 终点 / 时长 / 整段时长
    QLabel *m_hint = nullptr;         ///< 操作提示或"为什么不能编辑"
    QPushButton *m_playBtn = nullptr; ///< 试听选区
    QPushButton *m_stopBtn = nullptr; ///< 停止（引擎内部是 suspend，热流不丢）
    QPushButton *m_resetBtn = nullptr;///< 恢复整段（删掉裁剪记录）
    WaveformView *m_view = nullptr;   ///< 波形与选区手柄
};
