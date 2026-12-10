#include "ThemeManager.h"

#include <QApplication>
#include <QFile>
#include <QFont>
#include <QPalette>
#include <QStyle>
#include <QStyleFactory>

namespace {

QPalette makePalette(const QColor &window, const QColor &base, const QColor &alt, const QColor &text,
                     const QColor &button, const QColor &buttonText, const QColor &highlight,
                     const QColor &highlightText, const QColor &disabledText, const QColor &light,
                     const QColor &mid, const QColor &dark, const QColor &link)
{
    QPalette p;
    p.setColor(QPalette::Window, window);
    p.setColor(QPalette::WindowText, text);
    p.setColor(QPalette::Base, base);
    p.setColor(QPalette::AlternateBase, alt);
    p.setColor(QPalette::ToolTipBase, base);
    p.setColor(QPalette::ToolTipText, text);
    p.setColor(QPalette::PlaceholderText, disabledText);
    p.setColor(QPalette::Text, text);
    p.setColor(QPalette::Button, button);
    p.setColor(QPalette::ButtonText, buttonText);
    p.setColor(QPalette::BrightText, Qt::white);
    p.setColor(QPalette::Highlight, highlight);
    p.setColor(QPalette::HighlightedText, highlightText);
    p.setColor(QPalette::Light, light);
    p.setColor(QPalette::Midlight, light.darker(110));
    p.setColor(QPalette::Mid, mid);
    p.setColor(QPalette::Dark, dark);
    p.setColor(QPalette::Shadow, dark.darker(150));
    p.setColor(QPalette::Link, link);
    p.setColor(QPalette::Disabled, QPalette::Text, disabledText);
    p.setColor(QPalette::Disabled, QPalette::WindowText, disabledText);
    p.setColor(QPalette::Disabled, QPalette::ButtonText, disabledText);
    return p;
}

QFont makeFont(const QStringList &families, int pointSize)
{
    QFont f;
    f.setFamilies(families);
    f.setPointSize(pointSize);
    f.setStyleHint(QFont::SansSerif);
    return f;
}

} // namespace

ThemeManager *ThemeManager::instance()
{
    static ThemeManager *t = new ThemeManager;
    return t;
}

QStringList ThemeManager::themeIds()
{
    return {QStringLiteral("modern-dark"), QStringLiteral("modern-light"), QStringLiteral("win95"),
            QStringLiteral("winxp"), QStringLiteral("win7")};
}

QString ThemeManager::displayName(const QString &id)
{
    if (id == QLatin1String("modern-dark"))
        return tr("Modern (dark)");
    if (id == QLatin1String("modern-light"))
        return tr("Modern (light)");
    if (id == QLatin1String("win95"))
        return tr("Windows 95");
    if (id == QLatin1String("winxp"))
        return tr("Windows XP");
    if (id == QLatin1String("win7"))
        return tr("Windows 7");
    return id;
}

bool ThemeManager::isRetro() const
{
    return m_current == QLatin1String("win95") || m_current == QLatin1String("winxp")
           || m_current == QLatin1String("win7");
}

