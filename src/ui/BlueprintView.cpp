#include "BlueprintView.h"

#include "ThemeManager.h"
#include "VirtualDeviceDialog.h"
#include "VuMeter.h"
#include "core/AppSettings.h"
#include "core/AudioBackend.h"

#include <QGraphicsPathItem>
#include <QGraphicsScene>
#include <QGraphicsSceneContextMenuEvent>
#include <QGraphicsSceneHoverEvent>
#include <QGraphicsSceneMouseEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QMenu>
#include <QPainter>
#include <QPainterPathStroker>
#include <QPushButton>
#include <QScrollBar>
#include <QStyle>
#include <QStyleOptionGraphicsItem>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

constexpr qreal kPinRadius = 6.0;
constexpr qreal kColumnWidth = 330.0;
constexpr qreal kRowGap = 26.0;
constexpr qreal kGrid = 10.0;

ThemeManager::GraphLook look()
{
    return ThemeManager::instance()->graphLook();
}

// Classic Windows 3D bevel.
void bevel(QPainter *p, const QRectF &r, const QColor &tl, const QColor &br)
{
    p->setPen(QPen(tl, 1));
    p->drawLine(r.topLeft(), r.topRight());
    p->drawLine(r.topLeft(), r.bottomLeft());
    p->setPen(QPen(br, 1));
    p->drawLine(r.bottomLeft(), r.bottomRight());
    p->drawLine(r.topRight(), r.bottomRight());
}

QString wireKey(char type, NodeId from, NodeId to)
{
    return QStringLiteral("%1:%2>%3").arg(QLatin1Char(type)).arg(from).arg(to);
}

} // namespace

// ===========================================================================
// BlueprintNode
// ===========================================================================

BlueprintNode::BlueprintNode(BlueprintView *view, const AudioNode &node)
    : m_view(view)
    , m_node(node)
{
    setFlags(ItemIsMovable | ItemIsSelectable | ItemSendsGeometryChanges);
    setAcceptHoverEvents(true);
    setCacheMode(NoCache);
    setZValue(1);
}

QString BlueprintNode::positionKey() const
{
    switch (m_node.kind) {
    case NodeKind::PlaybackStream:
        return QStringLiteral("p:") + m_node.displayName();
    case NodeKind::CaptureStream:
        return QStringLiteral("c:") + m_node.displayName();
    default:
        return QStringLiteral("d:") + m_node.name;
    }
}

void BlueprintNode::setAudioNode(const AudioNode &node, bool isDefault, const QString &busLabel, bool canReceive)
{
    m_node = node;
    m_isDefault = isDefault;
    m_busLabel = busLabel;
    m_canReceive = canReceive;
    m_hasOutput = node.kind != NodeKind::CaptureStream;
    m_hasInput = node.kind == NodeKind::Sink || node.kind == NodeKind::CaptureStream
                 || (node.kind == NodeKind::Source && canReceive);

    QString tip = node.displayName();
    if (!node.detail().isEmpty())
        tip += QLatin1Char('\n') + node.detail();
    setToolTip(tip);
    update();
}

void BlueprintNode::setPeak(float linear)
{
    m_rawPeak = m_node.muted ? 0.0f : linear;
    const double target = VuMeter::toPosition(m_rawPeak);
    const double before = m_meter;
    m_meter = target >= m_meter ? target : std::max(target, m_meter - 0.035);
    if (std::abs(before - m_meter) > 0.002)
        update(QRectF(0, Height - 18, Width, 18));
}

QColor BlueprintNode::accent() const
{
    const auto l = look();
    switch (m_node.kind) {
    case NodeKind::PlaybackStream: return l.app;
    case NodeKind::CaptureStream: return l.record;
    case NodeKind::Source: return m_node.isVirtual ? l.virtualDevice : l.input;
    case NodeKind::Sink: return m_node.isVirtual ? l.virtualDevice : l.output;
    }
    return l.app;
}

QPointF BlueprintNode::inputPin() const
{
    return mapToScene(QPointF(0, HeaderHeight / 2));
}

QPointF BlueprintNode::outputPin() const
{
    return mapToScene(QPointF(Width, HeaderHeight / 2));
}

void BlueprintNode::setHighlight(int mode)
{
    if (m_highlight == mode)
        return;
    m_highlight = mode;
    update();
}

QRectF BlueprintNode::boundingRect() const
{
    return QRectF(-kPinRadius - 4, -4, Width + 2 * kPinRadius + 8, Height + 8);
}

QRectF BlueprintNode::muteRect() const
{
    return QRectF(10, 54, 26, 17);
}

QRectF BlueprintNode::volumeTrack() const
{
    return QRectF(46, 60, Width - 46 - 56, 6);
}

QRectF BlueprintNode::defaultRect() const
{
    return QRectF(Width - 28, 5, 20, 18);
}

BlueprintNode::Part BlueprintNode::partAt(const QPointF &pos) const
{
    if (m_hasInput && QLineF(pos, QPointF(0, HeaderHeight / 2)).length() <= kPinRadius + 4)
        return Part::InPin;
    if (m_hasOutput && QLineF(pos, QPointF(Width, HeaderHeight / 2)).length() <= kPinRadius + 4)
        return Part::OutPin;
    if (muteRect().contains(pos))
        return Part::Mute;
    if (!m_node.volumes.isEmpty() && volumeTrack().adjusted(-6, -8, 6, 8).contains(pos))
        return Part::Volume;
    if (m_node.isDevice() && defaultRect().contains(pos))
        return Part::Default;
    return Part::None;
}

