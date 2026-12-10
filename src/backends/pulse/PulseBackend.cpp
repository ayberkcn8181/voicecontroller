#include "PulseBackend.h"

#include <QCoreApplication>
#include <QDebug>

#include <pulse/pulseaudio.h>

#include <algorithm>
#include <cmath>

namespace {

struct Req {
    PulseBackend *self;
    bool initial;
};

struct ModuleCollector {
    PulseBackend *self;
    bool initial;
    QVector<PulseBackend::ModuleInfo> modules;
};

void op(pa_operation *o)
{
    if (o)
        pa_operation_unref(o);
}

QString prop(const pa_proplist *p, const char *key)
{
    const char *v = p ? pa_proplist_gets(p, key) : nullptr;
    return v ? QString::fromUtf8(v) : QString();
}

QVector<double> toVolumes(const pa_cvolume &cv)
{
    QVector<double> v;
    v.reserve(cv.channels);
    for (int i = 0; i < cv.channels; ++i)
        v.append(double(cv.values[i]) / PA_VOLUME_NORM);
    return v;
}

// Minimal pa_modargs style parser: key=value pairs, values may be quoted.
QHash<QString, QString> parseModArgs(const QString &s)
{
    QHash<QString, QString> out;
    int i = 0;
    const int n = s.size();
    while (i < n) {
        while (i < n && s[i].isSpace())
            ++i;
        int keyStart = i;
        while (i < n && s[i] != QLatin1Char('=') && !s[i].isSpace())
            ++i;
        const QString key = s.mid(keyStart, i - keyStart);
        if (i >= n || s[i] != QLatin1Char('=')) {
            ++i;
            continue;
        }
        ++i; // '='
        QString val;
        if (i < n && (s[i] == QLatin1Char('\'') || s[i] == QLatin1Char('"'))) {
            const QChar q = s[i++];
            while (i < n && s[i] != q)
                val += s[i++];
            ++i;
        } else {
            while (i < n && !s[i].isSpace())
                val += s[i++];
        }
        if (!key.isEmpty())
            out.insert(key, val);
    }
    return out;
}

const char *kAppId = "voicecontroller";
const char *kRoleKey = "voicecontroller.role";
// Markers written by older versions (project code name "proje005").
const char *kLegacyAppId = "proje005";
const char *kLegacyRoleKey = "proje005.role";

QString roleOf(const pa_proplist *p)
{
    const QString role = prop(p, kRoleKey);
    return role.isEmpty() ? prop(p, kLegacyRoleKey) : role;
}

bool isMixSinkName(const QString &name)
{
    return name.startsWith(QLatin1String("voicecontroller_mix_")) || name.startsWith(QLatin1String("proje005_mix_"));
}

bool isForeignHelperStream(const pa_proplist *p)
{
    const QString appId = prop(p, PA_PROP_APPLICATION_ID);
    return appId == QLatin1String(kAppId) || appId == QLatin1String(kLegacyAppId)
           || appId == QLatin1String("org.PulseAudio.pavucontrol");
}

} // namespace

struct PulseBackend::Meter {
    PulseBackend *self = nullptr;
    NodeId id = InvalidNode;
    pa_stream *stream = nullptr;
    QString device;
    quint32 streamIndex = PA_INVALID_INDEX;
};

// ---------------------------------------------------------------------------
// C callbacks (run in the PulseAudio mainloop thread)
// ---------------------------------------------------------------------------

static void contextStateCb(pa_context *, void *ud)
{
    static_cast<PulseBackend *>(ud)->onContextState();
}

static void subscribeCb(pa_context *, pa_subscription_event_type_t t, uint32_t idx, void *ud)
{
    static_cast<PulseBackend *>(ud)->onSubscription(t & PA_SUBSCRIPTION_EVENT_FACILITY_MASK,
                                                    t & PA_SUBSCRIPTION_EVENT_TYPE_MASK, idx);
}

static void sinkInfoCb(pa_context *, const pa_sink_info *i, int eol, void *ud)
{
    auto *r = static_cast<Req *>(ud);
    PulseBackend *self = r->self;
    if (eol != 0) {
        if (r->initial)
            self->initialRequestDone();
        delete r;
        return;
    }
    AudioNode n;
    n.id = PulseBackend::makeId(NodeKind::Sink, i->index);
    n.kind = NodeKind::Sink;
    n.name = QString::fromUtf8(i->name);
    n.description = QString::fromUtf8(i->description);
    n.iconName = prop(i->proplist, PA_PROP_DEVICE_ICON_NAME);
    n.volumes = toVolumes(i->volume);
    n.muted = i->mute;
    n.isVirtual = i->card == PA_INVALID_INDEX;

    PulseBackend::NodeExtra extra;
    extra.ownerModule = i->owner_module;
    extra.monitorName = QString::fromUtf8(i->monitor_source_name);
    extra.role = roleOf(i->proplist);
    n.isOurs = extra.role == QLatin1String("virtual");
    n.hidden = extra.role == QLatin1String("backing") || extra.role == QLatin1String("mix");

    self->m_sinkMonitorIdx.insert(i->index, i->monitor_source);
    if (!n.hidden)
        self->ensureMeter(n.id, QString::number(i->monitor_source), PA_INVALID_INDEX);
    self->publishNode(n, extra);
}

