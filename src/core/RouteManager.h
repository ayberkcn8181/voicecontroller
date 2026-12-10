#pragma once

#include "AudioTypes.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>

class AudioBackend;

// What a managed virtual device is for. All of them are built from two
// primitives: a virtual sink / virtual source plus loopback routes.
enum class VirtualType {
    VirtualOutput, // empty virtual output that applications can play into
    VirtualInput,  // virtual microphone that devices can be routed into
    MergeOutputs,  // one output that plays on several outputs
    MergeInputs,   // one microphone that mixes several inputs
    CloneOutput,   // copy of an output with its own volume
    CloneInput,    // copy of an input with its own volume
};

struct VirtualDeviceSpec {
    QString name;        // node name, generated when empty
    QString description; // label shown to the user
    VirtualType type = VirtualType::VirtualOutput;
    QStringList members; // device names (merge / clone source)

    NodeKind kind() const;
    QList<Route> impliedRoutes() const;
};

// Keeps user created virtual devices and routes persistent: stores them in
// the settings and re-creates whatever is missing whenever the audio server
// is (re)connected.
class RouteManager : public QObject
{
    Q_OBJECT
public:
    explicit RouteManager(QObject *parent = nullptr);

    void setBackend(AudioBackend *backend);
    AudioBackend *backend() const { return m_backend; }

    QList<VirtualDeviceSpec> devices() const { return m_devices; }
    bool isManagedDevice(const QString &name) const;
    QString createDevice(VirtualDeviceSpec spec);
    void removeDevice(const QString &name);

    QList<Route> savedRoutes() const { return m_routes; }
    void setRoute(const QString &from, const QString &to, bool enabled);

    static QString typeLabel(VirtualType type);
    static QString typeDescription(VirtualType type);

signals:
    void devicesChanged();

private:
    void load();
    void save();
    void scheduleReconcile();
    void reconcile();
    bool mayAttempt(const QString &key);
    QString uniqueName(const QString &description) const;

    QPointer<AudioBackend> m_backend;
    QList<VirtualDeviceSpec> m_devices;
    QList<Route> m_routes;
    QHash<QString, qint64> m_attempts;
    QTimer m_debounce;
    QTimer m_periodic;
};
