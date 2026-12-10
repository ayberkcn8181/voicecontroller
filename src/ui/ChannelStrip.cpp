#include "ChannelStrip.h"

#include "VuMeter.h"
#include "core/AppSettings.h"
#include "core/AudioBackend.h"

#include <QComboBox>
#include <QContextMenuEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

#include <cmath>

namespace {

// Breaks `text` into at most two lines that fit `width`, eliding the rest.
QString elideTwoLines(const QString &text, const QFontMetrics &fm, int width)
{
    if (fm.horizontalAdvance(text) <= width)
        return text;
    const QStringList words = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    QString first;
    int i = 0;
    for (; i < words.size(); ++i) {
        const QString candidate = first.isEmpty() ? words[i] : first + QLatin1Char(' ') + words[i];
        if (fm.horizontalAdvance(candidate) > width)
            break;
        first = candidate;
    }
    if (first.isEmpty())
        return fm.elidedText(text, Qt::ElideRight, width);
    return first + QLatin1Char('\n') + fm.elidedText(words.mid(i).join(QLatin1Char(' ')), Qt::ElideRight, width);
}

} // namespace

ChannelStrip::ChannelStrip(const MixerContext &ctx, NodeId id, QWidget *parent)
    : QFrame(parent)
    , m_ctx(ctx)
    , m_id(id)
{
    setObjectName(QStringLiteral("ChannelStrip"));
    setFrameShape(QFrame::StyledPanel);
    setFixedWidth(128);
    m_node = ctx.backend ? ctx.backend->node(id) : AudioNode{};
    setProperty("kind", int(m_node.kind));

    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(6, 6, 6, 6);
    lay->setSpacing(5);

    // Header -----------------------------------------------------------
    auto *header = new QWidget(this);
    header->setObjectName(QStringLiteral("StripHeader"));
    auto *hl = new QHBoxLayout(header);
    hl->setContentsMargins(0, 0, 0, 0);
    hl->setSpacing(4);
    m_icon = new QLabel(header);
    m_icon->setFixedSize(20, 20);
    hl->addWidget(m_icon);
    m_tag = new QLabel(header);
    m_tag->setObjectName(QStringLiteral("StripTag"));
    m_tag->setAlignment(Qt::AlignCenter);
    hl->addStretch(1);
    hl->addWidget(m_tag);
    if (m_node.isDevice()) {
        m_menuButton = new QToolButton(header);
        m_menuButton->setObjectName(QStringLiteral("StripMenuButton"));
        m_menuButton->setText(QStringLiteral("⋯"));
        m_menuButton->setToolTip(tr("More actions"));
        m_menuButton->setAutoRaise(true);
        connect(m_menuButton, &QToolButton::clicked, this, [this] {
            QMenu menu(this);
            Mixer::fillDeviceMenu(&menu, m_node, m_ctx, window());
            menu.exec(m_menuButton->mapToGlobal(QPoint(0, m_menuButton->height())));
        });
        hl->addWidget(m_menuButton);
    }
    lay->addWidget(header);

    m_title = new QLabel(this);
    m_title->setObjectName(QStringLiteral("StripTitle"));
    m_title->setWordWrap(false);
    m_title->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
    m_title->setMinimumHeight(m_title->fontMetrics().lineSpacing() * 2 + 2);
    m_title->setMaximumHeight(m_title->fontMetrics().lineSpacing() * 2 + 6);
    lay->addWidget(m_title);

    m_subtitle = new QLabel(this);
    m_subtitle->setObjectName(QStringLiteral("StripSubtitle"));
    m_subtitle->setAlignment(Qt::AlignHCenter);
    lay->addWidget(m_subtitle);

    // Routing ------------------------------------------------------------
    if (m_node.kind == NodeKind::CaptureStream) {
        m_combo = new QComboBox(this);
        m_combo->setObjectName(QStringLiteral("StripCombo"));
        m_combo->setToolTip(tr("Record from"));
        connect(m_combo, &QComboBox::activated, this, [this](int index) {
            const NodeId target = m_combo->itemData(index).toULongLong();
            if (m_ctx.backend && target != InvalidNode)
                m_ctx.backend->moveStream(m_id, target);
        });
        lay->addWidget(m_combo);
        m_busBox = new QWidget(this);
        m_busBox->hide();
    } else {
        m_busBox = new QWidget(this);
        m_busBox->setObjectName(QStringLiteral("BusBox"));
        lay->addWidget(m_busBox);
    }
    m_busGrid = new QGridLayout(m_busBox);
    m_busGrid->setContentsMargins(0, 0, 0, 0);
    m_busGrid->setSpacing(3);

    // Fader + meter ------------------------------------------------------
    auto *faderRow = new QHBoxLayout;
    faderRow->setSpacing(6);
    faderRow->addStretch(1);
    m_fader = new QSlider(Qt::Vertical, this);
    m_fader->setObjectName(QStringLiteral("Fader"));
    m_fader->setRange(0, AppSettings::instance()->maxVolume());
    m_fader->setPageStep(5);
    m_fader->setSingleStep(1);
    m_fader->setMinimumHeight(170);
    m_fader->setToolTip(tr("Volume"));
    faderRow->addWidget(m_fader);
    m_meter = new VuMeter(Qt::Vertical, this);
    m_meter->setFixedWidth(12);
    faderRow->addWidget(m_meter);
    faderRow->addStretch(1);
    lay->addLayout(faderRow, 1);

    connect(m_fader, &QSlider::valueChanged, this, [this](int v) {
        m_value->setText(QStringLiteral("%1%").arg(v));
        if (!m_updating && m_ctx.backend)
            m_ctx.backend->setVolume(m_id, v / 100.0);
    });

    m_value = new QLabel(this);
    m_value->setObjectName(QStringLiteral("ValueLabel"));
    m_value->setAlignment(Qt::AlignCenter);
    lay->addWidget(m_value);

    // Buttons --------------------------------------------------------------
    auto *buttons = new QHBoxLayout;
    buttons->setSpacing(4);
    m_mute = new QPushButton(tr("Mute"), this);
    m_mute->setObjectName(QStringLiteral("MuteButton"));
    m_mute->setCheckable(true);
    m_mute->setToolTip(tr("Mute"));
    connect(m_mute, &QPushButton::toggled, this, [this](bool on) {
        if (!m_updating && m_ctx.backend)
            m_ctx.backend->setMute(m_id, on);
    });
    buttons->addWidget(m_mute);
    if (m_node.isDevice()) {
        m_default = new QPushButton(QStringLiteral("★"), this);
        m_default->setObjectName(QStringLiteral("DefaultButton"));
        m_default->setCheckable(true);
        m_default->setToolTip(tr("Default device"));
        m_default->setFixedWidth(30);
        connect(m_default, &QPushButton::clicked, this, [this] {
            if (m_ctx.backend)
                m_ctx.backend->setDefault(m_id);
            refresh();
        });
        buttons->addWidget(m_default);
    }
    lay->addLayout(buttons);

    refresh();
}

