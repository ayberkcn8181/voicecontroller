#pragma once

#include "core/AudioBackend.h"

#include <QHash>
#include <QSet>
#include <QStringList>
#include <QTimer>

#include <atomic>

struct pa_threaded_mainloop;
struct pa_context;
struct pa_stream;

// PulseAudio client backend. Works with a real PulseAudio daemon as well as
// with PipeWire through pipewire-pulse. Virtual devices, sends and multi
// output streams are implemented with server side modules (null-sink,
// remap-source, loopback, combine-sink).
class PulseBackend : public AudioBackend
{
    Q_OBJECT
public:
    explicit PulseBackend(QObject *parent = nullptr);
    ~PulseBackend() override;

    QString name() const override { return QStringLiteral("PulseAudio"); }
    void start() override;
    void stop() override;

    void setMute(NodeId id, bool mute) override;
    void setDefault(NodeId id) override;
    void moveStream(NodeId stream, NodeId device) override;

    QList<NodeId> streamTargets(NodeId stream) const override;
    void setStreamTargets(NodeId stream, const QList<NodeId> &devices) override;

    void createVirtualDevice(NodeKind kind, const QString &name, const QString &description) override;
    void removeVirtualDevice(const QString &name) override;

    bool canRouteTo(const AudioNode &n) const override;
    void setRoute(const QString &from, const QString &to, bool enabled) override;

    void setMetersEnabled(bool enabled) override;

    // Encoding of PulseAudio indices into NodeId.
    static NodeId makeId(NodeKind kind, quint32 index) { return (NodeId(kind) << 32) | index; }
    static quint32 indexOf(NodeId id) { return quint32(id & 0xffffffffu); }
    static NodeKind kindOf(NodeId id) { return NodeKind(id >> 32); }

    // ---- internals shared with the C callbacks (pulse thread) ------------
    struct ModuleInfo {
        quint32 index = 0;
        QString name;
        QString args;
    };
    struct Meter;
    struct NodeExtra {
        quint32 ownerModule = 0xffffffffu;
        QString monitorName; // sinks: name of the monitor source
        QString role;        // voicecontroller.role property
    };

    void onContextState();
    void onSubscription(int facility, int type, quint32 index);
    void requestAll(bool initial);
    void requestModules();
    void requestServerInfo(bool initial = false);
    void initialRequestDone();
    void publishNode(const AudioNode &node, const NodeExtra &extra);
    void publishRemoved(NodeId id);
    void publishModules(const QVector<ModuleInfo> &modules);
    void publishServerInfo(const QString &info, const QString &defSink, const QString &defSource);

    // meters (pulse thread)
    void ensureMeter(NodeId id, const QString &device, quint32 streamIndex);
    void dropMeter(NodeId id);
    void meterRead(Meter *m);

    pa_context *context() const { return m_ctx; }
    std::atomic<bool> m_metersOn{true};
    QHash<quint32, quint32> m_sinkMonitorIdx; // pulse thread: sink -> monitor source idx
    QHash<quint32, quint32> m_streamSink;     // pulse thread: sink input -> sink
    quint32 m_ownClient = 0xffffffffu;

protected:
    void applyVolumes(NodeId id, const QVector<double> &volumes) override;

private:
    void lock() const;
    void unlock() const;
    void loadModule(const QString &module, const QString &args);
    void unloadModule(quint32 index);
    void recomputeRoutes();
    void cleanupMixSinks();
    QString routeInputName(const QString &visibleName) const;
    QString routeSourceName(const QString &visibleName) const;
    static QString sanitize(const QString &s);

    pa_threaded_mainloop *m_loop = nullptr;
    pa_context *m_ctx = nullptr;
    int m_initPending = 0;
    bool m_reportedReady = false;

    // pulse thread only
    QHash<NodeId, Meter *> m_meters;

    // main thread
    QHash<NodeId, NodeExtra> m_extra;
    QHash<quint32, ModuleInfo> m_modules;
    QHash<QString, QStringList> m_mixSlaves;  // combine sink name -> slave sink names
    QMultiHash<QString, NodeId> m_pendingMixMoves;
    QSet<QString> m_mixUnusedOnce;
    QTimer m_cleanupTimer;
};