static void sourceInfoCb(pa_context *, const pa_source_info *i, int eol, void *ud)
{
    auto *r = static_cast<Req *>(ud);
    PulseBackend *self = r->self;
    if (eol != 0) {
        if (r->initial)
            self->initialRequestDone();
        delete r;
        return;
    }
    if (i->monitor_of_sink != PA_INVALID_INDEX)
        return; // monitors are represented by their sink

    AudioNode n;
    n.id = PulseBackend::makeId(NodeKind::Source, i->index);
    n.kind = NodeKind::Source;
    n.name = QString::fromUtf8(i->name);
    n.description = QString::fromUtf8(i->description);
    n.iconName = prop(i->proplist, PA_PROP_DEVICE_ICON_NAME);
    n.volumes = toVolumes(i->volume);
    n.muted = i->mute;
    n.isVirtual = i->card == PA_INVALID_INDEX;

    PulseBackend::NodeExtra extra;
    extra.ownerModule = i->owner_module;
    extra.role = roleOf(i->proplist);
    n.isOurs = extra.role == QLatin1String("virtual");

    self->ensureMeter(n.id, n.name, PA_INVALID_INDEX);
    self->publishNode(n, extra);
}

static void sinkInputInfoCb(pa_context *, const pa_sink_input_info *i, int eol, void *ud)
{
    auto *r = static_cast<Req *>(ud);
    PulseBackend *self = r->self;
    if (eol != 0) {
        if (r->initial)
            self->initialRequestDone();
        delete r;
        return;
    }
    AudioNode n;
    n.id = PulseBackend::makeId(NodeKind::PlaybackStream, i->index);
    n.kind = NodeKind::PlaybackStream;
    n.name = QString::fromUtf8(i->name);
    n.description = QString::fromUtf8(i->name);
    n.appName = prop(i->proplist, PA_PROP_APPLICATION_NAME);
    n.iconName = prop(i->proplist, PA_PROP_APPLICATION_ICON_NAME);
    if (n.iconName.isEmpty())
        n.iconName = prop(i->proplist, PA_PROP_APPLICATION_PROCESS_BINARY);
    n.volumes = toVolumes(i->volume);
    n.muted = i->mute;
    n.target = PulseBackend::makeId(NodeKind::Sink, i->sink);
    n.hidden = i->client == self->m_ownClient || i->owner_module != PA_INVALID_INDEX
               || isForeignHelperStream(i->proplist);

    const quint32 previousSink = self->m_streamSink.value(i->index, PA_INVALID_INDEX);
    self->m_streamSink.insert(i->index, i->sink);
    if (!n.hidden) {
        if (previousSink != PA_INVALID_INDEX && previousSink != i->sink)
            self->dropMeter(n.id);
        const quint32 mon = self->m_sinkMonitorIdx.value(i->sink, PA_INVALID_INDEX);
        if (mon != PA_INVALID_INDEX)
            self->ensureMeter(n.id, QString::number(mon), i->index);
    }
    self->publishNode(n, {});
}

static void sourceOutputInfoCb(pa_context *, const pa_source_output_info *i, int eol, void *ud)
{
    auto *r = static_cast<Req *>(ud);
    PulseBackend *self = r->self;
    if (eol != 0) {
        if (r->initial)
            self->initialRequestDone();
        delete r;
        return;
    }
    AudioNode n;
    n.id = PulseBackend::makeId(NodeKind::CaptureStream, i->index);
    n.kind = NodeKind::CaptureStream;
    n.name = QString::fromUtf8(i->name);
    n.description = QString::fromUtf8(i->name);
    n.appName = prop(i->proplist, PA_PROP_APPLICATION_NAME);
    n.iconName = prop(i->proplist, PA_PROP_APPLICATION_ICON_NAME);
    if (n.iconName.isEmpty())
        n.iconName = prop(i->proplist, PA_PROP_APPLICATION_PROCESS_BINARY);
    n.volumes = toVolumes(i->volume);
    n.muted = i->mute;
    n.hidden = i->client == self->m_ownClient || i->owner_module != PA_INVALID_INDEX
               || isForeignHelperStream(i->proplist);

    // Recording from a monitor source means recording an output device.
    n.target = PulseBackend::makeId(NodeKind::Source, i->source);
    for (auto it = self->m_sinkMonitorIdx.cbegin(); it != self->m_sinkMonitorIdx.cend(); ++it) {
        if (it.value() == i->source) {
            n.target = PulseBackend::makeId(NodeKind::Sink, it.key());
            break;
        }
    }
    self->publishNode(n, {});
}