void BlueprintNode::paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *)
{
    const auto l = look();
    const QColor acc = accent();
    const QRectF r(0, 0, Width, Height);
    p->setRenderHint(QPainter::Antialiasing, !l.bevel);

    // ---- body + header ----------------------------------------------------
    QRectF header;
    if (l.bevel) {
        p->fillRect(r, l.body);
        bevel(p, r.adjusted(0, 0, -1, -1), QColor(0xdf, 0xdf, 0xdf), Qt::black);
        bevel(p, r.adjusted(1, 1, -2, -2), Qt::white, QColor(0x80, 0x80, 0x80));
        header = QRectF(3, 3, Width - 6, HeaderHeight - 6);
        QLinearGradient g(header.topLeft(), header.topRight());
        const bool active = isSelected() || m_highlight;
        g.setColorAt(0, active || m_isDefault ? l.headerTop : QColor(0x80, 0x80, 0x80));
        g.setColorAt(1, active || m_isDefault ? l.headerBottom : QColor(0xb5, 0xb5, 0xb5));
        p->fillRect(header, g);
    } else {
        QPainterPath body;
        body.addRoundedRect(r, l.radius, l.radius);
        if (ThemeManager::instance()->current().startsWith(QLatin1String("modern"))) {
            // soft drop shadow
            p->fillPath(body.translated(0, 3), QColor(0, 0, 0, 45));
        }
        p->fillPath(body, l.body);

        header = QRectF(0, 0, Width, HeaderHeight);
        QPainterPath hp;
        hp.addRoundedRect(header, l.radius, l.radius);
        QPainterPath square;
        square.addRect(QRectF(0, HeaderHeight / 2, Width, HeaderHeight / 2));
        hp = hp.united(square);
        QLinearGradient g = l.headerHorizontal ? QLinearGradient(header.topLeft(), header.topRight())
                                               : QLinearGradient(header.topLeft(), header.bottomLeft());
        g.setColorAt(0, l.headerTop);
        g.setColorAt(1, l.headerBottom);
        p->fillPath(hp, g);
        // Coloured accent line under the header tells the node type apart.
        p->fillRect(QRectF(0, HeaderHeight - 3, Width, 3), acc);

        QPen border(isSelected() ? l.selection : l.bodyBorder, isSelected() ? 2.0 : 1.0);
        p->setPen(border);
        p->setBrush(Qt::NoBrush);
        p->drawPath(body);
    }

    // ---- header contents --------------------------------------------------
    qreal x = header.left() + 8;
    if (l.bevel) {
        p->fillRect(QRectF(x, header.center().y() - 4, 8, 8), acc);
        bevel(p, QRectF(x, header.center().y() - 4, 8, 8), Qt::white, Qt::black);
    } else {
        p->setPen(Qt::NoPen);
        p->setBrush(acc);
        p->drawEllipse(QPointF(x + 4, header.center().y() - (l.bevel ? 0 : 1)), 4, 4);
    }
    x += 14;
    const QIcon icon = Mixer::icon(m_node);
    icon.paint(p, QRect(int(x), int(header.center().y() - 9), 16, 16));
    x += 21;

    QFont titleFont = p->font();
    titleFont.setBold(true);
    p->setFont(titleFont);
    p->setPen(l.headerText);
    const qreal titleRight = m_node.isDevice() ? defaultRect().left() - 4 : header.right() - 8;
    const QRectF titleRect(x, header.top(), titleRight - x, header.height() - (l.bevel ? 0 : 3));
    p->drawText(titleRect, Qt::AlignVCenter | Qt::AlignLeft,
                QFontMetrics(titleFont).elidedText(m_node.displayName(), Qt::ElideRight, int(titleRect.width())));

    if (m_node.isDevice()) {
        p->setPen(m_isDefault ? QColor(0xf5, 0x9e, 0x0b) : QColor(l.headerText.red(), l.headerText.green(),
                                                                   l.headerText.blue(), 90));
        if (m_isDefault && l.bevel)
            p->setPen(QColor(0xff, 0xff, 0x00));
        QFont star = titleFont;
        star.setPointSizeF(titleFont.pointSizeF() + 2);
        p->setFont(star);
        p->drawText(defaultRect(), Qt::AlignCenter, QStringLiteral("★"));
    }

    // ---- subtitle ---------------------------------------------------------
    QFont small = titleFont;
    small.setBold(false);
    small.setPointSizeF(std::max(7.0, titleFont.pointSizeF() - 1));
    p->setFont(small);
    QString sub = Mixer::kindLabel(m_node);
    if (m_node.isStream() && !m_node.detail().isEmpty())
        sub += QStringLiteral(" · ") + m_node.detail();
    qreal subRight = Width - 10;
    if (!m_busLabel.isEmpty()) {
        QFont tagFont = small;
        tagFont.setBold(true);
        const qreal tw = QFontMetrics(tagFont).horizontalAdvance(m_busLabel) + 10;
        const QRectF tag(Width - 10 - tw, HeaderHeight + 6, tw, 16);
        p->setPen(Qt::NoPen);
        p->setBrush(acc);
        if (l.bevel)
            p->fillRect(tag, QColor(0x00, 0x00, 0x80));
        else
            p->drawRoundedRect(tag, 3, 3);
        p->setFont(tagFont);
        p->setPen(Qt::white);
        p->drawText(tag, Qt::AlignCenter, m_busLabel);
        p->setFont(small);
        subRight = tag.left() - 6;
    }
    p->setPen(l.subText);
    const QRectF subRect(10, HeaderHeight + 4, subRight - 10, 20);
    p->drawText(subRect, Qt::AlignVCenter | Qt::AlignLeft,
                QFontMetrics(small).elidedText(sub, Qt::ElideRight, int(subRect.width())));

    // ---- mute button ------------------------------------------------------
    const QRectF mr = muteRect();
    if (l.bevel) {
        p->fillRect(mr, m_node.muted ? QColor(0x80, 0x00, 0x00) : l.body);
        bevel(p, mr.adjusted(0, 0, -1, -1), m_node.muted ? Qt::black : Qt::white, m_node.muted ? Qt::white : Qt::black);
    } else {
        p->setPen(QPen(m_node.muted ? QColor(0xe1, 0x1d, 0x48) : l.bodyBorder, 1));
        p->setBrush(m_node.muted ? QColor(0xe1, 0x1d, 0x48) : l.track);
        p->drawRoundedRect(mr, 4, 4);
    }
    QFont mf = small;
    mf.setBold(true);
    p->setFont(mf);
    p->setPen(m_node.muted ? Qt::white : l.text);
    p->drawText(mr, Qt::AlignCenter, QStringLiteral("M"));

    // ---- volume -----------------------------------------------------------
    const int maxVol = AppSettings::instance()->maxVolume();
    const double vol = m_drag == Drag::Volume ? m_dragVolume : m_node.volume();
    const double frac = std::clamp(vol * 100.0 / maxVol, 0.0, 1.0);
    const QRectF track = volumeTrack();
    if (l.bevel) {
        p->fillRect(track, Qt::white);
        bevel(p, track.adjusted(0, 0, -1, -1), QColor(0x80, 0x80, 0x80), Qt::white);
        p->fillRect(QRectF(track.left() + 1, track.top() + 1, (track.width() - 2) * frac, track.height() - 2),
                    QColor(0x00, 0x00, 0x80));
        const QRectF knob(track.left() + track.width() * frac - 4, track.center().y() - 8, 8, 16);
        p->fillRect(knob, l.body);
        bevel(p, knob, Qt::white, Qt::black);
    } else {
        p->setPen(Qt::NoPen);
        p->setBrush(l.track);
        p->drawRoundedRect(track, 3, 3);
        if (!m_node.volumes.isEmpty()) {
            p->setBrush(m_node.muted ? l.subText : acc);
            p->drawRoundedRect(QRectF(track.left(), track.top(), track.width() * frac, track.height()), 3, 3);
            // 100 % marker
            const qreal hundred = track.left() + track.width() * std::min(1.0, 100.0 / maxVol);
            p->fillRect(QRectF(hundred - 0.5, track.top() - 3, 1, track.height() + 6), l.subText);
            p->setPen(QPen(acc, 2));
            p->setBrush(l.body);
            p->drawEllipse(QPointF(track.left() + track.width() * frac, track.center().y()), 6, 6);
        }
    }
    p->setFont(mf);
    p->setPen(l.text);
    p->drawText(QRectF(Width - 52, 52, 42, 22), Qt::AlignVCenter | Qt::AlignRight,
                m_node.volumes.isEmpty() ? QStringLiteral("—")
                                         : QStringLiteral("%1%").arg(int(std::lround(vol * 100.0))));

    // ---- level meter ------------------------------------------------------
    const QRectF meter(10, Height - 15, Width - 20, 6);
    if (l.bevel) {
        p->fillRect(meter, Qt::black);
        const int segs = int(meter.width() / 5);
        const int lit = int(std::round(m_meter * segs));
        for (int i = 0; i < segs; ++i) {
            const double pos = double(i + 1) / segs;
            QColor c = pos > 0.93 ? QColor(0xff, 0, 0) : pos > 0.75 ? QColor(0xff, 0xff, 0) : QColor(0, 0xc0, 0);
            if (i >= lit)
                c = c.darker(450);
            p->fillRect(QRectF(meter.left() + i * 5 + 1, meter.top() + 1, 4, meter.height() - 2), c);
        }
    } else {
        p->setPen(Qt::NoPen);
        p->setBrush(l.track);
        p->drawRoundedRect(meter, 3, 3);
        if (m_meter > 0.0) {
            QLinearGradient g(meter.topLeft(), meter.topRight());
            g.setColorAt(0, acc);
            g.setColorAt(0.75, acc);
            g.setColorAt(0.9, QColor(0xfb, 0xbf, 0x24));
            g.setColorAt(1, QColor(0xef, 0x44, 0x44));
            p->setBrush(g);
            p->drawRoundedRect(QRectF(meter.left(), meter.top(), meter.width() * m_meter, meter.height()), 3, 3);
        }
    }

    // ---- pins -------------------------------------------------------------
    p->setRenderHint(QPainter::Antialiasing, true);
    auto drawPin = [&](const QPointF &c, bool connected) {
        p->setPen(QPen(l.bevel ? Qt::black : acc, 2));
        p->setBrush(connected ? acc : l.body);
        if (l.bevel) {
            p->setRenderHint(QPainter::Antialiasing, false);
            p->drawRect(QRectF(c.x() - 5, c.y() - 5, 10, 10));
            p->setRenderHint(QPainter::Antialiasing, true);
        } else {
            p->drawEllipse(c, kPinRadius, kPinRadius);
        }
    };
    bool inConnected = false;
    bool outConnected = false;
    for (BlueprintWire *w : m_wires) {
        if (w->to() == this)
            inConnected = true;
        if (w->from() == this)
            outConnected = true;
    }
    if (m_hasInput)
        drawPin(QPointF(0, HeaderHeight / 2), inConnected);
    if (m_hasOutput)
        drawPin(QPointF(Width, HeaderHeight / 2), outConnected);

    // ---- drop target highlight ---------------------------------------------
    if (m_highlight) {
        QPen hp(l.selection, m_highlight == 2 ? 3.0 : 1.5);
        hp.setStyle(m_highlight == 2 ? Qt::SolidLine : Qt::DashLine);
        p->setPen(hp);
        p->setBrush(Qt::NoBrush);
        p->drawRoundedRect(r.adjusted(-3, -3, 3, 3), l.radius + 2, l.radius + 2);
    }
}

