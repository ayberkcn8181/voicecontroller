#pragma once

#include <QElapsedTimer>
#include <QWidget>

// Level meter painted according to the current theme. Feed it linear peak
// values (0..1) at a steady rate; it handles dB scaling, decay and peak hold.
class VuMeter : public QWidget
{
    Q_OBJECT
public:
    explicit VuMeter(Qt::Orientation orientation, QWidget *parent = nullptr);

    void setLevel(float linearPeak);
    void setActive(bool active);

    // Maps a linear peak to a 0..1 meter position on a -60..0 dB scale.
    static double toPosition(float linear);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:

    Qt::Orientation m_orientation;
    double m_level = 0.0; // displayed position 0..1
    double m_hold = 0.0;
    QElapsedTimer m_holdTimer;
    bool m_active = true;
};
