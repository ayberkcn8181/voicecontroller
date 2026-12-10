#include "ListView.h"

#include "VuMeter.h"
#include "core/AppSettings.h"
#include "core/AudioBackend.h"

#include <QComboBox>
#include <QContextMenuEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

NodeRow::NodeRow(const MixerContext &ctx, NodeId id, QWidget *parent)
    : QFrame(parent)
    , m_ctx(ctx)
    , m_id(id)
{
    setObjectName(QStringLiteral("NodeRow"));
    setFrameShape(QFrame::StyledPanel);
    m_node = ctx.backend ? ctx.backend->node(id) : AudioNode{};

    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(10, 8, 10, 8);
    lay->setSpacing(10);

    m_icon = new QLabel(this);
    m_icon->setFixedSize(32, 32);
    m_icon->setAlignment(Qt::AlignTop);
    lay->addWidget(m_icon, 0, Qt::AlignTop);

    auto *middle = new QVBoxLayout;
    middle->setSpacing(4);
    auto *titleRow = new QHBoxLayout;
    m_title = new QLabel(this);
    m_title->setObjectName(QStringLiteral("RowTitle"));
    titleRow->addWidget(m_title);
    m_detail = new QLabel(this);
    m_detail->setObjectName(QStringLiteral("RowDetail"));
    titleRow->addWidget(m_detail, 1);

    if (m_node.kind == NodeKind::CaptureStream) {
        m_combo = new QComboBox(this);
        m_combo->setMinimumWidth(200);
        m_combo->setToolTip(tr("Record from"));
        connect(m_combo, &QComboBox::activated, this, [this](int index) {
            const NodeId target = m_combo->itemData(index).toULongLong();
            if (m_ctx.backend && target != InvalidNode)
                m_ctx.backend->moveStream(m_id, target);
        });
        titleRow->addWidget(m_combo);
    } else {
        m_target = new QToolButton(this);
        m_target->setObjectName(QStringLiteral("TargetButton"));
        m_target->setPopupMode(QToolButton::InstantPopup);
        m_target->setToolButtonStyle(Qt::ToolButtonTextOnly);
        m_target->setMinimumWidth(180);
        auto *menu = new QMenu(m_target);
        connect(menu, &QMenu::aboutToShow, this, [this, menu] { fillTargetMenu(menu); });
        m_target->setMenu(menu);
        titleRow->addWidget(m_target);
    }
    if (m_node.isDevice()) {
        m_default = new QPushButton(QStringLiteral("★"), this);
        m_default->setObjectName(QStringLiteral("DefaultButton"));
        m_default->setCheckable(true);
        m_default->setFixedWidth(32);
        connect(m_default, &QPushButton::clicked, this, [this] {
            if (m_ctx.backend)
                m_ctx.backend->setDefault(m_id);
            refresh();
        });
        titleRow->addWidget(m_default);
    }
    middle->addLayout(titleRow);

    auto *volRow = new QHBoxLayout;
    volRow->setSpacing(8);
    m_mute = new QPushButton(tr("Mute"), this);
    m_mute->setObjectName(QStringLiteral("MuteButton"));
    m_mute->setCheckable(true);
    m_mute->setMinimumWidth(70);
    connect(m_mute, &QPushButton::toggled, this, [this](bool on) {
        if (!m_updating && m_ctx.backend)
            m_ctx.backend->setMute(m_id, on);
    });
    volRow->addWidget(m_mute);
    m_slider = new QSlider(Qt::Horizontal, this);
    m_slider->setObjectName(QStringLiteral("HFader"));
    m_slider->setRange(0, AppSettings::instance()->maxVolume());
    m_slider->setPageStep(5);
    connect(m_slider, &QSlider::valueChanged, this, [this](int v) {
        m_value->setText(QStringLiteral("%1%").arg(v));
        if (!m_updating && m_ctx.backend)
            m_ctx.backend->setVolume(m_id, v / 100.0);
    });
    volRow->addWidget(m_slider, 1);
    m_value = new QLabel(this);
    m_value->setObjectName(QStringLiteral("ValueLabel"));
    m_value->setMinimumWidth(48);
    m_value->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    volRow->addWidget(m_value);
    middle->addLayout(volRow);

    m_meter = new VuMeter(Qt::Horizontal, this);
    m_meter->setFixedHeight(8);
    middle->addWidget(m_meter);
    lay->addLayout(middle, 1);

    refresh();
}