QVariant BlueprintNode::itemChange(GraphicsItemChange change, const QVariant &value)
{
    if (change == ItemPositionChange) {
        // Snap to the grid.
        const QPointF p = value.toPointF();
        return QPointF(std::round(p.x() / kGrid) * kGrid, std::round(p.y() / kGrid) * kGrid);
    }
    if (change == ItemPositionHasChanged) {
        for (BlueprintWire *w : std::as_const(m_wires))
            w->updatePath();
    }
    if (change == ItemSelectedHasChanged)
        update();
    return QGraphicsObject::itemChange(change, value);
}

void BlueprintNode::setVolumeFromX(qreal x)
{
    const QRectF track = volumeTrack();
    const double frac = std::clamp((x - track.left()) / track.width(), 0.0, 1.0);
    const int maxVol = AppSettings::instance()->maxVolume();
    double v = frac * maxVol / 100.0;
    // Gentle magnet around 100 %.
    if (std::abs(v - 1.0) < 0.025)
        v = 1.0;
    m_dragVolume = v;
    if (AudioBackend *b = m_view->context().backend)
        b->setVolume(m_node.id, v);
    update();
}

void BlueprintNode::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
    if (event->button() != Qt::LeftButton) {
        QGraphicsObject::mousePressEvent(event);
        return;
    }
    AudioBackend *b = m_view->context().backend;
    switch (partAt(event->pos())) {
    case Part::OutPin:
        m_drag = Drag::Connect;
        m_view->beginConnection(this, event->scenePos());
        event->accept();
        return;
    case Part::Volume:
        m_drag = Drag::Volume;
        setVolumeFromX(event->pos().x());
        event->accept();
        return;
    case Part::Mute:
        if (b)
            b->setMute(m_node.id, !m_node.muted);
        event->accept();
        return;
    case Part::Default:
        if (b)
            b->setDefault(m_node.id);
        event->accept();
        return;
    default:
        break;
    }
    m_drag = Drag::Move;
    QGraphicsObject::mousePressEvent(event);
}