static void moduleInfoCb(pa_context *, const pa_module_info *i, int eol, void *ud)
{
    auto *c = static_cast<ModuleCollector *>(ud);
    if (eol != 0) {
        if (eol > 0)
            c->self->publishModules(c->modules);
        if (c->initial)
            c->self->initialRequestDone();
        delete c;
        return;
    }
    PulseBackend::ModuleInfo m;
    m.index = i->index;
    m.name = QString::fromUtf8(i->name);
    m.args = QString::fromUtf8(i->argument ? i->argument : "");
    c->modules.append(m);
}

static void serverInfoCb(pa_context *, const pa_server_info *i, void *ud)
{
    auto *r = static_cast<Req *>(ud);
    if (i) {
        r->self->publishServerInfo(QStringLiteral("%1 %2").arg(QString::fromUtf8(i->server_name),
                                                              QString::fromUtf8(i->server_version)),
                                   QString::fromUtf8(i->default_sink_name ? i->default_sink_name : ""),
                                   QString::fromUtf8(i->default_source_name ? i->default_source_name : ""));
    }
    if (r->initial)
        r->self->initialRequestDone();
    delete r;
}

static void loadModuleCb(pa_context *c, uint32_t idx, void *)
{
    if (idx == PA_INVALID_INDEX)
        qWarning() << "voicecontroller: failed to load module:" << pa_strerror(pa_context_errno(c));
}

static void successSignalCb(pa_context *, int, void *ud)
{
    pa_threaded_mainloop_signal(static_cast<pa_threaded_mainloop *>(ud), 0);
}

static void meterReadCb(pa_stream *, size_t, void *ud)
{
    auto *m = static_cast<PulseBackend::Meter *>(ud);
    m->self->meterRead(m);
}

// ---------------------------------------------------------------------------

PulseBackend::PulseBackend(QObject *parent)
    : AudioBackend(parent)
{
    m_cleanupTimer.setInterval(4000);
    connect(&m_cleanupTimer, &QTimer::timeout, this, &PulseBackend::cleanupMixSinks);
}

PulseBackend::~PulseBackend()
{
    stop();
}

void PulseBackend::lock() const
{
    pa_threaded_mainloop_lock(m_loop);
}

void PulseBackend::unlock() const
{
    pa_threaded_mainloop_unlock(m_loop);
}

void PulseBackend::start()
{
    if (m_loop)
        return;
    setState(State::Connecting);

    m_loop = pa_threaded_mainloop_new();
    pa_proplist *pl = pa_proplist_new();
    pa_proplist_sets(pl, PA_PROP_APPLICATION_NAME, "VoiceController");
    pa_proplist_sets(pl, PA_PROP_APPLICATION_ID, kAppId);
    pa_proplist_sets(pl, PA_PROP_APPLICATION_ICON_NAME, "voicecontroller");
    m_ctx = pa_context_new_with_proplist(pa_threaded_mainloop_get_api(m_loop), "VoiceController", pl);
    pa_proplist_free(pl);

    pa_context_set_state_callback(m_ctx, contextStateCb, this);
    pa_context_set_subscribe_callback(m_ctx, subscribeCb, this);

    if (pa_context_connect(m_ctx, nullptr, PA_CONTEXT_NOFAIL, nullptr) < 0) {
        const QString err = QString::fromUtf8(pa_strerror(pa_context_errno(m_ctx)));
        pa_context_unref(m_ctx);
        m_ctx = nullptr;
        pa_threaded_mainloop_free(m_loop);
        m_loop = nullptr;
        setState(State::Failed, err);
        return;
    }
    pa_threaded_mainloop_start(m_loop);
    m_cleanupTimer.start();
}

