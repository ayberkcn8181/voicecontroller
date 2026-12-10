#include "RouteManager.h"

#include "AppSettings.h"
#include "AudioBackend.h"

#include <QDateTime>
#include <QRegularExpression>

NodeKind VirtualDeviceSpec::kind() const
{
    switch (type) {
    case VirtualType::VirtualOutput:
    case VirtualType::MergeOutputs:
    case VirtualType::CloneOutput:
        return NodeKind::Sink;
    default:
        return NodeKind::Source;
    }
}

QList<Route> VirtualDeviceSpec::impliedRoutes() const
{
    QList<Route> out;
    for (const QString &m : members) {
        switch (type) {
        case VirtualType::MergeOutputs:
        case VirtualType::CloneOutput:
            out.append(Route{name, m}); // our output feeds the real outputs
            break;
        case VirtualType::MergeInputs:
        case VirtualType::CloneInput:
            out.append(Route{m, name}); // the real inputs feed our microphone
            break;
        default:
            break;
        }
    }
    return out;
}

RouteManager::RouteManager(QObject *parent)
    : QObject(parent)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(300);
    connect(&m_debounce, &QTimer::timeout, this, &RouteManager::reconcile);
    m_periodic.setInterval(3000);
    connect(&m_periodic, &QTimer::timeout, this, &RouteManager::reconcile);
    load();
}

void RouteManager::setBackend(AudioBackend *backend)
{
    if (m_backend)
        disconnect(m_backend, nullptr, this, nullptr);
    m_backend = backend;
    m_attempts.clear();
    if (!m_backend)
        return;
    connect(m_backend, &AudioBackend::ready, this, &RouteManager::scheduleReconcile);
    connect(m_backend, &AudioBackend::nodeAdded, this, &RouteManager::scheduleReconcile);
    connect(m_backend, &AudioBackend::nodeRemoved, this, &RouteManager::scheduleReconcile);
    connect(m_backend, &AudioBackend::routesChanged, this, &RouteManager::scheduleReconcile);
    m_periodic.start();
    scheduleReconcile();
}

bool RouteManager::isManagedDevice(const QString &name) const
{
    for (const auto &d : m_devices) {
        if (d.name == name)
            return true;
    }
    return false;
}

QString RouteManager::createDevice(VirtualDeviceSpec spec)
{
    if (spec.description.trimmed().isEmpty())
        spec.description = typeLabel(spec.type);
    if (spec.name.isEmpty())
        spec.name = uniqueName(spec.description);
    m_devices.append(spec);
    for (const Route &r : spec.impliedRoutes()) {
        if (!m_routes.contains(r))
            m_routes.append(r);
    }
    save();
    if (m_backend)
        m_backend->createVirtualDevice(spec.kind(), spec.name, spec.description);
    m_attempts.insert(QStringLiteral("dev:") + spec.name, QDateTime::currentMSecsSinceEpoch());
    emit devicesChanged();
    scheduleReconcile();
    return spec.name;
}

void RouteManager::removeDevice(const QString &name)
{
    m_devices.erase(std::remove_if(m_devices.begin(), m_devices.end(),
                                   [&](const VirtualDeviceSpec &d) { return d.name == name; }),
                    m_devices.end());
    m_routes.erase(std::remove_if(m_routes.begin(), m_routes.end(),
                                  [&](const Route &r) { return r.from == name || r.to == name; }),
                   m_routes.end());
    save();
    if (m_backend)
        m_backend->removeVirtualDevice(name);
    emit devicesChanged();
}

void RouteManager::setRoute(const QString &from, const QString &to, bool enabled)
{
    const Route r{from, to};
    if (enabled) {
        if (!m_routes.contains(r))
            m_routes.append(r);
    } else {
        m_routes.removeAll(r);
    }
    save();
    if (m_backend) {
        m_backend->setRoute(from, to, enabled);
        m_attempts.insert(QStringLiteral("route:%1>%2").arg(from, to), QDateTime::currentMSecsSinceEpoch());
    }
}

void RouteManager::scheduleReconcile()
{
    m_debounce.start();
}

bool RouteManager::mayAttempt(const QString &key)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const qint64 last = m_attempts.value(key, 0);
    if (now - last < 4000)
        return false;
    m_attempts.insert(key, now);
    return true;
}

void RouteManager::reconcile()
{
    if (!m_backend || m_backend->state() != AudioBackend::State::Ready)
        return;

    for (const auto &d : std::as_const(m_devices)) {
        if (!m_backend->findByName(d.name) && mayAttempt(QStringLiteral("dev:") + d.name))
            m_backend->createVirtualDevice(d.kind(), d.name, d.description);
    }
    for (const Route &r : std::as_const(m_routes)) {
        const AudioNode *from = m_backend->findByName(r.from);
        const AudioNode *to = m_backend->findByName(r.to);
        if (!from || !to || m_backend->hasRoute(r.from, r.to) || !m_backend->canRouteTo(*to))
            continue;
        if (mayAttempt(QStringLiteral("route:%1>%2").arg(r.from, r.to)))
            m_backend->setRoute(r.from, r.to, true);
    }
}