void BlueprintNode::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
    switch (m_drag) {
    case Drag::Connect:
        m_view->updateConnection(event->scenePos());
        return;
    case Drag::Volume:
        setVolumeFromX(event->pos().x());
        return;
    default:
        QGraphicsObject::mouseMoveEvent(event);
    }
}

void BlueprintNode::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
    const Drag drag = m_drag;
    m_drag = Drag::None;
    switch (drag) {
    case Drag::Connect:
        m_view->endConnection(event->scenePos());
        return;
    case Drag::Volume:
        update();
        return;
    default:
        QGraphicsObject::mouseReleaseEvent(event);
        if (drag == Drag::Move && event->buttonDownScenePos(Qt::LeftButton) != event->scenePos())
            m_view->nodeDropped(this);
    }
}

void BlueprintNode::hoverMoveEvent(QGraphicsSceneHoverEvent *event)
{
    switch (partAt(event->pos())) {
    case Part::InPin:
    case Part::OutPin:
        setCursor(Qt::CrossCursor);
        break;
    case Part::Volume:
        setCursor(Qt::SizeHorCursor);
        break;
    case Part::Mute:
    case Part::Default:
        setCursor(Qt::PointingHandCursor);
        break;
    default:
        setCursor(Qt::OpenHandCursor);
    }
    QGraphicsObject::hoverMoveEvent(event);
}

void BlueprintNode::contextMenuEvent(QGraphicsSceneContextMenuEvent *event)
{
    const MixerContext &ctx = m_view->context();
    if (!ctx.backend)
        return;
    QMenu menu;
    if (m_node.isDevice()) {
        Mixer::fillDeviceMenu(&menu, m_node, ctx, m_view->window());
    } else {
        const NodeId id = m_node.id;
        QPointer<AudioBackend> backend = ctx.backend;
        if (m_node.kind == NodeKind::PlaybackStream) {
            QMenu *outs = menu.addMenu(BlueprintView::tr("Play on"));
            const auto targets = backend->streamTargets(id);
            for (const BusInfo &bus : Mixer::buses(backend)) {
                if (bus.kind != NodeKind::Sink)
                    continue;
                QAction *a = outs->addAction(QStringLiteral("%1  %2").arg(bus.label, bus.title));
                a->setCheckable(true);
                a->setChecked(targets.contains(bus.id));
                QObject::connect(a, &QAction::toggled, m_view, [view = m_view, id, busId = bus.id](bool on) {
                    if (!Mixer::setStreamTarget(view->context(), id, busId, on))
                        view->showMessage(BlueprintView::tr("An application must keep at least one output."));
                });
            }
            menu.addSeparator();
        }
        QAction *mute = menu.addAction(m_node.muted ? BlueprintView::tr("Unmute") : BlueprintView::tr("Mute"));
        QObject::connect(mute, &QAction::triggered, m_view, [backend, id, m = m_node.muted] {
            if (backend)
                backend->setMute(id, !m);
        });
        QAction *reset = menu.addAction(BlueprintView::tr("Reset volume to 100%"));
        QObject::connect(reset, &QAction::triggered, m_view, [backend, id] {
            if (backend)
                backend->setVolume(id, 1.0);
        });
    }
    menu.exec(event->screenPos());
    event->accept();
}

// ===========================================================================
// BlueprintWire
// ===========================================================================

BlueprintWire::BlueprintWire(BlueprintNode *from, BlueprintNode *to, Type type)
    : m_from(from)
    , m_to(to)
    , m_type(type)
{
    setZValue(0);
    setAcceptHoverEvents(true);
    setFlag(ItemIsSelectable);
    from->addWire(this);
    to->addWire(this);
    QString verb;
    switch (type) {
    case Type::StreamOutput: verb = BlueprintView::tr("plays on"); break;
    case Type::Route: verb = BlueprintView::tr("is sent to"); break;
    case Type::Recording: verb = BlueprintView::tr("is recorded by"); break;
    }
    setToolTip(QStringLiteral("%1 %2 %3").arg(from->audioNode().displayName(), verb, to->audioNode().displayName()));
    updatePath();
}

BlueprintWire::~BlueprintWire()
{
    m_from->removeWire(this);
    m_to->removeWire(this);
    m_from->update();
    m_to->update();
}

QPainterPath BlueprintWire::curve(const QPointF &a, const QPointF &b)
{
    const qreal dx = std::max<qreal>(70.0, std::abs(b.x() - a.x()) * 0.5);
    QPainterPath path(a);
    path.cubicTo(a + QPointF(dx, 0), b - QPointF(dx, 0), b);
    return path;
}

void BlueprintWire::updatePath()
{
    prepareGeometryChange();
    m_path = curve(m_from->outputPin(), m_to->inputPin());
}

void BlueprintWire::advanceFlow()
{
    if (m_from->peak() < 0.003f)
        return;
    m_phase += 0.011;
    if (m_phase >= 1.0)
        m_phase -= 1.0;
    update();
}

QRectF BlueprintWire::boundingRect() const
{
    return m_path.boundingRect().adjusted(-10, -10, 10, 10);
}

QPainterPath BlueprintWire::shape() const
{
    QPainterPathStroker stroker;
    stroker.setWidth(14);
    return stroker.createStroke(m_path);
}