void PulseBackend::stop()
{
    if (!m_loop)
        return;
    m_cleanupTimer.stop();

    // Remove helper "multi output" sinks nobody plays into any more, so they do
    // not pile up on the server. Ones still in use keep working after exit.
    QList<quint32> unusedMixes;
    for (const auto &n : nodes()) {
        if (n.kind != NodeKind::Sink || m_extra.value(n.id).role != QLatin1String("mix"))
            continue;
        const bool used = std::any_of(nodes().cbegin(), nodes().cend(), [&](const AudioNode &s) {
            return s.kind == NodeKind::PlaybackStream && !s.hidden && s.target == n.id;
        });
        if (!used)
            unusedMixes.append(m_extra.value(n.id).ownerModule);
    }

    lock();
    if (m_ctx && pa_context_get_state(m_ctx) == PA_CONTEXT_READY) {
        for (quint32 module : unusedMixes) {
            pa_operation *o = pa_context_unload_module(m_ctx, module, successSignalCb, m_loop);
            while (o && pa_operation_get_state(o) == PA_OPERATION_RUNNING)
                pa_threaded_mainloop_wait(m_loop);
            if (o)
                pa_operation_unref(o);
        }
    }
    const auto ids = m_meters.keys();
    for (NodeId id : ids)
        dropMeter(id);
    pa_context_set_state_callback(m_ctx, nullptr, nullptr);
    pa_context_set_subscribe_callback(m_ctx, nullptr, nullptr);
    pa_context_disconnect(m_ctx);
    pa_context_unref(m_ctx);
    m_ctx = nullptr;
    unlock();

    pa_threaded_mainloop_stop(m_loop);
    pa_threaded_mainloop_free(m_loop);
    m_loop = nullptr;
    // Drop updates the mainloop thread queued before it was stopped.
    QCoreApplication::removePostedEvents(this, QEvent::MetaCall);

    m_sinkMonitorIdx.clear();
    m_streamSink.clear();
    m_extra.clear();
    m_modules.clear();
    m_mixSlaves.clear();
    m_pendingMixMoves.clear();
    m_mixUnusedOnce.clear();
    m_reportedReady = false;
    clearModel();
    setState(State::Disconnected);
}

// ---- pulse thread ----------------------------------------------------------

void PulseBackend::onContextState()
{
    switch (pa_context_get_state(m_ctx)) {
    case PA_CONTEXT_READY: {
        m_ownClient = pa_context_get_index(m_ctx);
        op(pa_context_subscribe(m_ctx,
                                pa_subscription_mask_t(PA_SUBSCRIPTION_MASK_SINK | PA_SUBSCRIPTION_MASK_SOURCE
                                                       | PA_SUBSCRIPTION_MASK_SINK_INPUT
                                                       | PA_SUBSCRIPTION_MASK_SOURCE_OUTPUT
                                                       | PA_SUBSCRIPTION_MASK_MODULE | PA_SUBSCRIPTION_MASK_SERVER),
                                nullptr, nullptr));
        requestAll(true);
        break;
    }
    case PA_CONTEXT_FAILED:
    case PA_CONTEXT_TERMINATED: {
        const QString err = QString::fromUtf8(pa_strerror(pa_context_errno(m_ctx)));
        postToMain([this, err] { setState(State::Failed, err); });
        break;
    }
    default:
        break;
    }
}

void PulseBackend::requestAll(bool initial)
{
    if (initial)
        m_initPending = 6;
    requestServerInfo(initial);
    op(pa_context_get_sink_info_list(m_ctx, sinkInfoCb, new Req{this, initial}));
    op(pa_context_get_source_info_list(m_ctx, sourceInfoCb, new Req{this, initial}));
    op(pa_context_get_sink_input_info_list(m_ctx, sinkInputInfoCb, new Req{this, initial}));
    op(pa_context_get_source_output_info_list(m_ctx, sourceOutputInfoCb, new Req{this, initial}));
    op(pa_context_get_module_info_list(m_ctx, moduleInfoCb, new ModuleCollector{this, initial, {}}));
}

void PulseBackend::requestModules()
{
    op(pa_context_get_module_info_list(m_ctx, moduleInfoCb, new ModuleCollector{this, false, {}}));
}

void PulseBackend::requestServerInfo(bool initial)
{
    op(pa_context_get_server_info(m_ctx, serverInfoCb, new Req{this, initial}));
}

void PulseBackend::initialRequestDone()
{
    if (m_initPending > 0 && --m_initPending == 0) {
        postToMain([this] {
            if (m_reportedReady)
                return;
            m_reportedReady = true;
            setState(State::Ready);
            emit ready();
        });
    }
}