void ChannelStrip::refresh()
{
    if (!m_ctx.backend || !m_ctx.backend->hasNode(m_id))
        return;
    m_node = m_ctx.backend->node(m_id);
    m_updating = true;

    m_icon->setPixmap(Mixer::icon(m_node).pixmap(20, 20));
    const QString title = m_node.displayName();
    m_title->ensurePolished();
    m_title->setText(elideTwoLines(title, m_title->fontMetrics(), width() - 16));
    setToolTip(m_node.detail().isEmpty() ? title : title + QLatin1Char('\n') + m_node.detail());
    m_subtitle->setText(Mixer::kindLabel(m_node));

    const QString tag = m_node.isDevice() ? Mixer::busLabelFor(m_ctx.backend, m_node.name) : QString();
    m_tag->setText(tag);
    m_tag->setVisible(!tag.isEmpty());

    const int maxVol = AppSettings::instance()->maxVolume();
    if (m_fader->maximum() != maxVol)
        m_fader->setMaximum(maxVol);
    m_fader->setEnabled(!m_node.volumes.isEmpty());
    if (!m_fader->isSliderDown())
        m_fader->setValue(int(std::lround(m_node.volume() * 100.0)));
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
        rebuildCombo();
    } else {
        QList<BusInfo> all = Mixer::buses(m_ctx.backend);
        QList<BusInfo> relevant;
        for (const BusInfo &b : all) {
            if (b.id == m_id)
                continue;
            if (m_node.kind == NodeKind::PlaybackStream && b.kind != NodeKind::Sink)
                continue;
            relevant.append(b);
        }
        rebuildBuses(relevant);
        updateBusStates();
    }
    m_updating = false;
}

