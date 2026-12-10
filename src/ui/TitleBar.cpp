#include "TitleBar.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QStyleOption>
#include <QToolButton>
#include <QWindow>

TitleBar::TitleBar(QWidget *window, QWidget *parent)
    : QWidget(parent)
    , m_window(window)
{
    setObjectName(QStringLiteral("TitleBar"));
    setAttribute(Qt::WA_StyledBackground, true);
    setProperty("active", true);

    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(6, 3, 4, 3);
    lay->setSpacing(4);

    m_icon = new QLabel(this);
    m_icon->setObjectName(QStringLiteral("TitleBarIcon"));
    m_icon->setPixmap(window->windowIcon().pixmap(16, 16));
    m_icon->setFixedSize(18, 18);
    lay->addWidget(m_icon);

    m_title = new QLabel(this);
    m_title->setObjectName(QStringLiteral("TitleBarText"));
    lay->addWidget(m_title, 1);

    auto makeButton = [this, lay](const char *name, const QString &glyph, const QString &tip) {
        auto *b = new QToolButton(this);
        b->setObjectName(QString::fromLatin1(name));
        b->setText(glyph);
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus);
        b->setAutoRaise(false);
        lay->addWidget(b);
        return b;
    };
    m_min = makeButton("TitleMin", QStringLiteral("–"), tr("Minimize"));
    m_max = makeButton("TitleMax", QStringLiteral("□"), tr("Maximize"));
    m_close = makeButton("TitleClose", QStringLiteral("✕"), tr("Close"));

    connect(m_min, &QToolButton::clicked, this, [this] { m_window->showMinimized(); });
    connect(m_max, &QToolButton::clicked, this, &TitleBar::toggleMaximize);
    connect(m_close, &QToolButton::clicked, this, [this] { m_window->close(); });
}

void TitleBar::setTitle(const QString &title)
{
    m_title->setText(title);
}

void TitleBar::setActive(bool active)
{
    if (property("active").toBool() == active)
        return;
    setProperty("active", active);
    for (QWidget *w : {static_cast<QWidget *>(this), static_cast<QWidget *>(m_title)}) {
        w->style()->unpolish(w);
        w->style()->polish(w);
    }
    update();
}

void TitleBar::updateMaximizeButton()
{
    const bool maxed = m_window->isMaximized();
    m_max->setText(maxed ? QStringLiteral("❒") : QStringLiteral("□"));
    m_max->setToolTip(maxed ? tr("Restore") : tr("Maximize"));
}

void TitleBar::toggleMaximize()
{
    if (m_window->isMaximized())
        m_window->showNormal();
    else
        m_window->showMaximized();
    updateMaximizeButton();
}

void TitleBar::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && m_window->windowHandle()) {
        m_window->windowHandle()->startSystemMove();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void TitleBar::mouseDoubleClickEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        toggleMaximize();
        event->accept();
    }
}

void TitleBar::paintEvent(QPaintEvent *)
{
    // Needed so the style sheet background (gradients) is drawn.
    QStyleOption opt;
    opt.initFrom(this);
    QPainter p(this);
    style()->drawPrimitive(QStyle::PE_Widget, &opt, &p, this);
}
