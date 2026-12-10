#include "AppSettings.h"

AppSettings *AppSettings::instance()
{
    static AppSettings *s = new AppSettings;
    return s;
}

const char *const AppSettings::kTheme = "ui/theme";
const char *const AppSettings::kLayout = "ui/layout";
const char *const AppSettings::kLanguage = "ui/language";
const char *const AppSettings::kBackend = "audio/backend";

AppSettings::AppSettings()
    : m_settings(QStringLiteral("voicecontroller"), QStringLiteral("voicecontroller"))
{
    // The project used to be called "proje005": carry its settings over once.
    if (m_settings.allKeys().isEmpty()) {
        QSettings legacy(QStringLiteral("proje005"), QStringLiteral("proje005"));
        const QStringList keys = legacy.allKeys();
        for (const QString &key : keys)
            m_settings.setValue(key, legacy.value(key));
        if (!keys.isEmpty())
            m_settings.sync();
    }
}

QVariant AppSettings::read(const QString &key, const QVariant &def) const
{
    const auto it = m_overrides.constFind(key);
    if (it != m_overrides.cend())
        return *it;
    return m_settings.value(key, def);
}

void AppSettings::write(const QString &key, const QVariant &value)
{
    const QVariant before = read(key, QVariant());
    m_overrides.remove(key);
    m_settings.setValue(key, value);
    if (before != value)
        emit changed(key);
}

void AppSettings::setOverride(const QString &key, const QVariant &value)
{
    m_overrides.insert(key, value);
}

QString AppSettings::theme() const
{
    return read(QStringLiteral("ui/theme"), QStringLiteral("modern-dark")).toString();
}

void AppSettings::setTheme(const QString &id)
{
    write(QStringLiteral("ui/theme"), id);
}

QString AppSettings::layout() const
{
    return read(QStringLiteral("ui/layout"), QStringLiteral("strips")).toString();
}

void AppSettings::setLayout(const QString &id)
{
    write(QStringLiteral("ui/layout"), id);
}

QString AppSettings::language() const
{
    return read(QStringLiteral("ui/language"), QStringLiteral("system")).toString();
}

void AppSettings::setLanguage(const QString &id)
{
    write(QStringLiteral("ui/language"), id);
}

QString AppSettings::backend() const
{
    return read(QStringLiteral("audio/backend"), QStringLiteral("auto")).toString();
}

void AppSettings::setBackend(const QString &id)
{
    write(QStringLiteral("audio/backend"), id);
}

bool AppSettings::metersEnabled() const
{
    return read(QStringLiteral("audio/meters"), true).toBool();
}

void AppSettings::setMetersEnabled(bool on)
{
    write(QStringLiteral("audio/meters"), on);
}

int AppSettings::maxVolume() const
{
    return read(QStringLiteral("audio/maxVolume"), 150).toInt();
}

void AppSettings::setMaxVolume(int percent)
{
    write(QStringLiteral("audio/maxVolume"), percent);
}

bool AppSettings::customTitleBar() const
{
    return read(QStringLiteral("ui/customTitleBar"), true).toBool();
}

void AppSettings::setCustomTitleBar(bool on)
{
    write(QStringLiteral("ui/customTitleBar"), on);
}

QByteArray AppSettings::windowGeometry() const
{
    return m_settings.value(QStringLiteral("ui/geometry")).toByteArray();
}

void AppSettings::setWindowGeometry(const QByteArray &g)
{
    m_settings.setValue(QStringLiteral("ui/geometry"), g);
}