QString RouteManager::uniqueName(const QString &description) const
{
    QString slug = description.toLower();
    slug.replace(QRegularExpression(QStringLiteral("[^a-z0-9]+")), QStringLiteral("_"));
    slug = slug.left(24);
    while (slug.startsWith(QLatin1Char('_')))
        slug.remove(0, 1);
    while (slug.endsWith(QLatin1Char('_')))
        slug.chop(1);
    if (slug.isEmpty())
        slug = QStringLiteral("device");
    const QString base = QStringLiteral("voicecontroller_") + slug;
    QString name = base;
    int i = 2;
    auto taken = [&](const QString &n) {
        if (isManagedDevice(n))
            return true;
        return m_backend && m_backend->findByName(n) != nullptr;
    };
    while (taken(name))
        name = base + QLatin1Char('_') + QString::number(i++);
    return name;
}

void RouteManager::load()
{
    QSettings &s = AppSettings::instance()->raw();
    const int n = s.beginReadArray(QStringLiteral("virtualDevices"));
    for (int i = 0; i < n; ++i) {
        s.setArrayIndex(i);
        VirtualDeviceSpec d;
        d.name = s.value(QStringLiteral("name")).toString();
        d.description = s.value(QStringLiteral("description")).toString();
        d.type = VirtualType(s.value(QStringLiteral("type")).toInt());
        d.members = s.value(QStringLiteral("members")).toStringList();
        if (!d.name.isEmpty())
            m_devices.append(d);
    }
    s.endArray();
    const int r = s.beginReadArray(QStringLiteral("routes"));
    for (int i = 0; i < r; ++i) {
        s.setArrayIndex(i);
        Route route{s.value(QStringLiteral("from")).toString(), s.value(QStringLiteral("to")).toString()};
        if (!route.from.isEmpty() && !route.to.isEmpty() && !m_routes.contains(route))
            m_routes.append(route);
    }
    s.endArray();
}

void RouteManager::save()
{
    QSettings &s = AppSettings::instance()->raw();
    // Drop old entries first, otherwise shorter lists leave stale items behind.
    s.remove(QStringLiteral("virtualDevices"));
    s.remove(QStringLiteral("routes"));
    s.beginWriteArray(QStringLiteral("virtualDevices"), int(m_devices.size()));
    for (int i = 0; i < m_devices.size(); ++i) {
        s.setArrayIndex(i);
        s.setValue(QStringLiteral("name"), m_devices[i].name);
        s.setValue(QStringLiteral("description"), m_devices[i].description);
        s.setValue(QStringLiteral("type"), int(m_devices[i].type));
        s.setValue(QStringLiteral("members"), m_devices[i].members);
    }
    s.endArray();
    s.beginWriteArray(QStringLiteral("routes"), int(m_routes.size()));
    for (int i = 0; i < m_routes.size(); ++i) {
        s.setArrayIndex(i);
        s.setValue(QStringLiteral("from"), m_routes[i].from);
        s.setValue(QStringLiteral("to"), m_routes[i].to);
    }
    s.endArray();
    s.sync();
}

QString RouteManager::typeLabel(VirtualType type)
{
    switch (type) {
    case VirtualType::VirtualOutput: return tr("Virtual output");
    case VirtualType::VirtualInput: return tr("Virtual microphone");
    case VirtualType::MergeOutputs: return tr("Merged outputs");
    case VirtualType::MergeInputs: return tr("Merged inputs");
    case VirtualType::CloneOutput: return tr("Cloned output");
    case VirtualType::CloneInput: return tr("Cloned input");
    }
    return {};
}

QString RouteManager::typeDescription(VirtualType type)
{
    switch (type) {
    case VirtualType::VirtualOutput:
        return tr("An empty output device. Send applications to it and route it to any real output.");
    case VirtualType::VirtualInput:
        return tr("A virtual microphone. Route inputs or outputs into it and select it in any recording application.");
    case VirtualType::MergeOutputs:
        return tr("One output that plays everything it receives on all selected outputs at the same time.");
    case VirtualType::MergeInputs:
        return tr("One microphone that mixes all selected inputs together.");
    case VirtualType::CloneOutput:
        return tr("A copy of an output with its own independent volume and mute.");
    case VirtualType::CloneInput:
        return tr("A copy of an input with its own independent volume and mute.");
    }
    return {};
}
