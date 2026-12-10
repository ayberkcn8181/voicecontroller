#pragma once

#include "core/AudioBackend.h"

#include <QHash>
#include <QSet>
#include <QTimer>

#include <atomic>

struct pw_thread_loop;
struct pw_context;
struct pw_core;
struct pw_registry;
struct pw_proxy;

// Native PipeWire backend. Talks to the PipeWire daemon directly:
//  * volumes through node Props or device Route params (like wpctl),
//  * stream moves / default devices through the "default" metadata,
//  * sends and multi output streams through port links (like pw-link),
//  * virtual devices through null-audio-sink adapter nodes.
class PipeWireBackend : public AudioBackend
{
    Q_OBJECT
public:
    explicit PipeWireBackend(QObject *parent = nullptr);
    ~PipeWireBackend() override;

    // True when a PipeWire daemon accepts connections.
    static bool isAvailable();

    QString name() const override { return QStringLiteral("PipeWire"); }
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

    // ---- internals used by the C callbacks (PipeWire thread) ------------
    struct PwNode;
    struct PwDevice;
    struct PwPort {
        quint32 id = 0;
        quint32 node = 0;
        bool output = false;
        bool monitor = false;
        QString channel;
    };
    struct PwLink {
        quint32 id = 0;
        quint32 outNode = 0, outPort = 0, inNode = 0, inPort = 0;
    };
    struct Meter;

    void onGlobal(quint32 id, const char *type, const struct spa_dict *props);
    void onGlobalRemove(quint32 id);
    void onNodeInfo(PwNode *n, const struct spa_dict *props);
    void onNodeProps(PwNode *n, const struct spa_pod *param);
    void onDeviceRoute(PwDevice *d, const struct spa_pod *param);
    void onMetadata(quint32 subject, const char *key, const char *value);
    void onCoreDone(int seq);
    void onCoreError(quint32 id, int res, const char *message);
    void onMeterProcess(Meter *m);

protected:
    void applyVolumes(NodeId id, const QVector<double> &volumes) override;

private:
    void lock() const;
    void unlock() const;
    void publish(PwNode *n);
    void scheduleGraphRefresh();
    void refreshGraph();
    void createMeter(PwNode *n);
    void destroyMeter(quint32 nodeId);
    void destroyNodeObj(PwNode *n);
    bool setDeviceRoute(PwNode *n, const float *volumes, int channels, const bool *mute);
    void setNodeProps(PwNode *n, const float *volumes, int channels, const bool *mute);
    void linkNodes(quint32 outNode, quint32 inNode);
    void unlinkNodes(quint32 outNode, quint32 inNode);
    PwNode *pwNodeByName(const QString &name) const;
    QList<quint32> linkedTargets(quint32 nodeId, bool downstream) const;

    pw_thread_loop *m_loop = nullptr;
    pw_context *m_context = nullptr;
    pw_core *m_core = nullptr;
    pw_registry *m_registry = nullptr;
    pw_proxy *m_metadata = nullptr;
    quint32 m_metadataId = 0;
    void *m_hooks = nullptr; // private listener storage
    int m_syncSeq = -1;
    int m_syncStage = 0;
    std::atomic<bool> m_metersOn{true};

    // PipeWire thread (accessed from the main thread under lock())
    QHash<quint32, PwNode *> m_pwNodes;
    QHash<quint32, PwDevice *> m_devices;
    QHash<quint32, PwPort> m_ports;
    QHash<quint32, PwLink> m_links;
    QHash<quint32, Meter *> m_meters;
    QSet<quint32> m_meterNodes;
    QList<pw_proxy *> m_created;
    QString m_defaultSink, m_defaultSource;

    // main thread
    QTimer m_graphTimer;
    QSet<NodeId> m_inputCapableSources; // virtual sources that accept links
    QHash<quint32, QList<quint32>> m_lastTargets;
};