void PulseBackend::onSubscription(int facility, int type, quint32 idx)
{
    const bool removed = type == PA_SUBSCRIPTION_EVENT_REMOVE;
    switch (facility) {
    case PA_SUBSCRIPTION_EVENT_SINK:
        if (removed) {
            dropMeter(makeId(NodeKind::Sink, idx));
            m_sinkMonitorIdx.remove(idx);
            publishRemoved(makeId(NodeKind::Sink, idx));
        } else {
            op(pa_context_get_sink_info_by_index(m_ctx, idx, sinkInfoCb, new Req{this, false}));
        }
        break;
    case PA_SUBSCRIPTION_EVENT_SOURCE:
        if (removed) {
            dropMeter(makeId(NodeKind::Source, idx));
            publishRemoved(makeId(NodeKind::Source, idx));
        } else {
            op(pa_context_get_source_info_by_index(m_ctx, idx, sourceInfoCb, new Req{this, false}));
        }
        break;
    case PA_SUBSCRIPTION_EVENT_SINK_INPUT:
        if (removed) {
            dropMeter(makeId(NodeKind::PlaybackStream, idx));
            m_streamSink.remove(idx);
            publishRemoved(makeId(NodeKind::PlaybackStream, idx));
        } else {
            op(pa_context_get_sink_input_info(m_ctx, idx, sinkInputInfoCb, new Req{this, false}));
        }
        break;
    case PA_SUBSCRIPTION_EVENT_SOURCE_OUTPUT:
        if (removed)
            publishRemoved(makeId(NodeKind::CaptureStream, idx));
        else
            op(pa_context_get_source_output_info(m_ctx, idx, sourceOutputInfoCb, new Req{this, false}));
        break;
    case PA_SUBSCRIPTION_EVENT_MODULE:
        requestModules();
        break;
    case PA_SUBSCRIPTION_EVENT_SERVER:
        requestServerInfo();
        break;
    default:
        break;
    }
}

void PulseBackend::publishNode(const AudioNode &node, const NodeExtra &extra)
{
    postToMain([this, node, extra] {
        if (!m_loop)
            return;
        m_extra.insert(node.id, extra);
        upsertNode(node);
        if (node.kind == NodeKind::Sink) {
            recomputeRoutes();
            const auto pending = m_pendingMixMoves.values(node.name);
            m_pendingMixMoves.remove(node.name);
            for (NodeId stream : pending)
                moveStream(stream, node.id);
        }
    });
}

void PulseBackend::publishRemoved(NodeId id)
{
    postToMain([this, id] {
        if (!m_loop)
            return;
        m_extra.remove(id);
        removeNode(id);
        if (kindOf(id) == NodeKind::Sink)
            recomputeRoutes();
    });
}

void PulseBackend::publishModules(const QVector<ModuleInfo> &modules)
{
    postToMain([this, modules] {
        if (!m_loop)
            return;
        m_modules.clear();
        for (const auto &m : modules)
            m_modules.insert(m.index, m);
        recomputeRoutes();
    });
}

void PulseBackend::publishServerInfo(const QString &info, const QString &defSink, const QString &defSource)
{
    postToMain([this, info, defSink, defSource] {
        if (!m_loop)
            return;
        m_serverInfo = info;
        setDefaults(defSink, defSource);
    });
}

void PulseBackend::ensureMeter(NodeId id, const QString &device, quint32 streamIndex)
{
    if (!m_metersOn.load())
        return;
    if (Meter *m = m_meters.value(id)) {
        if (m->device == device && m->streamIndex == streamIndex)
            return;
        dropMeter(id);
    }

    pa_sample_spec ss;
    ss.format = PA_SAMPLE_FLOAT32;
    ss.rate = 25;
    ss.channels = 1;

    pa_proplist *pl = pa_proplist_new();
    pa_proplist_sets(pl, PA_PROP_APPLICATION_ID, kAppId);
    pa_proplist_sets(pl, PA_PROP_MEDIA_ROLE, "abstract");
    pa_stream *s = pa_stream_new_with_proplist(m_ctx, "VoiceController peak", &ss, nullptr, pl);
    pa_proplist_free(pl);
    if (!s)
        return;

    auto *m = new Meter;
    m->self = this;
    m->id = id;
    m->stream = s;
    m->device = device;
    m->streamIndex = streamIndex;

    if (streamIndex != PA_INVALID_INDEX)
        pa_stream_set_monitor_stream(s, streamIndex);
    pa_stream_set_read_callback(s, meterReadCb, m);

    pa_buffer_attr attr;
    attr.maxlength = quint32(-1);
    attr.tlength = quint32(-1);
    attr.prebuf = quint32(-1);
    attr.minreq = quint32(-1);
    attr.fragsize = sizeof(float);

    const QByteArray dev = device.toUtf8();
    if (pa_stream_connect_record(s, dev.constData(), &attr,
                                 pa_stream_flags_t(PA_STREAM_DONT_MOVE | PA_STREAM_PEAK_DETECT
                                                   | PA_STREAM_ADJUST_LATENCY))
        < 0) {
        pa_stream_set_read_callback(s, nullptr, nullptr);
        pa_stream_unref(s);
        delete m;
        return;
    }
    m_meters.insert(id, m);
}

