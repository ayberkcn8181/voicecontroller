#pragma once

#include <QWidget>

class QLabel;
class QToolButton;

// Themed replacement for the window manager title bar (used when the main
// window runs frameless). Look comes from the style sheet: #TitleBar,
// #TitleBarText, #TitleMin, #TitleMax, #TitleClose.
class TitleBar : public QWidget
{
    Q_OBJECT
public:
    explicit TitleBar(QWidget *window, QWidget *parent = nullptr);

    void setTitle(const QString &title);
    void setActive(bool active);
    void updateMaximizeButton();

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void toggleMaximize();

    QWidget *m_window;
    QLabel *m_icon;
    QLabel *m_title;
    QToolButton *m_min;
    QToolButton *m_max;
    QToolButton *m_close;
};