void BlueprintWire::paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *)
{
    const auto l = look();
    const QColor color = m_from->accent();
    const bool emphasised = isSelected() || m_hover;
    p->setRenderHint(QPainter::Antialiasing, true);
    p->setBrush(Qt::NoBrush);

    if (!l.bevel) {
        QColor glow = isSelected() ? l.selection : color;
        glow.setAlpha(emphasised ? 90 : 45);
        p->setPen(QPen(glow, emphasised ? 9 : 6, Qt::SolidLine, Qt::RoundCap));
        p->drawPath(m_path);
    } else {
        // Classic look: a dark outline under a bright wire.
        p->setPen(QPen(Qt::black, emphasised ? 6 : 4, Qt::SolidLine, Qt::RoundCap));
        p->drawPath(m_path);
    }
    QPen pen(isSelected() ? l.selection : color, emphasised ? 3.5 : 2.5, Qt::SolidLine, Qt::RoundCap);
    if (m_type == Type::Recording)
        pen.setStyle(Qt::DashLine);
    if (isSelected() && l.bevel)
        pen.setColor(Qt::white);
    p->setPen(pen);
    p->drawPath(m_path);

    // Signal flowing along the wire.
    if (m_from->peak() >= 0.003f && !m_from->audioNode().muted) {
        p->setPen(Qt::NoPen);
        const QColor dot = l.bevel ? Qt::white : color.lighter(150);
        p->setBrush(dot);
        for (int i = 0; i < 3; ++i) {
            qreal t = m_phase + i / 3.0;
            if (t >= 1.0)
                t -= 1.0;
            p->drawEllipse(m_path.pointAtPercent(t), 3.2, 3.2);
        }
    }
}

void BlueprintWire::hoverEnterEvent(QGraphicsSceneHoverEvent *event)
{
    m_hover = true;
    setCursor(Qt::PointingHandCursor);
    update();
    QGraphicsItem::hoverEnterEvent(event);
}

void BlueprintWire::hoverLeaveEvent(QGraphicsSceneHoverEvent *event)
{
    m_hover = false;
    update();
    QGraphicsItem::hoverLeaveEvent(event);
}

void BlueprintWire::contextMenuEvent(QGraphicsSceneContextMenuEvent *event)
{
    BlueprintView *view = m_from->view();
    QMenu menu;
    QAction *cut = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-cut")), BlueprintView::tr("Disconnect"));
    cut->setEnabled(m_type != Type::Recording);
    if (m_type == Type::Recording)
        cut->setToolTip(BlueprintView::tr("Drag another input onto the application to change it."));
    QAction *chosen = menu.exec(event->screenPos());
    if (chosen == cut)
        view->disconnectWire(this);
    event->accept();
}

// ===========================================================================
// BlueprintCanvas
// ===========================================================================

BlueprintCanvas::BlueprintCanvas(BlueprintView *view, QGraphicsScene *scene)
    : QGraphicsView(scene, view)
    , m_view(view)
{
    setObjectName(QStringLiteral("BlueprintCanvas"));
    setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
    setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    setResizeAnchor(QGraphicsView::AnchorViewCenter);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    setDragMode(QGraphicsView::NoDrag);
    setRubberBandSelectionMode(Qt::IntersectsItemShape);
}

void BlueprintCanvas::zoomBy(qreal factor)
{
    const qreal current = transform().m11();
    const qreal target = std::clamp(current * factor, 0.25, 2.5);
    factor = target / current;
    scale(factor, factor);
}

void BlueprintCanvas::drawBackground(QPainter *p, const QRectF &rect)
{
    const auto l = look();
    p->fillRect(rect, l.background);
    const qreal minor = 20.0;
    const qreal major = 100.0;
    if (transform().m11() > 0.45) {
        p->setPen(QPen(l.gridMinor, 0));
        for (qreal x = std::floor(rect.left() / minor) * minor; x < rect.right(); x += minor)
            p->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
        for (qreal y = std::floor(rect.top() / minor) * minor; y < rect.bottom(); y += minor)
            p->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
    }
    p->setPen(QPen(l.gridMajor, 0));
    for (qreal x = std::floor(rect.left() / major) * major; x < rect.right(); x += major)
        p->drawLine(QPointF(x, rect.top()), QPointF(x, rect.bottom()));
    for (qreal y = std::floor(rect.top() / major) * major; y < rect.bottom(); y += major)
        p->drawLine(QPointF(rect.left(), y), QPointF(rect.right(), y));
}

void BlueprintCanvas::wheelEvent(QWheelEvent *event)
{
    zoomBy(std::pow(1.0015, event->angleDelta().y()));
    event->accept();
}

void BlueprintCanvas::mousePressEvent(QMouseEvent *event)
{
    const bool onItem = itemAt(event->pos()) != nullptr;
    if (event->button() == Qt::MiddleButton
        || (event->button() == Qt::LeftButton && !onItem && !(event->modifiers() & Qt::ShiftModifier))) {
        m_panning = true;
        m_panStart = event->pos();
        viewport()->setCursor(Qt::ClosedHandCursor);
        if (event->button() == Qt::LeftButton)
            scene()->clearSelection();
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && !onItem)
        setDragMode(QGraphicsView::RubberBandDrag); // Shift + drag selects wires
    QGraphicsView::mousePressEvent(event);
}

void BlueprintCanvas::mouseMoveEvent(QMouseEvent *event)
{
    if (m_panning) {
        const QPoint delta = event->pos() - m_panStart;
        m_panStart = event->pos();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        event->accept();
        return;
    }
    QGraphicsView::mouseMoveEvent(event);
}

void BlueprintCanvas::mouseReleaseEvent(QMouseEvent *event)
{
    if (m_panning) {
        m_panning = false;
        viewport()->unsetCursor();
        event->accept();
        return;
    }
    QGraphicsView::mouseReleaseEvent(event);
    setDragMode(QGraphicsView::NoDrag);
}

void BlueprintCanvas::keyPressEvent(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        m_view->deleteSelection();
        return;
    case Qt::Key_Plus:
    case Qt::Key_Equal:
        zoomBy(1.2);
        return;
    case Qt::Key_Minus:
        zoomBy(1 / 1.2);
        return;
    case Qt::Key_F:
        m_view->fitAll();
        return;
    default:
        QGraphicsView::keyPressEvent(event);
    }
}

void BlueprintCanvas::contextMenuEvent(QContextMenuEvent *event)
{
    if (itemAt(event->pos())) {
        QGraphicsView::contextMenuEvent(event);
        return;
    }
    m_view->showCanvasMenu(event->globalPos(), mapToScene(event->pos()));
}

// ===========================================================================
// BlueprintView
// ===========================================================================