void PulseBackend::dropMeter(NodeId id)
{
    Meter *m = m_meters.take(id);
    if (!m)
        return;
    pa_stream_set_read_callback(m->stream, nullptr, nullptr);
    pa_stream_disconnect(m->stream);
    pa_stream_unref(m->stream);
    delete m;
    storePeak(id, 0.0f);
}

void PulseBackend::meterRead(Meter *m)
{
    const void *data = nullptr;
    size_t len = 0;
    if (pa_stream_peek(m->stream, &data, &len) < 0)
        return;
    if (!data) {
        if (len)
            pa_stream_drop(m->stream);
        return;
    }
    float v = 0.0f;
    if (len >= sizeof(float))
        v = static_cast<const float *>(data)[len / sizeof(float) - 1];
    pa_stream_drop(m->stream);
    storePeak(m->id, std::clamp(std::fabs(v), 0.0f, 1.0f));
}

// ---- main thread -----------------------------------------------------------

void PulseBackend::applyVolumes(NodeId id, const QVector<double> &volumes)
{
    if (!m_ctx || volumes.isEmpty() || volumes.size() > PA_CHANNELS_MAX)
        return;
    pa_cvolume cv;
    cv.channels = quint8(volumes.size());
    for (int i = 0; i < volumes.size(); ++i)
        cv.values[i] = pa_volume_t(std::clamp(std::lround(volumes[i] * PA_VOLUME_NORM), 0L, long(PA_VOLUME_MAX)));

    const quint32 idx = indexOf(id);
    lock();
    switch (kindOf(id)) {
    case NodeKind::Sink: op(pa_context_set_sink_volume_by_index(m_ctx, idx, &cv, nullptr, nullptr)); break;
    case NodeKind::Source: op(pa_context_set_source_volume_by_index(m_ctx, idx, &cv, nullptr, nullptr)); break;
    case NodeKind::PlaybackStream: op(pa_context_set_sink_input_volume(m_ctx, idx, &cv, nullptr, nullptr)); break;
    case NodeKind::CaptureStream: op(pa_context_set_source_output_volume(m_ctx, idx, &cv, nullptr, nullptr)); break;
    }
    unlock();
}

void PulseBackend::setMute(NodeId id, bool mute)
{
    if (!m_ctx)
        return;
    const quint32 idx = indexOf(id);
    lock();
    switch (kindOf(id)) {
    case NodeKind::Sink: op(pa_context_set_sink_mute_by_index(m_ctx, idx, mute, nullptr, nullptr)); break;
    case NodeKind::Source: op(pa_context_set_source_mute_by_index(m_ctx, idx, mute, nullptr, nullptr)); break;
    case NodeKind::PlaybackStream: op(pa_context_set_sink_input_mute(m_ctx, idx, mute, nullptr, nullptr)); break;
    case NodeKind::CaptureStream: op(pa_context_set_source_output_mute(m_ctx, idx, mute, nullptr, nullptr)); break;
    }
    unlock();
}

void PulseBackend::setDefault(NodeId id)
{
    if (!m_ctx || !hasNode(id))
        return;
    const QByteArray name = node(id).name.toUtf8();
    lock();
    if (kindOf(id) == NodeKind::Sink)
        op(pa_context_set_default_sink(m_ctx, name.constData(), nullptr, nullptr));
    else if (kindOf(id) == NodeKind::Source)
        op(pa_context_set_default_source(m_ctx, name.constData(), nullptr, nullptr));
    unlock();
}

void PulseBackend::moveStream(NodeId stream, NodeId device)
{
    if (!m_ctx)
        return;
    const quint32 sidx = indexOf(stream);
    const quint32 didx = indexOf(device);
    lock();
    if (kindOf(stream) == NodeKind::PlaybackStream && kindOf(device) == NodeKind::Sink) {
        op(pa_context_move_sink_input_by_index(m_ctx, sidx, didx, nullptr, nullptr));
    } else if (kindOf(stream) == NodeKind::CaptureStream) {
        quint32 source = PA_INVALID_INDEX;
        if (kindOf(device) == NodeKind::Source)
            source = didx;
        else if (kindOf(device) == NodeKind::Sink)
            source = m_sinkMonitorIdx.value(didx, PA_INVALID_INDEX);
        if (source != PA_INVALID_INDEX)
            op(pa_context_move_source_output_by_index(m_ctx, sidx, source, nullptr, nullptr));
    }
    unlock();
}

