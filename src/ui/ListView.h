#pragma once

#include "Mixer.h"

#include <QFrame>
#include <QHash>
#include <QTimer>
#include <QWidget>

class QComboBox;
class QLabel;
class QMenu;
class QPushButton;
class QSlider;
class QTabWidget;
class QToolButton;
class QVBoxLayout;
class VuMeter;

// One horizontal row of the list view.
class NodeRow : public QFrame
{
    Q_OBJECT
public:
    NodeRow(const MixerContext &ctx, NodeId id, QWidget *parent = nullptr);
    NodeId nodeId() const { return m_id; }
    void refresh();
    void tickMeter();

protected:
    void contextMenuEvent(QContextMenuEvent *event) override;

private:
    void fillTargetMenu(QMenu *menu);
    void updateTargetText();

    MixerContext m_ctx;
    NodeId m_id;
    AudioNode m_node;
    bool m_updating = false;

    QLabel *m_icon;
    QLabel *m_title;
    QLabel *m_detail;
    QToolButton *m_target = nullptr;
    QComboBox *m_combo = nullptr;
    QPushButton *m_mute;
    QSlider *m_slider;
    QLabel *m_value;
    QPushButton *m_default = nullptr;
    VuMeter *m_meter;
};

// pavucontrol-like view with one tab per category.
class ListView : public QWidget
{
    Q_OBJECT
public:
    explicit ListView(const MixerContext &ctx, QWidget *parent = nullptr);
    void tickMeters();

private:
    struct Page {
        QWidget *host = nullptr;
        QVBoxLayout *rows = nullptr;
        QLabel *empty = nullptr;
        QStringList order;
    };
    Page makePage(const QString &title, const QIcon &icon);
    Page *pageFor(const AudioNode &n);
    void scheduleSync();
    void sync();

    MixerContext m_ctx;
    QTabWidget *m_tabs;
    Page m_playback, m_recording, m_outputs, m_inputs;
    QHash<NodeId, NodeRow *> m_rows;
    QHash<NodeId, QString> m_nodeSigs;
    QTimer m_syncTimer;
};