BlueprintView::BlueprintView(const MixerContext &ctx, QWidget *parent)
    : QWidget(parent)
    , m_ctx(ctx)
{
    setObjectName(QStringLiteral("BlueprintView"));
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);

    auto *bar = new QWidget(this);
    bar->setObjectName(QStringLiteral("BlueprintBar"));
    bar->setAttribute(Qt::WA_StyledBackground, true);
    auto *bl = new QHBoxLayout(bar);
    bl->setContentsMargins(8, 5, 8, 5);
    bl->setSpacing(6);
    auto addButton = [&](const QString &text, const QString &iconName, const QString &tip) {
        auto *b = new QPushButton(QIcon::fromTheme(iconName), text, bar);
        b->setObjectName(QStringLiteral("BlueprintButton"));
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus);
        bl->addWidget(b);
        return b;
    };
    auto *arrange = addButton(tr("Auto arrange"), QStringLiteral("distribute-horizontal-x"),
                              tr("Put every node back into its column"));
    auto *fit = addButton(tr("Fit"), QStringLiteral("zoom-fit-best"), tr("Show the whole graph (F)"));
    auto *zoomOut = addButton(QStringLiteral("−"), QString(), tr("Zoom out (-)"));
    auto *zoomIn = addButton(QStringLiteral("+"), QString(), tr("Zoom in (+)"));
    auto *add = addButton(tr("New virtual device..."), QStringLiteral("list-add"), QString());
    m_hint = new QLabel(this);
    m_hint->setObjectName(QStringLiteral("HintLabel"));
    m_hint->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred); // clip instead of widening the window
    bl->addSpacing(8);
    bl->addWidget(m_hint, 1);
    lay->addWidget(bar);

    m_scene = new QGraphicsScene(this);
    m_scene->setSceneRect(-6000, -6000, 12000, 12000);
    m_scene->setItemIndexMethod(QGraphicsScene::NoIndex);
    m_canvas = new BlueprintCanvas(this, m_scene);
    lay->addWidget(m_canvas, 1);

    connect(arrange, &QPushButton::clicked, this, &BlueprintView::autoArrange);
    connect(fit, &QPushButton::clicked, this, &BlueprintView::fitAll);
    connect(zoomIn, &QPushButton::clicked, this, [this] { m_canvas->zoomBy(1.2); });
    connect(zoomOut, &QPushButton::clicked, this, [this] { m_canvas->zoomBy(1 / 1.2); });
    connect(add, &QPushButton::clicked, this, [this] { VirtualDeviceDialog::run(m_ctx, window()); });

    m_hintTimer.setSingleShot(true);
    m_hintTimer.setInterval(5000);
    connect(&m_hintTimer, &QTimer::timeout, this, [this] { showMessage(QString()); });
    showMessage(QString());

    m_syncTimer.setSingleShot(true);
    m_syncTimer.setInterval(30);
    connect(&m_syncTimer, &QTimer::timeout, this, &BlueprintView::sync);

    if (AudioBackend *b = m_ctx.backend) {
        connect(b, &AudioBackend::nodeAdded, this, &BlueprintView::scheduleSync);
        connect(b, &AudioBackend::nodeRemoved, this, &BlueprintView::scheduleSync);
        connect(b, &AudioBackend::routesChanged, this, &BlueprintView::scheduleSync);
        connect(b, &AudioBackend::defaultsChanged, this, &BlueprintView::scheduleSync);
        connect(b, &AudioBackend::streamTargetsChanged, this, &BlueprintView::scheduleSync);
        connect(b, &AudioBackend::nodeChanged, this, [this](const AudioNode &n) {
            if (BlueprintNode *item = m_nodes.value(n.id)) {
                item->setAudioNode(n, m_ctx.backend->isDefault(n),
                                   n.isDevice() ? Mixer::busLabelFor(m_ctx.backend, n.name) : QString(),
                                   m_ctx.backend->canRouteTo(n));
            }
            const QString sig = n.displayName() + QString::number(n.hidden) + QString::number(n.isVirtual)
                                + QString::number(n.target);
            if (m_nodeSigs.value(n.id) != sig) {
                m_nodeSigs.insert(n.id, sig);
                scheduleSync();
            }
        });
    }
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, [this] {
        m_scene->update();
        m_canvas->viewport()->update();
    });

    loadPositions();
    sync();
}

BlueprintView::~BlueprintView()
{
    // Wires reference nodes; remove them first.
    qDeleteAll(m_wires);
    m_wires.clear();
}

void BlueprintView::showMessage(const QString &text)
{
    if (text.isEmpty()) {
        m_hint->setText(tr("Drag a pin to connect · Wire + Delete to cut · Drag background to pan · Wheel to zoom"));
        m_hint->setToolTip(tr("Drag from a right-hand pin onto another node to connect. "
                              "Select a wire and press Delete to cut it. Drag the background to pan, wheel to zoom."));
        m_hint->setProperty("alert", false);
    } else {
        m_hint->setText(text);
        m_hint->setProperty("alert", true);
        m_hintTimer.start();
    }
    m_hint->style()->unpolish(m_hint);
    m_hint->style()->polish(m_hint);
}

int BlueprintView::columnFor(const AudioNode &n)
{
    switch (n.kind) {
    case NodeKind::PlaybackStream: return 0;
    case NodeKind::Source: return n.isVirtual ? 1 : 0;
    case NodeKind::Sink: return n.isVirtual ? 1 : 2;
    case NodeKind::CaptureStream: return 3;
    }
    return 0;
}

QPointF BlueprintView::freeSpotInColumn(int column) const
{
    const qreal x = column * kColumnWidth;
    qreal y = 0;
    for (BlueprintNode *n : m_nodes) {
        const QPointF p = n->pos();
        if (std::abs(p.x() - x) < BlueprintNode::Width)
            y = std::max(y, p.y() + BlueprintNode::Height + kRowGap);
    }
    return QPointF(x, std::round(y / kGrid) * kGrid);
}

void BlueprintView::scheduleSync()
{
    m_syncTimer.start();
}

