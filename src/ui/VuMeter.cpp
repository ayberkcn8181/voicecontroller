#include "VuMeter.h"

#include "ThemeManager.h"

#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>

#include <cmath>

namespace {
constexpr double kFloorDb = -60.0;
constexpr double kFallPerTick = 0.035;
constexpr int kHoldMs = 1200;
} // namespace

VuMeter::VuMeter(Qt::Orientation orientation, QWidget *parent)
    : QWidget(parent)
    , m_orientation(orientation)
{
    setAttribute(Qt::WA_OpaquePaintEvent, false);
    m_holdTimer.start();
    connect(ThemeManager::instance(), &ThemeManager::themeChanged, this, qOverload<>(&QWidget::update));
}

QSize VuMeter::sizeHint() const
{
    return m_orientation == Qt::Vertical ? QSize(12, 160) : QSize(160, 8);
}

QSize VuMeter::minimumSizeHint() const
{
    return m_orientation == Qt::Vertical ? QSize(8, 60) : QSize(60, 6);
}

double VuMeter::toPosition(float linear)
{
    if (linear <= 0.000001f)
        return 0.0;
    const double db = 20.0 * std::log10(double(linear));
    return std::clamp((db - kFloorDb) / -kFloorDb, 0.0, 1.0);
}

void VuMeter::setActive(bool active)
{
    if (m_active == active)
        return;
    m_active = active;
    update();
}

void VuMeter::setLevel(float linearPeak)
{
    const double target = m_active ? toPosition(linearPeak) : 0.0;
    const double before = m_level;
    const double beforeHold = m_hold;

    m_level = target >= m_level ? target : std::max(target, m_level - kFallPerTick);
    if (m_level >= m_hold) {
        m_hold = m_level;
        m_holdTimer.restart();
    } else if (m_holdTimer.elapsed() > kHoldMs) {
        m_hold = std::max(m_level, m_hold - kFallPerTick / 2);
    }
    if (std::abs(before - m_level) > 0.001 || std::abs(beforeHold - m_hold) > 0.001)
        update();
}

