#pragma once

#include <QHash>
#include <QObject>
#include <QSettings>

// Thin typed wrapper around QSettings. Emits changed() whenever a value is
// written so views can react.
class AppSettings : public QObject
{
    Q_OBJECT
public:
    static AppSettings *instance();

    QString theme() const;           // modern-light, modern-dark, win95, winxp, win7
    void setTheme(const QString &id);

    QString layout() const;          // strips, list, blueprint
    void setLayout(const QString &id);

    QString language() const;        // system, tr, en
    void setLanguage(const QString &id);

    QString backend() const;         // auto, pipewire, pulse
    void setBackend(const QString &id);

    bool metersEnabled() const;
    void setMetersEnabled(bool on);

    int maxVolume() const;           // percent, 100 or 150
    void setMaxVolume(int percent);

    bool customTitleBar() const;
    void setCustomTitleBar(bool on);

    QByteArray windowGeometry() const;
    void setWindowGeometry(const QByteArray &g);

    QSettings &raw() { return m_settings; }

    // Session-only value (e.g. from the command line); not written to disk.
    // Cleared again as soon as the user changes that setting in the UI.
    void setOverride(const QString &key, const QVariant &value);

    static const char *const kTheme;
    static const char *const kLayout;
    static const char *const kLanguage;
    static const char *const kBackend;

signals:
    void changed(const QString &key);

private:
    AppSettings();
    void write(const QString &key, const QVariant &value);
    QVariant read(const QString &key, const QVariant &def) const;
    QSettings m_settings;
    QHash<QString, QVariant> m_overrides;
};