void BlueprintView::sync()
{
    AudioBackend *b = m_ctx.backend;
    if (!b)
        return;
    const auto &nodes = b->nodes();

    // Remove vanished nodes (and their wires).
    for (auto it = m_nodes.begin(); it != m_nodes.end();) {
        const auto n = nodes.constFind(it.key());
        if (n != nodes.cend() && !n->hidden) {
            ++it;
            continue;
        }
        BlueprintNode *item = it.value();
        for (auto w = m_wires.begin(); w != m_wires.end();) {
            if (w.value()->from() == item || w.value()->to() == item) {
                delete w.value();
                w = m_wires.erase(w);
            } else {
                ++w;
            }
        }
        if (m_connectFrom == item) {
            delete m_pending;
            m_pending = nullptr;
            m_connectFrom = nullptr;
        }
        if (m_hovered == item)
            m_hovered = nullptr;
        delete item;
        it = m_nodes.erase(it);
    }

    // Stable order: by column, hardware first, then id.
    QList<AudioNode> visible;
    for (const AudioNode &n : nodes) {
        if (!n.hidden)
            visible.append(n);
    }
    std::sort(visible.begin(), visible.end(), [](const AudioNode &a, const AudioNode &c) {
        if (columnFor(a) != columnFor(c))
            return columnFor(a) < columnFor(c);
        if (a.kind != c.kind)
            return int(a.kind) < int(c.kind);
        return a.id < c.id;
    });

    for (const AudioNode &n : visible) {
        BlueprintNode *item = m_nodes.value(n.id);
        const bool created = !item;
        if (created) {
            item = new BlueprintNode(this, n);
            m_scene->addItem(item);
            m_nodes.insert(n.id, item);
        }
        item->setAudioNode(n, b->isDefault(n), n.isDevice() ? Mixer::busLabelFor(b, n.name) : QString(),
                           b->canRouteTo(n));
        m_nodeSigs.insert(n.id, n.displayName() + QString::number(n.hidden) + QString::number(n.isVirtual)
                                    + QString::number(n.target));
        if (!created)
            continue;

        const QString key = item->positionKey();
        if (m_positions.contains(key)) {
            // Several instances of one application share a key: cascade them.
            int same = 0;
            for (BlueprintNode *o : std::as_const(m_nodes)) {
                if (o != item && o->positionKey() == key)
                    ++same;
            }
            item->setPos(m_positions.value(key).toPointF() + QPointF(24, 24) * same);
        } else {
            item->setPos(freeSpotInColumn(columnFor(n)));
        }
    }

    syncWires();

    if (m_firstFit && !m_nodes.isEmpty()) {
        m_firstFit = false;
        QTimer::singleShot(0, this, &BlueprintView::fitAll);
    }
}

void BlueprintView::syncWires()
{
    AudioBackend *b = m_ctx.backend;
    struct Want {
        NodeId from;
        NodeId to;
        BlueprintWire::Type type;
    };
    QHash<QString, Want> wanted;

    for (BlueprintNode *item : std::as_const(m_nodes)) {
        const AudioNode &n = item->audioNode();
        if (n.kind == NodeKind::PlaybackStream) {
            for (NodeId t : b->streamTargets(n.id)) {
                if (m_nodes.contains(t))
                    wanted.insert(wireKey('s', n.id, t), {n.id, t, BlueprintWire::Type::StreamOutput});
            }
        } else if (n.kind == NodeKind::CaptureStream && m_nodes.contains(n.target)) {
            wanted.insert(wireKey('c', n.target, n.id), {n.target, n.id, BlueprintWire::Type::Recording});
        }
    }
    for (const Route &r : b->routes()) {
        const AudioNode *from = b->findByName(r.from);
        const AudioNode *to = b->findByName(r.to);
        if (from && to && m_nodes.contains(from->id) && m_nodes.contains(to->id))
            wanted.insert(wireKey('r', from->id, to->id), {from->id, to->id, BlueprintWire::Type::Route});
    }

    for (auto it = m_wires.begin(); it != m_wires.end();) {
        if (wanted.contains(it.key())) {
            ++it;
        } else {
            delete it.value();
            it = m_wires.erase(it);
        }
    }
    for (auto it = wanted.cbegin(); it != wanted.cend(); ++it) {
        if (m_wires.contains(it.key()))
            continue;
        auto *w = new BlueprintWire(m_nodes.value(it->from), m_nodes.value(it->to), it->type);
        m_scene->addItem(w);
        m_wires.insert(it.key(), w);
    }
    for (BlueprintNode *n : std::as_const(m_nodes))
        n->update();
}

void BlueprintView::tickMeters()
{
    AudioBackend *b = m_ctx.backend;
    if (!b || !isVisible())
        return;
    for (BlueprintNode *n : std::as_const(m_nodes))
        n->setPeak(b->peak(n->nodeId()));
    for (BlueprintWire *w : std::as_const(m_wires))
        w->advanceFlow();
}

// ---- connecting ----------------------------------------------------------------

bool BlueprintView::canConnect(const BlueprintNode *from, const BlueprintNode *to) const
{
    if (!from || !to || from == to || !to->hasInput() || !m_ctx.backend)
        return false;
    const AudioNode &a = from->audioNode();
    const AudioNode &b = to->audioNode();
    if (a.kind == NodeKind::PlaybackStream)
        return b.kind == NodeKind::Sink;
    if (a.isDevice()) {
        if (b.kind == NodeKind::CaptureStream)
            return true;
        return b.isDevice() && m_ctx.backend->canRouteTo(b);
    }
    return false;
}

BlueprintNode *BlueprintView::dropTargetAt(const QPointF &scenePos) const
{
    // Generous: anywhere on a node, or close to its input pin.
    for (QGraphicsItem *item : m_scene->items(scenePos)) {
        if (auto *n = dynamic_cast<BlueprintNode *>(item))
            return n;
    }
    for (BlueprintNode *n : m_nodes) {
        if (n->hasInput() && QLineF(n->inputPin(), scenePos).length() < 22)
            return n;
    }
    return nullptr;
}

void BlueprintView::beginConnection(BlueprintNode *from, const QPointF &scenePos)
{
    m_connectFrom = from;
    delete m_pending;
    m_pending = new QGraphicsPathItem;
    QPen pen(from->accent(), 2.5, Qt::DashLine, Qt::RoundCap);
    m_pending->setPen(pen);
    m_pending->setZValue(5);
    m_scene->addItem(m_pending);
    for (BlueprintNode *n : std::as_const(m_nodes))
        n->setHighlight(canConnect(from, n) ? 1 : 0);
    updateConnection(scenePos);
}