void ChannelStrip::rebuildBuses(const QList<BusInfo> &buses)
{
    QStringList sig;
    for (const BusInfo &b : buses)
        sig << QString::number(b.id) + b.label + b.title;
    const QString signature = sig.join(QLatin1Char('|'));
    if (signature == m_busSignature)
        return;
    m_busSignature = signature;

    for (QPushButton *b : std::as_const(m_busButtons))
        b->deleteLater();
    m_busButtons.clear();
    m_busNames.clear();

    int i = 0;
    for (const BusInfo &bus : buses) {
        auto *btn = new QPushButton(bus.label, m_busBox);
        btn->setObjectName(QStringLiteral("BusButton"));
        btn->setProperty("hardware", bus.hardware);
        btn->setCheckable(true);
        btn->setFixedHeight(22);
        btn->setMinimumWidth(30);
        const QString verb = m_node.kind == NodeKind::PlaybackStream ? tr("Play on") : tr("Send to");
        btn->setToolTip(QStringLiteral("%1: %2").arg(verb, bus.title));
        const NodeId busId = bus.id;
        const QString busName = bus.name;
        connect(btn, &QPushButton::toggled, this, [this, busId, busName](bool on) {
            if (!m_updating)
                onBusToggled(busId, busName, on);
        });
        m_busGrid->addWidget(btn, i / 3, i % 3);
        m_busButtons.insert(bus.id, btn);
        m_busNames.insert(bus.id, bus.name);
        ++i;
    }
    m_busBox->setVisible(!buses.isEmpty());
}

void ChannelStrip::updateBusStates()
{
    if (!m_ctx.backend)
        return;
    const bool wasUpdating = m_updating;
    m_updating = true;
    if (m_node.kind == NodeKind::PlaybackStream) {
        const auto targets = m_ctx.backend->streamTargets(m_id);
        for (auto it = m_busButtons.cbegin(); it != m_busButtons.cend(); ++it)
            it.value()->setChecked(targets.contains(it.key()));
    } else {
        for (auto it = m_busButtons.cbegin(); it != m_busButtons.cend(); ++it)
            it.value()->setChecked(Mixer::isRouted(m_ctx, m_node.name, m_busNames.value(it.key())));
    }
    m_updating = wasUpdating;
}

void ChannelStrip::rebuildCombo()
{
    QSignalBlocker block(m_combo);
    m_combo->clear();
    int current = -1;
    for (const AudioNode &n : m_ctx.backend->nodes()) {
        if (n.hidden || !n.isDevice())
            continue;
        const QString label = n.kind == NodeKind::Sink ? tr("Monitor of %1").arg(n.displayName()) : n.displayName();
        m_combo->addItem(Mixer::icon(n), label, QVariant::fromValue<qulonglong>(n.id));
        if (n.id == m_node.target)
            current = m_combo->count() - 1;
    }
    m_combo->setCurrentIndex(current);
}

void ChannelStrip::onBusToggled(NodeId bus, const QString &busName, bool on)
{
    if (m_node.kind == NodeKind::PlaybackStream) {
        if (!Mixer::setStreamTarget(m_ctx, m_id, bus, on)) {
            // At least one output has to stay selected.
            m_updating = true;
            if (QPushButton *b = m_busButtons.value(bus))
                b->setChecked(true);
            m_updating = false;
        }
        return;
    }
    Mixer::setRouted(m_ctx, m_node.name, busName, on);
}

void ChannelStrip::tickMeter()
{
    if (m_ctx.backend)
        m_meter->setLevel(m_ctx.backend->peak(m_id));
}

void ChannelStrip::contextMenuEvent(QContextMenuEvent *event)
{
    if (!m_node.isDevice()) {
        QFrame::contextMenuEvent(event);
        return;
    }
    QMenu menu(this);
    Mixer::fillDeviceMenu(&menu, m_node, m_ctx, window());
    menu.exec(event->globalPos());
}