void VuMeter::paintEvent(QPaintEvent *)
{
    const auto look = ThemeManager::instance()->meterLook();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, look.radius > 0);

    const bool vertical = m_orientation == Qt::Vertical;
    const QRectF outer = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    const double length = vertical ? outer.height() : outer.width();

    // Gradient along the meter: low -> mid at -12 dB -> high at -3 dB.
    QLinearGradient grad = vertical ? QLinearGradient(outer.bottomLeft(), outer.topLeft())
                                    : QLinearGradient(outer.topLeft(), outer.topRight());
    grad.setColorAt(0.0, look.low);
    grad.setColorAt(0.70, look.low);
    grad.setColorAt(0.80, look.mid);
    grad.setColorAt(0.93, look.mid);
    grad.setColorAt(1.0, look.high);

    auto fillRect = [&](double from, double to) -> QRectF {
        if (vertical)
            return QRectF(outer.left(), outer.bottom() - to * length, outer.width(), (to - from) * length);
        return QRectF(outer.left() + from * length, outer.top(), (to - from) * length, outer.height());
    };

    switch (look.style) {
    case ThemeManager::MeterStyle::Smooth: {
        QPainterPath bg;
        bg.addRoundedRect(outer, look.radius, look.radius);
        p.fillPath(bg, look.background);
        p.setPen(QPen(look.border, 1));
        p.drawPath(bg);
        if (m_level > 0) {
            p.save();
            p.setClipPath(bg);
            p.fillRect(fillRect(0, m_level), grad);
            p.restore();
        }
        if (m_hold > 0.01) {
            const QRectF h = fillRect(std::max(0.0, m_hold - 0.012), m_hold);
            p.fillRect(h, look.high.lighter(120));
        }
        break;
    }
    case ThemeManager::MeterStyle::Classic:
    case ThemeManager::MeterStyle::Segmented: {
        const bool classic = look.style == ThemeManager::MeterStyle::Classic;
        if (classic) {
            // Sunken 3D well like old Windows controls.
            const QRect r = rect();
            p.setRenderHint(QPainter::Antialiasing, false);
            p.fillRect(r, look.background);
            p.setPen(QColor(0x80, 0x80, 0x80));
            p.drawLine(r.topLeft(), r.topRight());
            p.drawLine(r.topLeft(), r.bottomLeft());
            p.setPen(Qt::white);
            p.drawLine(r.bottomLeft(), r.bottomRight());
            p.drawLine(r.topRight(), r.bottomRight());
        } else {
            QPainterPath bg;
            bg.addRoundedRect(outer, look.radius, look.radius);
            p.fillPath(bg, look.background);
            p.setPen(QPen(look.border, 1));
            p.drawPath(bg);
        }
        const QRectF inner = outer.adjusted(2, 2, -2, -2);
        const double innerLen = vertical ? inner.height() : inner.width();
        const double seg = classic ? 4.0 : 6.0;
        const double gap = classic ? 1.0 : 2.0;
        const int count = std::max(1, int(innerLen / (seg + gap)));
        const int lit = int(std::round(m_level * count));
        const int holdSeg = int(std::round(m_hold * count));
        p.setRenderHint(QPainter::Antialiasing, false);
        for (int i = 0; i < count; ++i) {
            const double pos = double(i + 1) / count;
            const bool on = i < lit || (i == holdSeg - 1 && m_hold > 0.02);
            QColor c = pos > 0.93 ? look.high : pos > 0.75 ? look.mid : look.low;
            if (!on) {
                if (!classic)
                    continue;
                c = c.darker(450);
            }
            QRectF r;
            if (vertical)
                r = QRectF(inner.left(), inner.bottom() - (i + 1) * (seg + gap) + gap, inner.width(), seg);
            else
                r = QRectF(inner.left() + i * (seg + gap), inner.top(), seg, inner.height());
            if (!classic && on) {
                QLinearGradient g = vertical ? QLinearGradient(r.topLeft(), r.topRight())
                                             : QLinearGradient(r.topLeft(), r.bottomLeft());
                g.setColorAt(0.0, c.lighter(150));
                g.setColorAt(0.5, c);
                g.setColorAt(1.0, c.darker(120));
                p.fillRect(r, g);
            } else {
                p.fillRect(r, c);
            }
        }
        break;
    }
    case ThemeManager::MeterStyle::Glossy: {
        QPainterPath bg;
        bg.addRoundedRect(outer, look.radius, look.radius);
        QLinearGradient well = vertical ? QLinearGradient(outer.topLeft(), outer.topRight())
                                        : QLinearGradient(outer.topLeft(), outer.bottomLeft());
        well.setColorAt(0.0, look.background.darker(108));
        well.setColorAt(1.0, look.background.lighter(104));
        p.fillPath(bg, well);
        p.setPen(QPen(look.border, 1));
        p.drawPath(bg);
        if (m_level > 0) {
            p.save();
            p.setClipPath(bg);
            const QRectF f = fillRect(0, m_level).adjusted(1, 1, -1, -1);
            p.fillRect(f, grad);
            // Glass highlight on the first half of the bar.
            QLinearGradient shine = vertical ? QLinearGradient(f.topLeft(), f.topRight())
                                             : QLinearGradient(f.topLeft(), f.bottomLeft());
            shine.setColorAt(0.0, QColor(255, 255, 255, 170));
            shine.setColorAt(0.45, QColor(255, 255, 255, 60));
            shine.setColorAt(0.5, QColor(255, 255, 255, 0));
            shine.setColorAt(1.0, QColor(0, 0, 0, 25));
            p.fillRect(f, shine);
            p.restore();
        }
        if (m_hold > 0.01)
            p.fillRect(fillRect(std::max(0.0, m_hold - 0.012), m_hold), look.high);
        break;
    }
    }

    if (!m_active) {
        p.fillRect(rect(), QColor(128, 128, 128, 60));
    }
}
