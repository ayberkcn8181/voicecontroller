#pragma once

#include "Mixer.h"

#include <QFrame>
#include <QHash>

class QComboBox;
class QGridLayout;
class QLabel;
class QPushButton;
class QSlider;
class QToolButton;
class VuMeter;

// One vertical mixer strip (Voicemeeter style): header, routing buttons,
// fader with level meter, mute and default controls.
class ChannelStrip : public QFrame
{
    Q_OBJECT
public:
    ChannelStrip(const MixerContext &ctx, NodeId id, QWidget *parent = nullptr);

    NodeId nodeId() const { return m_id; }
    void refresh();
    void tickMeter();

protected:
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    void rebuildBuses(const QList<BusInfo> &buses);
    void updateBusStates();
    void rebuildCombo();
    void onBusToggled(NodeId bus, const QString &busName, bool on);

    MixerContext m_ctx;
    NodeId m_id;
    AudioNode m_node;
    bool m_updating = false;

    QLabel *m_icon;
    QLabel *m_tag;
    QLabel *m_title;
    QLabel *m_subtitle;
    QWidget *m_busBox;
    QGridLayout *m_busGrid;
    QHash<NodeId, QPushButton *> m_busButtons;
    QHash<NodeId, QString> m_busNames;
    QString m_busSignature;
    QComboBox *m_combo = nullptr;
    QSlider *m_fader;
    VuMeter *m_meter;
    QLabel *m_value;
    QPushButton *m_mute;
    QPushButton *m_default = nullptr;
    QToolButton *m_menuButton = nullptr;
};
