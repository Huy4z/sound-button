// 波形编辑窗口实现：把波形控件、试听按钮与数值显示拼起来，并把选区落到数据层。
#include "WaveformDialog.h"

#include "AudioEngine.h"
#include "SoundLibrary.h"
#include "WaveformView.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>

WaveformDialog::WaveformDialog(SoundLibrary *library, AudioEngine *engine, QWidget *parent)
    : QDialog(parent), m_lib(library), m_audio(engine) {
    setWindowTitle(tr("波形编辑"));
    resize(760, 420);
    setMinimumSize(420, 240);
    setModal(false);   // 非模态：窗口开着也能继续点悬浮按钮、切歌

    m_name = new QLabel(this);
    QFont nameFont = m_name->font();
    nameFont.setBold(true);
    m_name->setFont(nameFont);

    m_playBtn = new QPushButton(tr("试听选区"), this);
    m_stopBtn = new QPushButton(tr("停止"), this);
    m_resetBtn = new QPushButton(tr("恢复整段"), this);
    m_view = new WaveformView(this);
    m_readout = new QLabel(this);
    m_hint = new QLabel(this);
    m_hint->setStyleSheet(QStringLiteral("color:#5f6368;"));   // 提示用灰字，不抢数值的注意力

    auto *top = new QHBoxLayout;
    top->addWidget(m_name);
    top->addStretch(1);
    top->addWidget(m_playBtn);
    top->addWidget(m_stopBtn);
    top->addWidget(m_resetBtn);

    auto *bottom = new QHBoxLayout;
    bottom->addWidget(m_readout);
    bottom->addStretch(1);
    bottom->addWidget(m_hint);

    auto *root = new QVBoxLayout(this);
    root->addLayout(top);
    root->addWidget(m_view, 1);
    root->addLayout(bottom);

    // 拖动中只刷数值（还没落盘），松手才写配置生效
    connect(m_view, &WaveformView::selectionChanged, this, [this] { updateReadout(); });
    connect(m_view, &WaveformView::selectionCommitted, this, &WaveformDialog::applyTrim);
    connect(m_playBtn, &QPushButton::clicked, this, &WaveformDialog::previewSelection);
    connect(m_stopBtn, &QPushButton::clicked, this, [this] { m_audio->stop(); });
    connect(m_resetBtn, &QPushButton::clicked, this,
            [this] { m_lib->clearTrim(m_lib->currentIndex()); });

    // 跟随当前音效：切歌 / 增删 / 解码完成 / 选区变化都重新同步一次
    connect(m_lib, &SoundLibrary::currentChanged, this, &WaveformDialog::syncToCurrent);
    connect(m_lib, &SoundLibrary::entriesChanged, this, &WaveformDialog::syncToCurrent);
    connect(m_lib, &SoundLibrary::entryReady, this, &WaveformDialog::syncToCurrent);
    connect(m_lib, &SoundLibrary::trimChanged, this, &WaveformDialog::syncToCurrent);

    syncToCurrent();
}

void WaveformDialog::syncToCurrent() {
    const SoundEntry *en = m_lib->entry(m_lib->currentIndex());
    const bool editable = en && en->ready;

    if (editable) {
        m_name->setText(en->name);
        m_view->setSource(en->pcm, en->format);
        // 没裁剪时手柄停在两端，看起来就是"整段都被选中"
        const int total = en->durationMs();
        m_view->setSelection(en->trimStartMs, en->isTrimmed() ? en->trimEndMs : total);
        m_hint->setText(tr("拖两端手柄选区间 · 拖选区中间整段平移 · 方向键微调 10ms（Shift 1ms）"));
    } else {
        m_view->setSource({}, QAudioFormat());
        m_view->setSelection(0, 0);
        if (en && en->failed) {
            m_name->setText(tr("%1（解码失败）").arg(en->name));
            m_hint->setText(tr("这条音效解码失败，没有波形可编辑"));
        } else if (en) {
            m_name->setText(tr("%1（解码中…）").arg(en->name));
            m_hint->setText(tr("解码中…波形会在解好后自动画出来"));
        } else {
            m_name->setText(tr("无（当前未选择音效）"));
            m_hint->setText(tr("在主菜单里选一条音效，才能编辑它的播放区间"));
        }
    }
    // 标题跟着音效名走：任务栏与标题栏一眼看出在编哪一条
    setWindowTitle(en ? tr("波形编辑 — %1").arg(en->name) : tr("波形编辑"));

    m_view->setEditable(editable);
    m_playBtn->setEnabled(editable);
    m_stopBtn->setEnabled(editable);
    m_resetBtn->setEnabled(editable && en->isTrimmed());
    updateReadout();
}

void WaveformDialog::applyTrim(int startMs, int endMs) {
    const int index = m_lib->currentIndex();
    if (index < 0) return;
    // setTrim 会归一化（钳制、最短区间、拖满整段 = 取消裁剪）并发 trimChanged → syncToCurrent；
    // 没变化时（撞在边界上）这里只把数值刷新一下
    if (!m_lib->setTrim(index, startMs, endMs)) updateReadout();
}

void WaveformDialog::previewSelection() {
    const SoundEntry *en = m_lib->entry(m_lib->currentIndex());
    if (!en || !en->ready) return;
    // 与点悬浮按钮走同一条热流、同一个入口：听到的就是点击时的效果
    m_audio->play(en->playPcm(), en->format);
}

void WaveformDialog::updateReadout() {
    const SoundEntry *en = m_lib->entry(m_lib->currentIndex());
    if (!en || !en->ready) {
        m_readout->setText(QString());
        return;
    }
    const int total = en->durationMs();
    const int start = m_view->startMs();
    const int end = m_view->endMs();
    m_readout->setText(tr("起点 %1 · 终点 %2 · 时长 %3（整段 %4）%5")
                           .arg(seconds(start), seconds(end), seconds(end - start), seconds(total),
                                start > 0 || end < total ? QString() : tr(" · 未裁剪")));
}

QString WaveformDialog::seconds(int ms) {
    return QStringLiteral("%1s").arg(ms / 1000.0, 0, 'f', 3);
}
