#include "AudioBackend.h"

#include <QMetaObject>
#include <QMutexLocker>

AudioBackend::AudioBackend(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<AudioNode>();
}

AudioBackend::~AudioBackend() = default;

const AudioNode *AudioBackend::findByName(const QString &name) const
{
    for (auto it = m_nodes.cbegin(); it != m_nodes.cend(); ++it) {
        if (it->name == name && it->isDevice())
            return &it.value();
    }
    return nullptr;
}

QList<AudioNode> AudioBackend::nodesOfKind(NodeKind kind, bool includeHidden) const
{
    QList<AudioNode> out;
    for (const auto &n : m_nodes) {
        if (n.kind == kind && (includeHidden || !n.hidden))
            out.append(n);
    }
    return out;
}

bool AudioBackend::isDefault(const AudioNode &n) const
{
    if (n.kind == NodeKind::Sink)
        return !m_defaultSink.isEmpty() && n.name == m_defaultSink;
    if (n.kind == NodeKind::Source)
        return !m_defaultSource.isEmpty() && n.name == m_defaultSource;
    return false;
}

bool AudioBackend::hasRoute(const QString &from, const QString &to) const
{
    return m_routes.contains(Route{from, to});
}

float AudioBackend::peak(NodeId id) const
{
    auto it = m_nodes.constFind(id);
    if (it != m_nodes.cend() && it->kind == NodeKind::CaptureStream)
        id = it->target;
    QMutexLocker lock(&m_peakMutex);
    return m_peaks.value(id, 0.0f);
}

void AudioBackend::setVolume(NodeId id, double volume)
{
    auto it = m_nodes.find(id);
    if (it == m_nodes.end() || it->volumes.isEmpty())
        return;

    volume = qMax(0.0, volume);
    const double current = it->volume();
    QVector<double> vols = it->volumes;
    if (current <= 0.0001) {
        // Balance information was lost at 0 volume; reset all channels.
        vols.fill(volume);
    } else {
        // Keep the balance between channels.
        for (double &v : vols)
            v = v / current * volume;
    }
    it->volumes = vols;
    applyVolumes(id, vols);
}

QList<NodeId> AudioBackend::streamTargets(NodeId stream) const
{
    const auto n = m_nodes.value(stream);
    if (n.target == InvalidNode)
        return {};
    return {n.target};
}

void AudioBackend::setStreamTargets(NodeId stream, const QList<NodeId> &devices)
{
    if (!devices.isEmpty())
        moveStream(stream, devices.first());
}

bool AudioBackend::canRouteFrom(const AudioNode &n) const
{
    return n.isDevice() && !n.hidden;
}

void AudioBackend::upsertNode(const AudioNode &node)
{
    const bool existed = m_nodes.contains(node.id);
    m_nodes.insert(node.id, node);
    if (existed)
        emit nodeChanged(node);
    else
        emit nodeAdded(node);
}

void AudioBackend::removeNode(NodeId id)
{
    if (m_nodes.remove(id) > 0) {
        clearPeak(id);
        emit nodeRemoved(id);
    }
}

void AudioBackend::setDefaults(const QString &sink, const QString &source)
{
    if (sink == m_defaultSink && source == m_defaultSource)
        return;
    m_defaultSink = sink;
    m_defaultSource = source;
    emit defaultsChanged();
}

void AudioBackend::setRoutesList(const QList<Route> &routes)
{
    if (routes == m_routes)
        return;
    m_routes = routes;
    emit routesChanged();
}

void AudioBackend::setState(State state, const QString &message)
{
    m_state = state;
    emit stateChanged(state, message);
}

void AudioBackend::clearModel()
{
    const auto ids = m_nodes.keys();
    for (NodeId id : ids)
        removeNode(id);
    m_routes.clear();
    m_defaultSink.clear();
    m_defaultSource.clear();
    QMutexLocker lock(&m_peakMutex);
    m_peaks.clear();
}

void AudioBackend::storePeak(NodeId id, float value)
{
    QMutexLocker lock(&m_peakMutex);
    m_peaks.insert(id, value);
}

void AudioBackend::clearPeak(NodeId id)
{
    QMutexLocker lock(&m_peakMutex);
    m_peaks.remove(id);
}

void AudioBackend::postToMain(std::function<void()> fn)
{
    QMetaObject::invokeMethod(this, std::move(fn), Qt::QueuedConnection);
}
