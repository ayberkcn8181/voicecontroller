#pragma once

#include "AudioTypes.h"

#include <QHash>
#include <QList>
#include <QMap>
#include <QMutex>
#include <QObject>

#include <functional>

// Abstract audio server connection. Concrete backends (PulseAudio, PipeWire)
// run their own event thread and publish state changes into the Qt main
// thread through the protected helpers below. All public methods must be
// called from the main thread.
class AudioBackend : public QObject
{
    Q_OBJECT
public:
    enum class State { Disconnected, Connecting, Ready, Failed };
    Q_ENUM(State)

    explicit AudioBackend(QObject *parent = nullptr);
    ~AudioBackend() override;

    virtual QString name() const = 0;
    virtual void start() = 0;
    virtual void stop() = 0;

    State state() const { return m_state; }
    QString serverInfo() const { return m_serverInfo; }

    // ---- model -------------------------------------------------------
    const QMap<NodeId, AudioNode> &nodes() const { return m_nodes; }
    bool hasNode(NodeId id) const { return m_nodes.contains(id); }
    AudioNode node(NodeId id) const { return m_nodes.value(id); }
    const AudioNode *findByName(const QString &name) const;
    QList<AudioNode> nodesOfKind(NodeKind kind, bool includeHidden = false) const;

    QString defaultSinkName() const { return m_defaultSink; }
    QString defaultSourceName() const { return m_defaultSource; }
    bool isDefault(const AudioNode &n) const;

    QList<Route> routes() const { return m_routes; }
    bool hasRoute(const QString &from, const QString &to) const;

    // Last measured peak (0..1 linear amplitude). Meters for recording
    // streams fall back to the peak of the source they record from.
    float peak(NodeId id) const;

    // ---- control -----------------------------------------------------
    void setVolume(NodeId id, double volume);
    virtual void setMute(NodeId id, bool mute) = 0;
    virtual void setDefault(NodeId id) = 0;
    virtual void moveStream(NodeId stream, NodeId device) = 0;

    // Playback streams can be sent to several outputs at once.
    virtual QList<NodeId> streamTargets(NodeId stream) const;
    virtual void setStreamTargets(NodeId stream, const QList<NodeId> &devices);

    // Virtual devices. `kind` is Sink (virtual output) or Source (virtual mic).
    virtual void createVirtualDevice(NodeKind kind, const QString &name, const QString &description) = 0;
    virtual void removeVirtualDevice(const QString &name) = 0;

    // Loopback "sends" between devices.
    virtual bool canRouteFrom(const AudioNode &n) const;
    virtual bool canRouteTo(const AudioNode &n) const = 0;
    virtual void setRoute(const QString &from, const QString &to, bool enabled) = 0;

    virtual void setMetersEnabled(bool enabled) = 0;

signals:
    void stateChanged(AudioBackend::State state, const QString &message);
    void ready();
    void nodeAdded(const AudioNode &node);
    void nodeChanged(const AudioNode &node);
    void nodeRemoved(NodeId id);
    void defaultsChanged();
    void routesChanged();
    // Which outputs a stream plays on changed without the node itself changing
    // (e.g. an extra PipeWire link was added).
    void streamTargetsChanged();

protected:
    virtual void applyVolumes(NodeId id, const QVector<double> &volumes) = 0;

    // Main thread helpers ------------------------------------------------
    void upsertNode(const AudioNode &node);
    void removeNode(NodeId id);
    void setDefaults(const QString &sink, const QString &source);
    void setRoutesList(const QList<Route> &routes);
    void setState(State state, const QString &message = QString());
    void clearModel();

    // Thread safe helpers --------------------------------------------------
    void storePeak(NodeId id, float value);
    void clearPeak(NodeId id);
    void postToMain(std::function<void()> fn);

    QString m_serverInfo;

private:
    State m_state = State::Disconnected;
    QMap<NodeId, AudioNode> m_nodes;
    QString m_defaultSink;
    QString m_defaultSource;
    QList<Route> m_routes;

    mutable QMutex m_peakMutex;
    QHash<NodeId, float> m_peaks;
};