void NodeRow::refresh()
{
    if (!m_ctx.backend || !m_ctx.backend->hasNode(m_id))
        return;
    m_node = m_ctx.backend->node(m_id);
    m_updating = true;
    m_icon->setPixmap(Mixer::icon(m_node).pixmap(32, 32));
    QString title = m_node.displayName();
    const QString tag = m_node.isDevice() ? Mixer::busLabelFor(m_ctx.backend, m_node.name) : QString();
    if (!tag.isEmpty())
        title = QStringLiteral("[%1]  %2").arg(tag, title);
    m_title->setText(title);
    const QString detail = m_node.isStream() ? m_node.detail() : Mixer::kindLabel(m_node);
    m_detail->setText(m_detail->fontMetrics().elidedText(detail, Qt::ElideRight, 320));
    m_detail->setToolTip(m_node.detail());

    const int maxVol = AppSettings::instance()->maxVolume();
    if (m_slider->maximum() != maxVol)
        m_slider->setMaximum(maxVol);
    m_slider->setEnabled(!m_node.volumes.isEmpty());
    if (!m_slider->isSliderDown())
        m_slider->setValue(int(std::lround(m_node.volume() * 100.0)));
    m_value->setText(Mixer::volumeText(m_node));
    m_mute->setChecked(m_node.muted);
    m_mute->setText(m_node.muted ? tr("Muted") : tr("Mute"));
    m_meter->setActive(!m_node.muted);

    if (m_default) {
        const bool isDef = m_ctx.backend->isDefault(m_node);
        m_default->setChecked(isDef);
        m_default->setToolTip(isDef ? tr("This is the default device") : tr("Make this the default device"));
    }
    if (m_combo) {
        QSignalBlocker block(m_combo);
        m_combo->clear();
        int current = -1;
        for (const AudioNode &n : m_ctx.backend->nodes()) {
            if (n.hidden || !n.isDevice())
                continue;
            const QString label = n.kind == NodeKind::Sink ? tr("Monitor of %1").arg(n.displayName())
                                                           : n.displayName();
            m_combo->addItem(Mixer::icon(n), label, QVariant::fromValue<qulonglong>(n.id));
            if (n.id == m_node.target)
                current = m_combo->count() - 1;
        }
        m_combo->setCurrentIndex(current);
    }
    updateTargetText();
    m_updating = false;
}

void NodeRow::updateTargetText()
{
    if (!m_target || !m_ctx.backend)
        return;
    if (m_node.kind == NodeKind::PlaybackStream) {
        QStringList names;
        for (NodeId t : m_ctx.backend->streamTargets(m_id)) {
            if (m_ctx.backend->hasNode(t))
                names << m_ctx.backend->node(t).displayName();
        }
        const QString text = names.isEmpty() ? tr("No output") : names.join(QStringLiteral(" + "));
        m_target->setText(m_target->fontMetrics().elidedText(text, Qt::ElideRight, 260));
        m_target->setToolTip(tr("Outputs: %1").arg(text));
    } else {
        int count = 0;
        for (const Route &r : m_ctx.backend->routes()) {
            if (r.from == m_node.name)
                ++count;
        }
        m_target->setText(count ? tr("Sends: %1").arg(count) : tr("Send to..."));
        m_target->setToolTip(tr("Route this device into other outputs or virtual microphones"));
    }
}

void NodeRow::fillTargetMenu(QMenu *menu)
{
    menu->clear();
    if (!m_ctx.backend)
        return;
    const auto buses = Mixer::buses(m_ctx.backend);
    if (m_node.kind == NodeKind::PlaybackStream) {
        menu->addSection(tr("Play on"));
        const auto targets = m_ctx.backend->streamTargets(m_id);
        for (const BusInfo &b : buses) {
            if (b.kind != NodeKind::Sink)
                continue;
            QAction *a = menu->addAction(QStringLiteral("%1  %2").arg(b.label, b.title));
            a->setCheckable(true);
            a->setChecked(targets.contains(b.id));
            connect(a, &QAction::toggled, this, [this, id = b.id](bool on) {
                Mixer::setStreamTarget(m_ctx, m_id, id, on);
            });
        }
        return;
    }
    menu->addSection(tr("Send to"));
    for (const BusInfo &b : buses) {
        if (b.id == m_id)
            continue;
        QAction *a = menu->addAction(QStringLiteral("%1  %2").arg(b.label, b.title));
        a->setCheckable(true);
        a->setChecked(Mixer::isRouted(m_ctx, m_node.name, b.name));
        connect(a, &QAction::toggled, this, [this, name = b.name](bool on) {
            Mixer::setRouted(m_ctx, m_node.name, name, on);
        });
    }
    menu->addSeparator();
    Mixer::fillDeviceMenu(menu, m_node, m_ctx, window());
}

void NodeRow::tickMeter()
{
    if (m_ctx.backend)
        m_meter->setLevel(m_ctx.backend->peak(m_id));
}

void NodeRow::contextMenuEvent(QContextMenuEvent *event)
{
    if (!m_node.isDevice()) {
        QFrame::contextMenuEvent(event);
        return;
    }
    QMenu menu(this);
    Mixer::fillDeviceMenu(&menu, m_node, m_ctx, window());
    menu.exec(event->globalPos());
}

// ---------------------------------------------------------------------------