QList<NodeId> PulseBackend::streamTargets(NodeId stream) const
{
    const AudioNode s = node(stream);
    if (s.target == InvalidNode || !hasNode(s.target))
        return {};
    const AudioNode sink = node(s.target);
    const auto slaves = m_mixSlaves.constFind(sink.name);
    if (slaves == m_mixSlaves.cend())
        return {s.target};
    QList<NodeId> out;
    for (const QString &n : *slaves) {
        if (const AudioNode *d = findByName(n))
            out.append(d->id);
    }
    return out;
}

void PulseBackend::setStreamTargets(NodeId stream, const QList<NodeId> &devices)
{
    if (devices.isEmpty())
        return;
    if (devices.size() == 1) {
        moveStream(stream, devices.first());
        return;
    }

    QStringList names;
    QStringList labels;
    for (NodeId d : devices) {
        const AudioNode n = node(d);
        if (n.kind != NodeKind::Sink)
            continue;
        names << n.name;
        labels << n.displayName();
    }
    names.sort();
    if (names.size() < 2) {
        moveStream(stream, devices.first());
        return;
    }

    const QString mixName = QStringLiteral("voicecontroller_mix_%1")
                                .arg(qHash(names.join(QLatin1Char(','))), 0, 16);
    if (const AudioNode *existing = findByName(mixName)) {
        moveStream(stream, existing->id);
        return;
    }
    m_pendingMixMoves.insert(mixName, stream);
    if (m_pendingMixMoves.count(mixName) > 1)
        return; // already being created
    loadModule(QStringLiteral("module-combine-sink"),
               QStringLiteral("sink_name=%1 slaves=%2 sink_properties='device.description=\"%3\" %4=mix'")
                   .arg(mixName, names.join(QLatin1Char(',')), sanitize(labels.join(QStringLiteral(" + "))),
                        QLatin1String(kRoleKey)));
}

void PulseBackend::createVirtualDevice(NodeKind kind, const QString &name, const QString &description)
{
    const QString desc = sanitize(description);
    if (kind == NodeKind::Sink) {
        loadModule(QStringLiteral("module-null-sink"),
                   QStringLiteral("sink_name=%1 sink_properties='device.description=\"%2\" %3=virtual'")
                       .arg(name, desc, QLatin1String(kRoleKey)));
    } else if (kind == NodeKind::Source) {
        const QString backing = name + QStringLiteral("_input");
        loadModule(QStringLiteral("module-null-sink"),
                   QStringLiteral("sink_name=%1 sink_properties='device.description=\"%2 (input)\" %3=backing'")
                       .arg(backing, desc, QLatin1String(kRoleKey)));
        loadModule(QStringLiteral("module-remap-source"),
                   QStringLiteral("master=%1.monitor source_name=%2 "
                                  "source_properties='device.description=\"%3\" %4=virtual'")
                       .arg(backing, name, desc, QLatin1String(kRoleKey)));
    }
}

void PulseBackend::removeVirtualDevice(const QString &name)
{
    const QString backing = name + QStringLiteral("_input");
    QSet<quint32> unload;
    QSet<QString> touched{name, backing, name + QStringLiteral(".monitor"), backing + QStringLiteral(".monitor")};

    for (const auto &n : nodes()) {
        if (n.name != name && n.name != backing)
            continue;
        const NodeExtra ex = m_extra.value(n.id);
        if (ex.role.isEmpty() || ex.ownerModule == PA_INVALID_INDEX)
            continue; // never remove devices we did not create
        unload.insert(ex.ownerModule);
    }
    for (const auto &m : std::as_const(m_modules)) {
        if (m.name != QLatin1String("module-loopback"))
            continue;
        const auto args = parseModArgs(m.args);
        if (touched.contains(args.value(QStringLiteral("source"))) || touched.contains(args.value(QStringLiteral("sink"))))
            unload.insert(m.index);
    }
    // Loopbacks first, then the devices themselves.
    QList<quint32> order(unload.cbegin(), unload.cend());
    std::sort(order.begin(), order.end(), std::greater<quint32>());
    for (quint32 idx : order)
        unloadModule(idx);
}

QString PulseBackend::routeInputName(const QString &visibleName) const
{
    if (const AudioNode *n = findByName(visibleName)) {
        if (n->kind == NodeKind::Sink)
            return n->name;
    }
    const QString backing = visibleName + QStringLiteral("_input");
    if (const AudioNode *b = findByName(backing)) {
        if (b->kind == NodeKind::Sink)
            return backing;
    }
    return {};
}

QString PulseBackend::routeSourceName(const QString &visibleName) const
{
    if (const AudioNode *n = findByName(visibleName)) {
        if (n->kind == NodeKind::Sink)
            return m_extra.value(n->id).monitorName;
        return n->name;
    }
    return {};
}

