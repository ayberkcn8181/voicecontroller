#include "StripView.h"

#include "ChannelStrip.h"
#include "core/AudioBackend.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QScrollArea>
#include <QVBoxLayout>

#include <algorithm>

StripView::StripView(const MixerContext &ctx, QWidget *parent)
    : QWidget(parent)
    , m_ctx(ctx)
{
    setObjectName(QStringLiteral("StripView"));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    m_scroll = new QScrollArea(this);
    m_scroll->setObjectName(QStringLiteral("StripScroll"));
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    outer->addWidget(m_scroll);

    m_content = new QWidget;
    m_content->setObjectName(QStringLiteral("StripContent"));
    auto *row = new QHBoxLayout(m_content);
    row->setContentsMargins(10, 10, 10, 10);
    row->setSpacing(10);

    m_inputs = makeSection(tr("Inputs"), QStringLiteral("SectionInputs"));
    m_apps = makeSection(tr("Applications"), QStringLiteral("SectionApps"));
    m_recording = makeSection(tr("Recording"), QStringLiteral("SectionRecording"));
    m_outputs = makeSection(tr("Outputs"), QStringLiteral("SectionOutputs"));
    for (Section *s : {&m_inputs, &m_apps, &m_recording, &m_outputs})
        row->addWidget(s->frame);
    row->addStretch(1);
    m_scroll->setWidget(m_content);

    m_syncTimer.setSingleShot(true);
    m_syncTimer.setInterval(30);
    connect(&m_syncTimer, &QTimer::timeout, this, &StripView::sync);

    if (AudioBackend *b = m_ctx.backend) {
        connect(b, &AudioBackend::nodeAdded, this, &StripView::scheduleSync);
        connect(b, &AudioBackend::nodeRemoved, this, &StripView::scheduleSync);
        connect(b, &AudioBackend::routesChanged, this, &StripView::scheduleSync);
        connect(b, &AudioBackend::defaultsChanged, this, &StripView::scheduleSync);
        connect(b, &AudioBackend::streamTargetsChanged, this, &StripView::scheduleSync);
        connect(b, &AudioBackend::nodeChanged, this, [this](const AudioNode &n) {
            if (ChannelStrip *s = m_strips.value(n.id))
                s->refresh();
            // Names / visibility changes affect the routing buttons of every
            // strip, so do a full sync only then.
            const QString sig = n.displayName() + QString::number(n.hidden) + QString::number(n.isVirtual);
            if (m_nodeSigs.value(n.id) != sig) {
                m_nodeSigs.insert(n.id, sig);
                scheduleSync();
            }
        });
    }
    sync();
}

StripView::Section StripView::makeSection(const QString &title, const QString &objectName)
{
    Section s;
    s.frame = new QFrame(m_content);
    s.frame->setObjectName(QStringLiteral("SectionFrame"));
    s.frame->setProperty("section", objectName);
    auto *v = new QVBoxLayout(s.frame);
    v->setContentsMargins(8, 6, 8, 8);
    v->setSpacing(6);
    s.title = new QLabel(title, s.frame);
    s.title->setObjectName(QStringLiteral("SectionTitle"));
    v->addWidget(s.title);
    auto *stripsHost = new QWidget(s.frame);
    s.strips = new QHBoxLayout(stripsHost);
    s.strips->setContentsMargins(0, 0, 0, 0);
    s.strips->setSpacing(6);
    v->addWidget(stripsHost, 1);
    s.empty = new QLabel(tr("Nothing here yet"), s.frame);
    s.empty->setObjectName(QStringLiteral("EmptyLabel"));
    s.empty->setAlignment(Qt::AlignCenter);
    s.empty->setMinimumWidth(128);
    s.strips->addWidget(s.empty);
    return s;
}

StripView::Section *StripView::sectionFor(const AudioNode &n)
{
    switch (n.kind) {
    case NodeKind::Source: return &m_inputs;
    case NodeKind::PlaybackStream: return &m_apps;
    case NodeKind::CaptureStream: return &m_recording;
    case NodeKind::Sink: return &m_outputs;
    }
    return nullptr;
}

void StripView::scheduleSync()
{
    m_syncTimer.start();
}

void StripView::sync()
{
    if (!m_ctx.backend)
        return;
    const auto &nodes = m_ctx.backend->nodes();

    // Remove strips whose node vanished or became hidden.
    for (auto it = m_strips.begin(); it != m_strips.end();) {
        const auto n = nodes.constFind(it.key());
        if (n == nodes.cend() || n->hidden) {
            it.value()->deleteLater();
            it = m_strips.erase(it);
        } else {
            ++it;
        }
    }

    QHash<Section *, QList<AudioNode>> grouped;
    for (const AudioNode &n : nodes) {
        if (n.hidden)
            continue;
        grouped[sectionFor(n)].append(n);
    }

    for (Section *s : {&m_inputs, &m_apps, &m_recording, &m_outputs}) {
        QList<AudioNode> list = grouped.value(s);
        // Hardware first, then virtual; stable by id.
        std::sort(list.begin(), list.end(), [](const AudioNode &a, const AudioNode &b) {
            if (a.isVirtual != b.isVirtual)
                return !a.isVirtual;
            return a.id < b.id;
        });
        QStringList order;
        for (const AudioNode &n : list) {
            order << QString::number(n.id);
            ChannelStrip *strip = m_strips.value(n.id);
            if (!strip) {
                strip = new ChannelStrip(m_ctx, n.id, s->strips->parentWidget());
                m_strips.insert(n.id, strip);
            } else {
                strip->refresh();
            }
        }
        if (order != s->order) {
            for (const AudioNode &n : list)
                s->strips->removeWidget(m_strips.value(n.id));
            int i = 0;
            for (const AudioNode &n : list)
                s->strips->insertWidget(i++, m_strips.value(n.id));
            s->order = order;
        }
        s->empty->setVisible(list.isEmpty());
        const bool optional = s == &m_recording;
        s->frame->setVisible(!(optional && list.isEmpty()));
    }
}

void StripView::tickMeters()
{
    for (ChannelStrip *s : std::as_const(m_strips))
        s->tickMeter();
}