ListView::ListView(const MixerContext &ctx, QWidget *parent)
    : QWidget(parent)
    , m_ctx(ctx)
{
    setObjectName(QStringLiteral("ListView"));
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(8, 8, 8, 8);
    m_tabs = new QTabWidget(this);
    m_tabs->setObjectName(QStringLiteral("ListTabs"));
    lay->addWidget(m_tabs);

    m_playback = makePage(tr("Playback"), QIcon::fromTheme(QStringLiteral("media-playback-start")));
    m_recording = makePage(tr("Recording"), QIcon::fromTheme(QStringLiteral("media-record")));
    m_outputs = makePage(tr("Output devices"), QIcon::fromTheme(QStringLiteral("audio-speakers")));
    m_inputs = makePage(tr("Input devices"), QIcon::fromTheme(QStringLiteral("audio-input-microphone")));

    m_syncTimer.setSingleShot(true);
    m_syncTimer.setInterval(30);
    connect(&m_syncTimer, &QTimer::timeout, this, &ListView::sync);

    if (AudioBackend *b = m_ctx.backend) {
        connect(b, &AudioBackend::nodeAdded, this, &ListView::scheduleSync);
        connect(b, &AudioBackend::nodeRemoved, this, &ListView::scheduleSync);
        connect(b, &AudioBackend::routesChanged, this, &ListView::scheduleSync);
        connect(b, &AudioBackend::defaultsChanged, this, &ListView::scheduleSync);
        connect(b, &AudioBackend::streamTargetsChanged, this, &ListView::scheduleSync);
        connect(b, &AudioBackend::nodeChanged, this, [this](const AudioNode &n) {
            if (NodeRow *r = m_rows.value(n.id))
                r->refresh();
            const QString sig = n.displayName() + QString::number(n.hidden) + QString::number(n.isVirtual);
            if (m_nodeSigs.value(n.id) != sig) {
                m_nodeSigs.insert(n.id, sig);
                scheduleSync();
            }
        });
    }
    sync();
}

ListView::Page ListView::makePage(const QString &title, const QIcon &icon)
{
    Page p;
    auto *scroll = new QScrollArea(m_tabs);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    p.host = new QWidget;
    p.host->setObjectName(QStringLiteral("ListPage"));
    p.rows = new QVBoxLayout(p.host);
    p.rows->setContentsMargins(6, 6, 6, 6);
    p.rows->setSpacing(6);
    p.empty = new QLabel(tr("Nothing here yet"), p.host);
    p.empty->setObjectName(QStringLiteral("EmptyLabel"));
    p.empty->setAlignment(Qt::AlignCenter);
    p.rows->addWidget(p.empty);
    p.rows->addStretch(1);
    scroll->setWidget(p.host);
    m_tabs->addTab(scroll, icon, title);
    return p;
}

ListView::Page *ListView::pageFor(const AudioNode &n)
{
    switch (n.kind) {
    case NodeKind::PlaybackStream: return &m_playback;
    case NodeKind::CaptureStream: return &m_recording;
    case NodeKind::Sink: return &m_outputs;
    case NodeKind::Source: return &m_inputs;
    }
    return nullptr;
}

void ListView::scheduleSync()
{
    m_syncTimer.start();
}

void ListView::sync()
{
    if (!m_ctx.backend)
        return;
    const auto &nodes = m_ctx.backend->nodes();
    for (auto it = m_rows.begin(); it != m_rows.end();) {
        const auto n = nodes.constFind(it.key());
        if (n == nodes.cend() || n->hidden) {
            it.value()->deleteLater();
            it = m_rows.erase(it);
        } else {
            ++it;
        }
    }
    QHash<Page *, QList<AudioNode>> grouped;
    for (const AudioNode &n : nodes) {
        if (!n.hidden)
            grouped[pageFor(n)].append(n);
    }
    for (Page *p : {&m_playback, &m_recording, &m_outputs, &m_inputs}) {
        QList<AudioNode> list = grouped.value(p);
        std::sort(list.begin(), list.end(), [](const AudioNode &a, const AudioNode &b) {
            if (a.isVirtual != b.isVirtual)
                return !a.isVirtual;
            return a.id < b.id;
        });
        QStringList order;
        for (const AudioNode &n : list) {
            order << QString::number(n.id);
            NodeRow *row = m_rows.value(n.id);
            if (!row) {
                row = new NodeRow(m_ctx, n.id, p->host);
                m_rows.insert(n.id, row);
            } else {
                row->refresh();
            }
        }
        if (order != p->order) {
            for (const AudioNode &n : list)
                p->rows->removeWidget(m_rows.value(n.id));
            int i = 1; // after the "empty" label
            for (const AudioNode &n : list)
                p->rows->insertWidget(i++, m_rows.value(n.id));
            p->order = order;
        }
        p->empty->setVisible(list.isEmpty());
    }
}

void ListView::tickMeters()
{
    for (NodeRow *r : std::as_const(m_rows))
        r->tickMeter();
}