bool PulseBackend::canRouteTo(const AudioNode &n) const
{
    if (n.hidden)
        return false;
    if (n.kind == NodeKind::Sink)
        return true;
    if (n.kind == NodeKind::Source)
        return !routeInputName(n.name).isEmpty();
    return false;
}

void PulseBackend::setRoute(const QString &from, const QString &to, bool enabled)
{
    const QString src = routeSourceName(from);
    const QString sink = routeInputName(to);
    if (src.isEmpty() || sink.isEmpty())
        return;

    if (enabled) {
        if (hasRoute(from, to))
            return;
        loadModule(QStringLiteral("module-loopback"),
                   QStringLiteral("source=%1 sink=%2 latency_msec=30 source_dont_move=true sink_dont_move=true")
                       .arg(src, sink));
        return;
    }
    for (const auto &m : std::as_const(m_modules)) {
        if (m.name != QLatin1String("module-loopback"))
            continue;
        const auto args = parseModArgs(m.args);
        if (args.value(QStringLiteral("source")) == src && args.value(QStringLiteral("sink")) == sink)
            unloadModule(m.index);
    }
}

void PulseBackend::setMetersEnabled(bool enabled)
{
    m_metersOn.store(enabled);
    if (!m_loop)
        return;
    lock();
    if (enabled) {
        requestAll(false);
    } else {
        const auto ids = m_meters.keys();
        for (NodeId id : ids)
            dropMeter(id);
    }
    unlock();
}

void PulseBackend::loadModule(const QString &module, const QString &args)
{
    if (!m_ctx)
        return;
    const QByteArray m = module.toUtf8();
    const QByteArray a = args.toUtf8();
    lock();
    op(pa_context_load_module(m_ctx, m.constData(), a.constData(), loadModuleCb, nullptr));
    unlock();
}

void PulseBackend::unloadModule(quint32 index)
{
    if (!m_ctx)
        return;
    lock();
    op(pa_context_unload_module(m_ctx, index, nullptr, nullptr));
    unlock();
}

void PulseBackend::recomputeRoutes()
{
    // monitor source name -> sink name
    QHash<QString, QString> monitorToSink;
    for (auto it = m_extra.cbegin(); it != m_extra.cend(); ++it) {
        if (!it->monitorName.isEmpty() && hasNode(it.key()))
            monitorToSink.insert(it->monitorName, node(it.key()).name);
    }

    QList<Route> routes;
    QHash<QString, QStringList> mixes;
    for (const auto &m : std::as_const(m_modules)) {
        const auto args = parseModArgs(m.args);
        if (m.name == QLatin1String("module-loopback")) {
            QString from = args.value(QStringLiteral("source"));
            QString to = args.value(QStringLiteral("sink"));
            if (from.isEmpty() || to.isEmpty())
                continue;
            from = monitorToSink.value(from, from);
            if (const AudioNode *t = findByName(to)) {
                if (t->hidden && m_extra.value(t->id).role == QLatin1String("backing")
                    && to.endsWith(QLatin1String("_input")))
                    to.chop(6);
            }
            const Route r{from, to};
            if (!routes.contains(r))
                routes.append(r);
        } else if (m.name == QLatin1String("module-combine-sink")) {
            const QString sinkName = args.value(QStringLiteral("sink_name"));
            if (isMixSinkName(sinkName))
                mixes.insert(sinkName, args.value(QStringLiteral("slaves")).split(QLatin1Char(','), Qt::SkipEmptyParts));
        }
    }
    const bool mixesChanged = mixes != m_mixSlaves;
    m_mixSlaves = mixes;
    setRoutesList(routes);
    if (mixesChanged)
        emit streamTargetsChanged();
}

void PulseBackend::cleanupMixSinks()
{
    for (const auto &n : nodes()) {
        if (n.kind != NodeKind::Sink || m_extra.value(n.id).role != QLatin1String("mix"))
            continue;
        bool used = m_pendingMixMoves.contains(n.name);
        if (!used) {
            for (const auto &s : nodes()) {
                if (s.kind == NodeKind::PlaybackStream && !s.hidden && s.target == n.id) {
                    used = true;
                    break;
                }
            }
        }
        if (used) {
            m_mixUnusedOnce.remove(n.name);
        } else if (m_mixUnusedOnce.contains(n.name)) {
            m_mixUnusedOnce.remove(n.name);
            unloadModule(m_extra.value(n.id).ownerModule);
        } else {
            m_mixUnusedOnce.insert(n.name);
        }
    }
}

QString PulseBackend::sanitize(const QString &s)
{
    QString out = s;
    out.remove(QLatin1Char('"'));
    out.remove(QLatin1Char('\''));
    out.remove(QLatin1Char('\\'));
    return out.trimmed();
}
