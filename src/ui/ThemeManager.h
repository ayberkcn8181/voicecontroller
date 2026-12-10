#pragma once

#include <QColor>
#include <QObject>
#include <QStringList>

// Applies one of the bundled looks (palette + font + Qt style sheet) to the
// whole application and exposes the colours custom painted widgets need.
class ThemeManager : public QObject
{
    Q_OBJECT
public:
    enum class MeterStyle { Smooth, Segmented, Classic, Glossy };

    struct MeterLook {
        MeterStyle style = MeterStyle::Smooth;
        QColor background;
        QColor border;
        QColor low;
        QColor mid;
        QColor high;
        int radius = 0;
    };

    // Window frame drawn around the frameless main window.
    struct FrameLook {
        int width = 1;
        QColor light;  // top / left
        QColor dark;   // bottom / right
        QColor inner;  // second line (0 alpha = none)
        int radius = 0;
    };

    // Colours of the blueprint (node graph) editor.
    struct GraphLook {
        QColor background;
        QColor gridMinor;
        QColor gridMajor;
        QColor body;
        QColor bodyBorder;
        QColor text;
        QColor subText;
        QColor headerTop;
        QColor headerBottom;
        QColor headerText;
        bool headerHorizontal = false; // gradient direction (Windows 95 title bars run left to right)
        QColor input;
        QColor app;
        QColor output;
        QColor record;
        QColor virtualDevice;
        QColor track;
        QColor selection;
        int radius = 8;
        bool bevel = false; // classic 3D borders
    };

    static ThemeManager *instance();
    static QStringList themeIds();
    static QString displayName(const QString &id);

    void apply(const QString &id);
    QString current() const { return m_current; }
    MeterLook meterLook() const { return m_meter; }
    FrameLook frameLook() const { return m_frame; }
    GraphLook graphLook() const { return m_graph; }
    bool isRetro() const;

signals:
    void themeChanged(const QString &id);

private:
    ThemeManager() = default;
    QString m_current;
    MeterLook m_meter;
    FrameLook m_frame;
    GraphLook m_graph;
};