void ThemeManager::apply(const QString &requested)
{
    const QString id = themeIds().contains(requested) ? requested : QStringLiteral("modern-dark");
    m_current = id;

    static bool styleSet = false;
    if (!styleSet) {
        QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
        styleSet = true;
    }

    QPalette pal;
    QFont font;
    if (id == QLatin1String("modern-dark")) {
        pal = makePalette(QColor(0x15, 0x11, 0x1d), QColor(0x1e, 0x19, 0x2a), QColor(0x24, 0x1e, 0x33),
                          QColor(0xec, 0xe8, 0xf6), QColor(0x2a, 0x23, 0x3b), QColor(0xec, 0xe8, 0xf6),
                          QColor(0x8b, 0x5c, 0xf6), Qt::white, QColor(0x7a, 0x72, 0x8c),
                          QColor(0x3a, 0x31, 0x50), QColor(0x2a, 0x23, 0x3b), QColor(0x0d, 0x0a, 0x13),
                          QColor(0xc4, 0xa7, 0xff));
        font = makeFont({QStringLiteral("Inter"), QStringLiteral("Noto Sans"), QStringLiteral("Cantarell"),
                         QStringLiteral("DejaVu Sans")},
                        10);
        m_meter = {MeterStyle::Smooth, QColor(0x0f, 0x0c, 0x16), QColor(0x2e, 0x26, 0x40),
                   QColor(0x8b, 0x5c, 0xf6), QColor(0xd9, 0x46, 0xef), QColor(0xfb, 0x71, 0x85), 3};
        m_frame = {1, QColor(0x3b, 0x2f, 0x55), QColor(0x3b, 0x2f, 0x55), QColor(0, 0, 0, 0), 0};
        m_graph = {QColor(0x12, 0x0e, 0x19), QColor(0x1b, 0x16, 0x25), QColor(0x27, 0x20, 0x37), QColor(0x1e, 0x19, 0x2a), QColor(0x3a, 0x31, 0x50), QColor(0xec, 0xe8, 0xf6), QColor(0x9d, 0x93, 0xb5), QColor(0x2c, 0x24, 0x40), QColor(0x22, 0x1c, 0x30), QColor(0xec, 0xe8, 0xf6), false, QColor(0x34, 0xd3, 0x99), QColor(0xa7, 0x8b, 0xfa), QColor(0xf4, 0x72, 0xb6), QColor(0xfb, 0xbf, 0x24), QColor(0x22, 0xd3, 0xee), QColor(0x12, 0x0e, 0x19), QColor(0xc4, 0xb5, 0xfd), 10, false};
    } else if (id == QLatin1String("modern-light")) {
        pal = makePalette(QColor(0xf7, 0xf4, 0xfc), Qt::white, QColor(0xf3, 0xee, 0xfb),
                          QColor(0x1f, 0x16, 0x33), QColor(0xee, 0xe7, 0xfa), QColor(0x1f, 0x16, 0x33),
                          QColor(0x7c, 0x3a, 0xed), Qt::white, QColor(0x9c, 0x94, 0xab), Qt::white,
                          QColor(0xd9, 0xcf, 0xee), QColor(0xb9, 0xab, 0xd6), QColor(0x6d, 0x28, 0xd9));
        font = makeFont({QStringLiteral("Inter"), QStringLiteral("Noto Sans"), QStringLiteral("Cantarell"),
                         QStringLiteral("DejaVu Sans")},
                        10);
        m_meter = {MeterStyle::Smooth, QColor(0xec, 0xe6, 0xf7), QColor(0xd9, 0xcf, 0xee),
                   QColor(0x7c, 0x3a, 0xed), QColor(0xc0, 0x26, 0xd3), QColor(0xe1, 0x1d, 0x48), 3};
        m_frame = {1, QColor(0xc9, 0xb8, 0xec), QColor(0xc9, 0xb8, 0xec), QColor(0, 0, 0, 0), 0};
        m_graph = {QColor(0xf4, 0xf0, 0xfb), QColor(0xeb, 0xe4, 0xf7), QColor(0xdd, 0xd1, 0xf3), QColor(0xff, 0xff, 0xff), QColor(0xd9, 0xcf, 0xf0), QColor(0x1f, 0x16, 0x33), QColor(0x6b, 0x61, 0x85), QColor(0xf6, 0xf1, 0xfe), QColor(0xec, 0xe3, 0xfb), QColor(0x1f, 0x16, 0x33), false, QColor(0x05, 0x96, 0x69), QColor(0x7c, 0x3a, 0xed), QColor(0xdb, 0x27, 0x77), QColor(0xd9, 0x77, 0x06), QColor(0x08, 0x91, 0xb2), QColor(0xec, 0xe6, 0xf7), QColor(0x7c, 0x3a, 0xed), 10, false};
    } else if (id == QLatin1String("win95")) {
        pal = makePalette(QColor(0xc0, 0xc0, 0xc0), Qt::white, QColor(0xe0, 0xe0, 0xe0), Qt::black,
                          QColor(0xc0, 0xc0, 0xc0), Qt::black, QColor(0x00, 0x00, 0x80), Qt::white,
                          QColor(0x80, 0x80, 0x80), Qt::white, QColor(0x80, 0x80, 0x80), QColor(0x40, 0x40, 0x40),
                          QColor(0x00, 0x00, 0xff));
        font = makeFont({QStringLiteral("MS Sans Serif"), QStringLiteral("Microsoft Sans Serif"),
                         QStringLiteral("Liberation Sans"), QStringLiteral("DejaVu Sans")},
                        9);
        m_meter = {MeterStyle::Classic, Qt::black, QColor(0x80, 0x80, 0x80), QColor(0x00, 0xc0, 0x00),
                   QColor(0xff, 0xff, 0x00), QColor(0xff, 0x00, 0x00), 0};
        m_frame = {4, QColor(0xdf, 0xdf, 0xdf), QColor(0x00, 0x00, 0x00), QColor(0x80, 0x80, 0x80), 0};
        m_graph = {QColor(0x00, 0x80, 0x80), QColor(0x00, 0x78, 0x78), QColor(0x00, 0x6c, 0x6c), QColor(0xc0, 0xc0, 0xc0), QColor(0x00, 0x00, 0x00), QColor(0x00, 0x00, 0x00), QColor(0x40, 0x40, 0x40), QColor(0x00, 0x00, 0x80), QColor(0x10, 0x84, 0xd0), QColor(0xff, 0xff, 0xff), true, QColor(0x00, 0xe0, 0x00), QColor(0xff, 0xff, 0x40), QColor(0xff, 0x60, 0xff), QColor(0xff, 0xa0, 0x40), QColor(0x40, 0xff, 0xff), QColor(0xff, 0xff, 0xff), QColor(0x00, 0x00, 0x80), 0, true};
    } else if (id == QLatin1String("winxp")) {
        pal = makePalette(QColor(0xec, 0xe9, 0xd8), Qt::white, QColor(0xf4, 0xf3, 0xee), Qt::black,
                          QColor(0xf4, 0xf3, 0xee), Qt::black, QColor(0x31, 0x6a, 0xc5), Qt::white,
                          QColor(0xac, 0xa8, 0x99), Qt::white, QColor(0xac, 0xa8, 0x99),
                          QColor(0x71, 0x6f, 0x64), QColor(0x00, 0x66, 0xcc));
        font = makeFont({QStringLiteral("Tahoma"), QStringLiteral("Liberation Sans"), QStringLiteral("DejaVu Sans")},
                        9);
        m_meter = {MeterStyle::Segmented, Qt::white, QColor(0x7f, 0x9d, 0xb9), QColor(0x2f, 0xb3, 0x2f),
                   QColor(0xf0, 0xc8, 0x1e), QColor(0xe0, 0x3a, 0x2a), 2};
        m_frame = {4, QColor(0x00, 0x55, 0xea), QColor(0x00, 0x30, 0xb8), QColor(0x00, 0x48, 0xe0), 8};
        m_graph = {QColor(0xf4, 0xf3, 0xee), QColor(0xe8, 0xe6, 0xdc), QColor(0xd6, 0xd2, 0xbf), QColor(0xfb, 0xfa, 0xf6), QColor(0x08, 0x31, 0xd9), QColor(0x00, 0x00, 0x00), QColor(0x5d, 0x5b, 0x4f), QColor(0x2a, 0x7c, 0xf6), QColor(0x0a, 0x54, 0xe0), QColor(0xff, 0xff, 0xff), false, QColor(0x21, 0xa1, 0x21), QColor(0x7b, 0x4b, 0xc4), QColor(0xc6, 0x3d, 0x0f), QColor(0xe5, 0x97, 0x00), QColor(0x0a, 0x9b, 0xa8), QColor(0xff, 0xff, 0xff), QColor(0x31, 0x6a, 0xc5), 6, false};
    } else { // win7
        pal = makePalette(QColor(0xf0, 0xf0, 0xf0), Qt::white, QColor(0xf5, 0xf8, 0xfc), Qt::black,
                          QColor(0xe9, 0xe9, 0xe9), Qt::black, QColor(0x33, 0x99, 0xff), Qt::white,
                          QColor(0x8d, 0x8d, 0x8d), Qt::white, QColor(0xad, 0xad, 0xad), QColor(0x70, 0x70, 0x70),
                          QColor(0x00, 0x66, 0xcc));
        font = makeFont({QStringLiteral("Segoe UI"), QStringLiteral("Noto Sans"), QStringLiteral("DejaVu Sans")}, 9);
        m_meter = {MeterStyle::Glossy, QColor(0xe6, 0xe6, 0xe6), QColor(0xbc, 0xbc, 0xbc), QColor(0x06, 0xb0, 0x25),
                   QColor(0xe8, 0xb8, 0x00), QColor(0xda, 0x26, 0x26), 2};
        m_frame = {6, QColor(0xb9, 0xd1, 0xea), QColor(0x6d, 0x8f, 0xb3), QColor(0xda, 0xe7, 0xf5), 6};
        m_graph = {QColor(0xe3, 0xec, 0xf7), QColor(0xd6, 0xe2, 0xf1), QColor(0xc3, 0xd4, 0xea), QColor(0xff, 0xff, 0xff), QColor(0x6d, 0x8f, 0xb3), QColor(0x1e, 0x39, 0x5b), QColor(0x5a, 0x6b, 0x80), QColor(0xe6, 0xef, 0xf9), QColor(0xc4, 0xd8, 0xee), QColor(0x1e, 0x39, 0x5b), false, QColor(0x06, 0xb0, 0x25), QColor(0x33, 0x99, 0xff), QColor(0xda, 0x26, 0x26), QColor(0xe8, 0xa4, 0x00), QColor(0x00, 0xa2, 0xb8), QColor(0xe7, 0xea, 0xea), QColor(0x33, 0x99, 0xff), 4, false};
    }

    QApplication::setPalette(pal);
    QApplication::setFont(font);

    QString qss;
    QFile common(QStringLiteral(":/themes/common.qss"));
    if (common.open(QIODevice::ReadOnly))
        qss += QString::fromUtf8(common.readAll());
    QFile file(QStringLiteral(":/themes/%1.qss").arg(id));
    if (file.open(QIODevice::ReadOnly))
        qss += QLatin1Char('\n') + QString::fromUtf8(file.readAll());
    qApp->setStyleSheet(qss);

    emit themeChanged(id);
}