void BlueprintView::updateConnection(const QPointF &scenePos)
{
    if (!m_connectFrom || !m_pending)
        return;
    BlueprintNode *target = dropTargetAt(scenePos);
    if (!canConnect(m_connectFrom, target))
        target = nullptr;
    if (m_hovered && m_hovered != target)
        m_hovered->setHighlight(1);
    m_hovered = target;
    if (target)
        target->setHighlight(2);
    const QPointF end = target ? target->inputPin() : scenePos;
    m_pending->setPath(BlueprintWire::curve(m_connectFrom->outputPin(), end));
}

void BlueprintView::endConnection(const QPointF &scenePos)
{
    BlueprintNode *from = m_connectFrom;
    BlueprintNode *target = dropTargetAt(scenePos);
    m_connectFrom = nullptr;
    m_hovered = nullptr;
    delete m_pending;
    m_pending = nullptr;
    for (BlueprintNode *n : std::as_const(m_nodes))
        n->setHighlight(0);
    if (!from || !target || target == from)
        return;
    if (!canConnect(from, target)) {
        const AudioNode &a = from->audioNode();
        if (a.kind == NodeKind::PlaybackStream)
            showMessage(tr("Applications can only be connected to outputs."));
        else
            showMessage(tr("\"%1\" cannot receive audio.").arg(target->audioNode().displayName()));
        return;
    }
    connectNodes(from, target);
}

void BlueprintView::connectNodes(BlueprintNode *from, BlueprintNode *to)
{
    const AudioNode &a = from->audioNode();
    const AudioNode &b = to->audioNode();
    if (a.kind == NodeKind::PlaybackStream) {
        Mixer::setStreamTarget(m_ctx, a.id, b.id, true);
    } else if (b.kind == NodeKind::CaptureStream) {
        if (m_ctx.backend)
            m_ctx.backend->moveStream(b.id, a.id);
    } else {
        Mixer::setRouted(m_ctx, a.name, b.name, true);
    }
    scheduleSync();
}

void BlueprintView::disconnectWire(BlueprintWire *wire)
{
    const AudioNode a = wire->from()->audioNode();
    const AudioNode b = wire->to()->audioNode();
    switch (wire->wireType()) {
    case BlueprintWire::Type::StreamOutput:
        if (!Mixer::setStreamTarget(m_ctx, a.id, b.id, false))
            showMessage(tr("An application must keep at least one output."));
        break;
    case BlueprintWire::Type::Route:
        Mixer::setRouted(m_ctx, a.name, b.name, false);
        break;
    case BlueprintWire::Type::Recording:
        showMessage(tr("A recording application always needs an input. Drag another input onto it to change it."));
        break;
    }
    scheduleSync();
}

void BlueprintView::deleteSelection()
{
    QList<BlueprintWire *> wires;
    for (QGraphicsItem *item : m_scene->selectedItems()) {
        for (BlueprintWire *w : std::as_const(m_wires)) {
            if (w == item)
                wires.append(w);
        }
    }
    if (wires.isEmpty()) {
        showMessage(tr("Select a wire first. Devices cannot be deleted here."));
        return;
    }
    // Copy the data: disconnecting may trigger a sync that deletes wires.
    for (BlueprintWire *w : std::as_const(wires))
        disconnectWire(w);
}

// ---- layout ----------------------------------------------------------------------

void BlueprintView::nodeDropped(BlueprintNode *node)
{
    for (QGraphicsItem *item : m_scene->selectedItems()) {
        if (auto *n = dynamic_cast<BlueprintNode *>(item))
            m_positions.insert(n->positionKey(), n->pos());
    }
    m_positions.insert(node->positionKey(), node->pos());
    savePositions();
}

void BlueprintView::autoArrange()
{
    m_positions.clear();
    savePositions();
    QList<BlueprintNode *> items = m_nodes.values();
    std::sort(items.begin(), items.end(), [](BlueprintNode *a, BlueprintNode *b) {
        const AudioNode &x = a->audioNode();
        const AudioNode &y = b->audioNode();
        if (columnFor(x) != columnFor(y))
            return columnFor(x) < columnFor(y);
        if (x.kind != y.kind)
            return int(x.kind) < int(y.kind);
        return x.id < y.id;
    });
    QHash<int, qreal> nextY;
    for (BlueprintNode *n : std::as_const(items)) {
        const int col = columnFor(n->audioNode());
        const qreal y = nextY.value(col, 0);
        n->setPos(col * kColumnWidth, y);
        nextY.insert(col, y + BlueprintNode::Height + kRowGap);
    }
    fitAll();
}

void BlueprintView::fitAll()
{
    QRectF bounds;
    for (BlueprintNode *n : std::as_const(m_nodes))
        bounds = bounds.united(n->sceneBoundingRect());
    if (bounds.isEmpty())
        return;
    bounds.adjust(-60, -50, 60, 50);
    m_canvas->resetTransform();
    m_canvas->fitInView(bounds, Qt::KeepAspectRatio);
    if (m_canvas->transform().m11() > 1.0) {
        m_canvas->resetTransform();
        m_canvas->centerOn(bounds.center());
    }
}

void BlueprintView::showCanvasMenu(const QPoint &globalPos, const QPointF &)
{
    QMenu menu(this);
    QAction *add = menu.addAction(QIcon::fromTheme(QStringLiteral("list-add")), tr("New virtual device..."));
    QAction *mergeOut = menu.addAction(tr("Merge outputs..."));
    QAction *mergeIn = menu.addAction(tr("Merge inputs..."));
    menu.addSeparator();
    QAction *arrange = menu.addAction(tr("Auto arrange"));
    QAction *fit = menu.addAction(tr("Fit"));
    QAction *chosen = menu.exec(globalPos);
    if (chosen == add)
        VirtualDeviceDialog::run(m_ctx, window());
    else if (chosen == mergeOut)
        VirtualDeviceDialog::run(m_ctx, window(), VirtualType::MergeOutputs);
    else if (chosen == mergeIn)
        VirtualDeviceDialog::run(m_ctx, window(), VirtualType::MergeInputs);
    else if (chosen == arrange)
        autoArrange();
    else if (chosen == fit)
        fitAll();
}

void BlueprintView::loadPositions()
{
    m_positions = AppSettings::instance()->raw().value(QStringLiteral("blueprint/positions")).toMap();
}

void BlueprintView::savePositions()
{
    AppSettings::instance()->raw().setValue(QStringLiteral("blueprint/positions"), m_positions);
}
