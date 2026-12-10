#pragma once

#include "Mixer.h"

#include <QHash>
#include <QTimer>
#include <QWidget>

class ChannelStrip;
class QHBoxLayout;
class QLabel;
class QFrame;
class QScrollArea;

// Voicemeeter-like mixer: one vertical strip per device / application,
// grouped into sections.
class StripView : public QWidget
{
    Q_OBJECT
public:
    explicit StripView(const MixerContext &ctx, QWidget *parent = nullptr);

    void tickMeters();

private:
    struct Section {
        QFrame *frame = nullptr;
        QLabel *title = nullptr;
        QLabel *empty = nullptr;
        QHBoxLayout *strips = nullptr;
        QStringList order;
    };

    Section makeSection(const QString &title, const QString &objectName);
    Section *sectionFor(const AudioNode &n);
    void scheduleSync();
    void sync();

    MixerContext m_ctx;
    QScrollArea *m_scroll;
    QWidget *m_content;
    Section m_inputs, m_apps, m_recording, m_outputs;
    QHash<NodeId, ChannelStrip *> m_strips;
    QHash<NodeId, QString> m_nodeSigs;
    QTimer m_syncTimer;
};
