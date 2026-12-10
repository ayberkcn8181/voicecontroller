#include "PipeWireBackend.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>

#include <pipewire/extensions/metadata.h>
#include <pipewire/pipewire.h>
#include <spa/param/audio/format-utils.h>
#include <spa/param/props.h>
#include <spa/param/route.h>
#include <spa/pod/builder.h>
#include <spa/pod/iter.h>
#include <spa/pod/parser.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>

namespace {

struct Hooks {
    spa_hook core{};
    spa_hook registry{};
    spa_hook metadata{};
};

Hooks *hooks(void *p)
{
    return static_cast<Hooks *>(p);
}

QString dictGet(const spa_dict *d, const char *key)
{
    const char *v = d ? spa_dict_lookup(d, key) : nullptr;
    return v ? QString::fromUtf8(v) : QString();
}

int dictInt(const spa_dict *d, const char *key, int def = -1)
{
    const char *v = d ? spa_dict_lookup(d, key) : nullptr;
    if (!v)
        return def;
    bool ok = false;
    const int r = QString::fromUtf8(v).toInt(&ok);
    return ok ? r : def;
}

bool dictBool(const spa_dict *d, const char *key)
{
    const char *v = d ? spa_dict_lookup(d, key) : nullptr;
    return v && (strcmp(v, "true") == 0 || strcmp(v, "1") == 0);
}

const char *kMeterNodeName = "voicecontroller-meter";

} // namespace

struct PipeWireBackend::PwNode {
    PipeWireBackend *self = nullptr;
    quint32 id = 0;
    pw_proxy *proxy = nullptr;
    spa_hook objListener{};
    AudioNode node;
    quint32 serial = 0;
    QString mediaClass;
    int deviceId = -1;
    int profileDevice = -1;
    bool hasInfo = false;
};

struct PipeWireBackend::PwDevice {
    PipeWireBackend *self = nullptr;
    quint32 id = 0;
    pw_proxy *proxy = nullptr;
    spa_hook objListener{};
    QHash<int, int> routeIndex; // card profile device -> route index
};

struct PipeWireBackend::Meter {
    PipeWireBackend *self = nullptr;
    quint32 nodeId = 0;
    pw_stream *stream = nullptr;
    spa_hook listener{};
};

// ---------------------------------------------------------------------------
// C callbacks
// ---------------------------------------------------------------------------

static void registryGlobal(void *data, uint32_t id, uint32_t, const char *type, uint32_t, const spa_dict *props)
{
    static_cast<PipeWireBackend *>(data)->onGlobal(id, type, props);
}

static void registryGlobalRemove(void *data, uint32_t id)
{
    static_cast<PipeWireBackend *>(data)->onGlobalRemove(id);
}

static const pw_registry_events registryEvents = {
    .version = PW_VERSION_REGISTRY_EVENTS,
    .global = registryGlobal,
    .global_remove = registryGlobalRemove,
};

static void nodeInfo(void *data, const pw_node_info *info)
{
    auto *n = static_cast<PipeWireBackend::PwNode *>(data);
    if (info->change_mask & PW_NODE_CHANGE_MASK_PROPS)
        n->self->onNodeInfo(n, info->props);
}

static void nodeParam(void *data, int, uint32_t id, uint32_t, uint32_t, const spa_pod *param)
{
    auto *n = static_cast<PipeWireBackend::PwNode *>(data);
    if (id == SPA_PARAM_Props && param)
        n->self->onNodeProps(n, param);
}

static const pw_node_events nodeEvents = {
    .version = PW_VERSION_NODE_EVENTS,
    .info = nodeInfo,
    .param = nodeParam,
};

static void deviceParam(void *data, int, uint32_t id, uint32_t, uint32_t, const spa_pod *param)
{
    auto *d = static_cast<PipeWireBackend::PwDevice *>(data);
    if (id == SPA_PARAM_Route && param)
        d->self->onDeviceRoute(d, param);
}

static const pw_device_events deviceEvents = {
    .version = PW_VERSION_DEVICE_EVENTS,
    .info = nullptr,
    .param = deviceParam,
};

static int metadataProperty(void *data, uint32_t subject, const char *key, const char *, const char *value)
{
    static_cast<PipeWireBackend *>(data)->onMetadata(subject, key, value);
    return 0;
}

static const pw_metadata_events metadataEvents = {
    .version = PW_VERSION_METADATA_EVENTS,
    .property = metadataProperty,
};

static void coreDone(void *data, uint32_t id, int seq)
{
    if (id == PW_ID_CORE)
        static_cast<PipeWireBackend *>(data)->onCoreDone(seq);
}

static void coreError(void *data, uint32_t id, int, int res, const char *message)
{
    static_cast<PipeWireBackend *>(data)->onCoreError(id, res, message);
}

static const pw_core_events coreEvents = {
    .version = PW_VERSION_CORE_EVENTS,
    .info = nullptr,
    .done = coreDone,
    .ping = nullptr,
    .error = coreError,
};

static void meterProcess(void *data)
{
    auto *m = static_cast<PipeWireBackend::Meter *>(data);
    m->self->onMeterProcess(m);
}

static const pw_stream_events meterEvents = {
    .version = PW_VERSION_STREAM_EVENTS,
    .process = meterProcess,
};

// ---------------------------------------------------------------------------

PipeWireBackend::PipeWireBackend(QObject *parent)
    : AudioBackend(parent)
{
    m_graphTimer.setSingleShot(true);
    m_graphTimer.setInterval(40);
    connect(&m_graphTimer, &QTimer::timeout, this, &PipeWireBackend::refreshGraph);
}

PipeWireBackend::~PipeWireBackend()
{
    stop();
}

bool PipeWireBackend::isAvailable()
{
    QString remote = qEnvironmentVariable("PIPEWIRE_REMOTE", QStringLiteral("pipewire-0"));
    if (remote.startsWith(QLatin1Char('/')))
        return QFileInfo::exists(remote);
    for (const char *var : {"PIPEWIRE_RUNTIME_DIR", "XDG_RUNTIME_DIR", "USERPROFILE"}) {
        const QString dir = qEnvironmentVariable(var);
        if (!dir.isEmpty() && QFileInfo::exists(dir + QLatin1Char('/') + remote))
            return true;
    }
    return false;
}

void PipeWireBackend::lock() const
{
    pw_thread_loop_lock(m_loop);
}

void PipeWireBackend::unlock() const
{
    pw_thread_loop_unlock(m_loop);
}

void PipeWireBackend::start()
{
    if (m_loop)
        return;
    setState(State::Connecting);
    pw_init(nullptr, nullptr);

    m_hooks = new Hooks;
    m_loop = pw_thread_loop_new("voicecontroller-pw", nullptr);
    m_context = pw_context_new(pw_thread_loop_get_loop(m_loop), nullptr, 0);
    if (!m_context) {
        pw_thread_loop_destroy(m_loop);
        m_loop = nullptr;
        delete hooks(m_hooks);
        m_hooks = nullptr;
        setState(State::Failed, QStringLiteral("pw_context_new failed"));
        return;
    }
    pw_thread_loop_start(m_loop);

    lock();
    pw_properties *props = pw_properties_new(PW_KEY_APP_NAME, "VoiceController", PW_KEY_APP_ID, "voicecontroller",
                                             PW_KEY_APP_ICON_NAME, "voicecontroller", nullptr);
    m_core = pw_context_connect(m_context, props, 0);
    if (!m_core) {
        const QString err = QString::fromUtf8(strerror(errno));
        unlock();
        pw_thread_loop_stop(m_loop);
        pw_context_destroy(m_context);
        pw_thread_loop_destroy(m_loop);
        m_context = nullptr;
        m_loop = nullptr;
        delete hooks(m_hooks);
        m_hooks = nullptr;
        setState(State::Failed, err);
        return;
    }
    pw_core_add_listener(m_core, &hooks(m_hooks)->core, &coreEvents, this);
    m_registry = pw_core_get_registry(m_core, PW_VERSION_REGISTRY, 0);
    pw_registry_add_listener(m_registry, &hooks(m_hooks)->registry, &registryEvents, this);
    m_syncStage = 0;
    m_syncSeq = pw_core_sync(m_core, PW_ID_CORE, 0);
    unlock();
}

void PipeWireBackend::stop()
{
    if (!m_loop)
        return;
    m_graphTimer.stop();

    lock();
    const auto meterIds = m_meters.keys();
    for (quint32 id : meterIds)
        destroyMeter(id);
    for (PwNode *n : std::as_const(m_pwNodes))
        destroyNodeObj(n);
    m_pwNodes.clear();
    for (PwDevice *d : std::as_const(m_devices)) {
        spa_hook_remove(&d->objListener);
        pw_proxy_destroy(d->proxy);
        delete d;
    }
    m_devices.clear();
    if (m_metadata) {
        spa_hook_remove(&hooks(m_hooks)->metadata);
        pw_proxy_destroy(m_metadata);
        m_metadata = nullptr;
    }
    // Created links and nodes carry object.linger, so they survive this.
    for (pw_proxy *p : std::as_const(m_created))
        pw_proxy_destroy(p);
    m_created.clear();
    if (m_registry) {
        spa_hook_remove(&hooks(m_hooks)->registry);
        pw_proxy_destroy(reinterpret_cast<pw_proxy *>(m_registry));
        m_registry = nullptr;
    }
    if (m_core) {
        spa_hook_remove(&hooks(m_hooks)->core);
        pw_core_disconnect(m_core);
        m_core = nullptr;
    }
    unlock();

    pw_thread_loop_stop(m_loop);
    pw_context_destroy(m_context);
    pw_thread_loop_destroy(m_loop);
    m_context = nullptr;
    m_loop = nullptr;
    delete hooks(m_hooks);
    m_hooks = nullptr;

    m_ports.clear();
    m_links.clear();
    m_meterNodes.clear();
    m_inputCapableSources.clear();
    m_lastTargets.clear();
    m_defaultSink.clear();
    m_defaultSource.clear();
    QCoreApplication::removePostedEvents(this, QEvent::MetaCall);
    clearModel();
    setState(State::Disconnected);
}

// ---- PipeWire thread ---------------------------------------------------------

void PipeWireBackend::onGlobal(quint32 id, const char *type, const spa_dict *props)
{
    if (strcmp(type, PW_TYPE_INTERFACE_Node) == 0) {
        const QString cls = dictGet(props, PW_KEY_MEDIA_CLASS);
        if (dictGet(props, PW_KEY_NODE_NAME) == QLatin1String(kMeterNodeName)) {
            m_meterNodes.insert(id);
            return;
        }
        NodeKind kind;
        if (cls == QLatin1String("Audio/Sink") || cls == QLatin1String("Audio/Duplex"))
            kind = NodeKind::Sink;
        else if (cls == QLatin1String("Audio/Source") || cls == QLatin1String("Audio/Source/Virtual"))
            kind = NodeKind::Source;
        else if (cls == QLatin1String("Stream/Output/Audio"))
            kind = NodeKind::PlaybackStream;
        else if (cls == QLatin1String("Stream/Input/Audio"))
            kind = NodeKind::CaptureStream;
        else
            return;

        auto *n = new PwNode;
        n->self = this;
        n->id = id;
        n->mediaClass = cls;
        n->node.id = id;
        n->node.kind = kind;
        n->serial = quint32(dictInt(props, PW_KEY_OBJECT_SERIAL, 0));
        n->proxy = static_cast<pw_proxy *>(pw_registry_bind(m_registry, id, type, PW_VERSION_NODE, 0));
        if (!n->proxy) {
            delete n;
            return;
        }
        pw_proxy_add_object_listener(n->proxy, &n->objListener, &nodeEvents, n);
        uint32_t ids[] = {SPA_PARAM_Props};
        pw_node_subscribe_params(reinterpret_cast<pw_node *>(n->proxy), ids, 1);
        m_pwNodes.insert(id, n);
    } else if (strcmp(type, PW_TYPE_INTERFACE_Port) == 0) {
        PwPort p;
        p.id = id;
        p.node = quint32(dictInt(props, PW_KEY_NODE_ID, 0));
        p.output = dictGet(props, PW_KEY_PORT_DIRECTION) == QLatin1String("out");
        p.monitor = dictBool(props, PW_KEY_PORT_MONITOR);
        p.channel = dictGet(props, PW_KEY_AUDIO_CHANNEL);
        m_ports.insert(id, p);
        scheduleGraphRefresh();
    } else if (strcmp(type, PW_TYPE_INTERFACE_Link) == 0) {
        PwLink l;
        l.id = id;
        l.outNode = quint32(dictInt(props, PW_KEY_LINK_OUTPUT_NODE, 0));
        l.outPort = quint32(dictInt(props, PW_KEY_LINK_OUTPUT_PORT, 0));
        l.inNode = quint32(dictInt(props, PW_KEY_LINK_INPUT_NODE, 0));
        l.inPort = quint32(dictInt(props, PW_KEY_LINK_INPUT_PORT, 0));
        m_links.insert(id, l);
        scheduleGraphRefresh();
    } else if (strcmp(type, PW_TYPE_INTERFACE_Device) == 0) {
        if (dictGet(props, PW_KEY_MEDIA_CLASS) != QLatin1String("Audio/Device"))
            return;
        auto *d = new PwDevice;
        d->self = this;
        d->id = id;
        d->proxy = static_cast<pw_proxy *>(pw_registry_bind(m_registry, id, type, PW_VERSION_DEVICE, 0));
        if (!d->proxy) {
            delete d;
            return;
        }
        pw_proxy_add_object_listener(d->proxy, &d->objListener, &deviceEvents, d);
        uint32_t ids[] = {SPA_PARAM_Route};
        pw_device_subscribe_params(reinterpret_cast<pw_device *>(d->proxy), ids, 1);
        m_devices.insert(id, d);
    } else if (strcmp(type, PW_TYPE_INTERFACE_Metadata) == 0) {
        if (m_metadata || dictGet(props, PW_KEY_METADATA_NAME) != QLatin1String("default"))
            return;
        m_metadata = static_cast<pw_proxy *>(pw_registry_bind(m_registry, id, type, PW_VERSION_METADATA, 0));
        if (!m_metadata)
            return;
        m_metadataId = id;
        pw_metadata_add_listener(reinterpret_cast<pw_metadata *>(m_metadata), &hooks(m_hooks)->metadata,
                                 &metadataEvents, this);
    }
}

void PipeWireBackend::onGlobalRemove(quint32 id)
{
    if (m_meterNodes.remove(id))
        return;
    if (PwNode *n = m_pwNodes.take(id)) {
        destroyMeter(id);
        destroyNodeObj(n);
        postToMain([this, id] {
            m_inputCapableSources.remove(id);
            removeNode(id);
            scheduleGraphRefresh();
        });
        return;
    }
    if (m_ports.remove(id) || m_links.remove(id)) {
        scheduleGraphRefresh();
        return;
    }
    if (PwDevice *d = m_devices.take(id)) {
        spa_hook_remove(&d->objListener);
        pw_proxy_destroy(d->proxy);
        delete d;
        return;
    }
    if (m_metadata && id == m_metadataId) {
        spa_hook_remove(&hooks(m_hooks)->metadata);
        pw_proxy_destroy(m_metadata);
        m_metadata = nullptr;
    }
}

void PipeWireBackend::onNodeInfo(PwNode *n, const spa_dict *props)
{
    AudioNode &a = n->node;
    a.name = dictGet(props, PW_KEY_NODE_NAME);
    n->deviceId = dictInt(props, PW_KEY_DEVICE_ID, -1);
    n->profileDevice = dictInt(props, "card.profile.device", -1);
    if (const int serial = dictInt(props, PW_KEY_OBJECT_SERIAL, 0))
        n->serial = quint32(serial);

    if (a.isStream()) {
        a.appName = dictGet(props, PW_KEY_APP_NAME);
        a.description = dictGet(props, PW_KEY_MEDIA_NAME);
        if (a.description.isEmpty())
            a.description = dictGet(props, PW_KEY_NODE_DESCRIPTION);
        a.iconName = dictGet(props, PW_KEY_APP_ICON_NAME);
        if (a.iconName.isEmpty())
            a.iconName = dictGet(props, PW_KEY_APP_PROCESS_BINARY);
        a.hidden = dictBool(props, PW_KEY_STREAM_MONITOR) || !dictGet(props, PW_KEY_NODE_LINK_GROUP).isEmpty()
                   || dictGet(props, PW_KEY_APP_ID) == QLatin1String("voicecontroller")
                   || dictGet(props, PW_KEY_APP_ID) == QLatin1String("proje005");
    } else {
        a.description = dictGet(props, PW_KEY_NODE_DESCRIPTION);
        if (a.description.isEmpty())
            a.description = dictGet(props, PW_KEY_NODE_NICK);
        a.iconName = dictGet(props, PW_KEY_DEVICE_ICON_NAME);
        a.isVirtual = n->deviceId < 0;
        // "proje005.virtual" marks devices created before the project was renamed.
        a.isOurs = dictBool(props, "voicecontroller.virtual") || dictBool(props, "proje005.virtual");
    }
    n->hasInfo = true;
    publish(n);

    if (m_metersOn.load() && !a.hidden && a.kind != NodeKind::CaptureStream)
        createMeter(n);
}

void PipeWireBackend::onNodeProps(PwNode *n, const spa_pod *param)
{
    if (!spa_pod_is_object(param))
        return;
    bool changed = false;
    const auto *obj = reinterpret_cast<const spa_pod_object *>(param);
    const spa_pod_prop *prop;
    SPA_POD_OBJECT_FOREACH(obj, prop)
    {
        switch (prop->key) {
        case SPA_PROP_channelVolumes: {
            float vals[SPA_AUDIO_MAX_CHANNELS];
            const uint32_t count = spa_pod_copy_array(&prop->value, SPA_TYPE_Float, vals, SPA_AUDIO_MAX_CHANNELS);
            if (count > 0) {
                QVector<double> v;
                v.reserve(int(count));
                for (uint32_t i = 0; i < count; ++i)
                    v.append(std::cbrt(double(std::max(vals[i], 0.0f))));
                n->node.volumes = v;
                changed = true;
            }
            break;
        }
        case SPA_PROP_mute: {
            bool mute = false;
            if (spa_pod_get_bool(&prop->value, &mute) == 0) {
                n->node.muted = mute;
                changed = true;
            }
            break;
        }
        default:
            break;
        }
    }
    if (changed && n->hasInfo)
        publish(n);
}

void PipeWireBackend::onDeviceRoute(PwDevice *d, const spa_pod *param)
{
    int32_t index = -1;
    int32_t device = -1;
    uint32_t direction = 0;
    if (spa_pod_parse_object(param, SPA_TYPE_OBJECT_ParamRoute, nullptr, SPA_PARAM_ROUTE_index, SPA_POD_Int(&index),
                             SPA_PARAM_ROUTE_direction, SPA_POD_Id(&direction), SPA_PARAM_ROUTE_device,
                             SPA_POD_Int(&device))
        < 0)
        return;
    d->routeIndex.insert(device, index);
}

void PipeWireBackend::onMetadata(quint32 subject, const char *key, const char *value)
{
    if (subject != PW_ID_CORE)
        return;
    auto nameOf = [](const char *json) -> QString {
        if (!json)
            return {};
        const auto doc = QJsonDocument::fromJson(QByteArray(json));
        return doc.object().value(QStringLiteral("name")).toString();
    };
    if (!key) {
        m_defaultSink.clear();
        m_defaultSource.clear();
    } else if (strcmp(key, "default.audio.sink") == 0) {
        m_defaultSink = nameOf(value);
    } else if (strcmp(key, "default.audio.source") == 0) {
        m_defaultSource = nameOf(value);
    } else {
        return;
    }
    const QString sink = m_defaultSink;
    const QString source = m_defaultSource;
    postToMain([this, sink, source] { setDefaults(sink, source); });
}

void PipeWireBackend::onCoreDone(int seq)
{
    if (seq != m_syncSeq)
        return;
    if (m_syncStage == 0) {
        // Bound objects send their info and params after the first round
        // trip, so wait for a second one before declaring ready.
        m_syncStage = 1;
        m_syncSeq = pw_core_sync(m_core, PW_ID_CORE, m_syncSeq);
    } else if (m_syncStage == 1) {
        m_syncStage = 2;
        postToMain([this] {
            m_serverInfo = QStringLiteral("PipeWire %1").arg(QString::fromUtf8(pw_get_library_version()));
            setState(State::Ready);
            refreshGraph();
            emit ready();
        });
    }
}

void PipeWireBackend::onCoreError(quint32 id, int res, const char *message)
{
    const QString msg = QString::fromUtf8(message ? message : "");
    if (id == PW_ID_CORE && res == -EPIPE) {
        postToMain([this, msg] { setState(State::Failed, msg); });
        return;
    }
    qWarning() << "voicecontroller: PipeWire error on object" << id << ":" << msg;
}

void PipeWireBackend::onMeterProcess(Meter *m)
{
    pw_buffer *b = pw_stream_dequeue_buffer(m->stream);
    if (!b)
        return;
    float peak = 0.0f;
    spa_buffer *buf = b->buffer;
    if (buf->n_datas > 0 && buf->datas[0].data && buf->datas[0].chunk) {
        const spa_chunk *c = buf->datas[0].chunk;
        const auto *samples = static_cast<const float *>(SPA_PTROFF(buf->datas[0].data, c->offset, void));
        const uint32_t count = std::min(c->size, buf->datas[0].maxsize - c->offset) / sizeof(float);
        for (uint32_t i = 0; i < count; ++i)
            peak = std::max(peak, std::fabs(samples[i]));
    }
    pw_stream_queue_buffer(m->stream, b);
    storePeak(m->nodeId, std::min(peak, 1.0f));
}

void PipeWireBackend::publish(PwNode *n)
{
    AudioNode node = n->node;
    const bool inputCapable = n->mediaClass == QLatin1String("Audio/Source/Virtual");
    postToMain([this, node, inputCapable]() mutable {
        if (hasNode(node.id))
            node.target = this->node(node.id).target;
        if (inputCapable)
            m_inputCapableSources.insert(node.id);
        upsertNode(node);
        scheduleGraphRefresh();
    });
}

void PipeWireBackend::scheduleGraphRefresh()
{
    postToMain([this] {
        if (m_loop)
            m_graphTimer.start();
    });
}

void PipeWireBackend::createMeter(PwNode *n)
{
    if (m_meters.contains(n->id) || n->serial == 0)
        return;

    pw_properties *p = pw_properties_new(
        PW_KEY_MEDIA_TYPE, "Audio", PW_KEY_MEDIA_CATEGORY, "Capture", PW_KEY_MEDIA_ROLE, "DSP", PW_KEY_APP_NAME,
        "VoiceController", PW_KEY_APP_ID, "voicecontroller", PW_KEY_NODE_NAME, kMeterNodeName, PW_KEY_STREAM_MONITOR, "true",
        PW_KEY_NODE_DONT_RECONNECT, "true", PW_KEY_NODE_LATENCY, "1024/48000", "voicecontroller.meter", "true", nullptr);
    pw_properties_setf(p, PW_KEY_TARGET_OBJECT, "%u", n->serial);
    if (n->node.kind == NodeKind::Sink)
        pw_properties_set(p, PW_KEY_STREAM_CAPTURE_SINK, "true");

    auto *m = new Meter;
    m->self = this;
    m->nodeId = n->id;
    m->stream = pw_stream_new(m_core, kMeterNodeName, p);
    if (!m->stream) {
        delete m;
        return;
    }
    pw_stream_add_listener(m->stream, &m->listener, &meterEvents, m);

    uint8_t buffer[1024];
    spa_pod_builder b;
    spa_pod_builder_init(&b, buffer, sizeof(buffer));
    spa_audio_info_raw info;
    memset(&info, 0, sizeof(info));
    info.format = SPA_AUDIO_FORMAT_F32;
    info.channels = 1;
    info.position[0] = SPA_AUDIO_CHANNEL_MONO;
    const spa_pod *params[1] = {spa_format_audio_raw_build(&b, SPA_PARAM_EnumFormat, &info)};

    if (pw_stream_connect(m->stream, PW_DIRECTION_INPUT, PW_ID_ANY,
                          pw_stream_flags(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS), params, 1)
        < 0) {
        spa_hook_remove(&m->listener);
        pw_stream_destroy(m->stream);
        delete m;
        return;
    }
    m_meters.insert(n->id, m);
}

void PipeWireBackend::destroyMeter(quint32 nodeId)
{
    Meter *m = m_meters.take(nodeId);
    if (!m)
        return;
    spa_hook_remove(&m->listener);
    pw_stream_destroy(m->stream);
    delete m;
    storePeak(nodeId, 0.0f);
}

void PipeWireBackend::destroyNodeObj(PwNode *n)
{
    spa_hook_remove(&n->objListener);
    pw_proxy_destroy(n->proxy);
    delete n;
}

// ---- helpers used under lock ---------------------------------------------------

PipeWireBackend::PwNode *PipeWireBackend::pwNodeByName(const QString &name) const
{
    for (PwNode *n : m_pwNodes) {
        if (n->node.name == name && n->node.isDevice())
            return n;
    }
    return nullptr;
}

QList<quint32> PipeWireBackend::linkedTargets(quint32 nodeId, bool downstream) const
{
    QList<quint32> out;
    for (const PwLink &l : m_links) {
        const quint32 self = downstream ? l.outNode : l.inNode;
        const quint32 other = downstream ? l.inNode : l.outNode;
        if (self != nodeId || out.contains(other))
            continue;
        const PwNode *o = m_pwNodes.value(other);
        if (!o || !o->node.isDevice())
            continue;
        out.append(other);
    }
    return out;
}

void PipeWireBackend::linkNodes(quint32 outNode, quint32 inNode)
{
    QList<PwPort> outs, ins;
    for (const PwPort &p : m_ports) {
        if (p.node == outNode && p.output)
            outs.append(p);
        else if (p.node == inNode && !p.output)
            ins.append(p);
    }
    if (outs.isEmpty() || ins.isEmpty())
        return;
    auto byId = [](const PwPort &a, const PwPort &b) { return a.id < b.id; };
    std::sort(outs.begin(), outs.end(), byId);
    std::sort(ins.begin(), ins.end(), byId);

    QList<QPair<quint32, quint32>> pairs;
    if (outs.size() == 1) {
        for (const PwPort &i : ins)
            pairs.append({outs.first().id, i.id});
    } else if (ins.size() == 1) {
        for (const PwPort &o : outs)
            pairs.append({o.id, ins.first().id});
    } else {
        for (const PwPort &o : outs) {
            for (const PwPort &i : ins) {
                if (!o.channel.isEmpty() && o.channel == i.channel)
                    pairs.append({o.id, i.id});
            }
        }
        if (pairs.isEmpty()) {
            for (int k = 0; k < outs.size(); ++k)
                pairs.append({outs[k].id, ins[k % ins.size()].id});
        }
    }

    for (const auto &pr : pairs) {
        bool exists = false;
        for (const PwLink &l : m_links) {
            if (l.outPort == pr.first && l.inPort == pr.second) {
                exists = true;
                break;
            }
        }
        if (exists)
            continue;
        pw_properties *p = pw_properties_new(PW_KEY_OBJECT_LINGER, "true", nullptr);
        pw_properties_setf(p, PW_KEY_LINK_OUTPUT_NODE, "%u", outNode);
        pw_properties_setf(p, PW_KEY_LINK_OUTPUT_PORT, "%u", pr.first);
        pw_properties_setf(p, PW_KEY_LINK_INPUT_NODE, "%u", inNode);
        pw_properties_setf(p, PW_KEY_LINK_INPUT_PORT, "%u", pr.second);
        auto *proxy = static_cast<pw_proxy *>(
            pw_core_create_object(m_core, "link-factory", PW_TYPE_INTERFACE_Link, PW_VERSION_LINK, &p->dict, 0));
        pw_properties_free(p);
        if (proxy)
            m_created.append(proxy);
    }
}

void PipeWireBackend::unlinkNodes(quint32 outNode, quint32 inNode)
{
    for (const PwLink &l : m_links) {
        if (l.outNode == outNode && l.inNode == inNode)
            pw_registry_destroy(m_registry, l.id);
    }
}

bool PipeWireBackend::setDeviceRoute(PwNode *n, const float *volumes, int channels, const bool *mute)
{
    if (n->deviceId < 0 || n->profileDevice < 0)
        return false;
    PwDevice *d = m_devices.value(quint32(n->deviceId));
    if (!d)
        return false;
    const int routeIndex = d->routeIndex.value(n->profileDevice, -1);
    if (routeIndex < 0)
        return false;

    uint8_t buffer[1024];
    spa_pod_builder b;
    spa_pod_builder_init(&b, buffer, sizeof(buffer));
    spa_pod_frame f[2];
    spa_pod_builder_push_object(&b, &f[0], SPA_TYPE_OBJECT_ParamRoute, SPA_PARAM_Route);
    spa_pod_builder_add(&b, SPA_PARAM_ROUTE_index, SPA_POD_Int(routeIndex), SPA_PARAM_ROUTE_device,
                        SPA_POD_Int(n->profileDevice), 0);
    spa_pod_builder_prop(&b, SPA_PARAM_ROUTE_props, 0);
    spa_pod_builder_push_object(&b, &f[1], SPA_TYPE_OBJECT_Props, SPA_PARAM_Route);
    if (volumes) {
        spa_pod_builder_prop(&b, SPA_PROP_channelVolumes, 0);
        spa_pod_builder_array(&b, sizeof(float), SPA_TYPE_Float, uint32_t(channels), volumes);
    }
    if (mute) {
        spa_pod_builder_prop(&b, SPA_PROP_mute, 0);
        spa_pod_builder_bool(&b, *mute);
    }
    spa_pod_builder_pop(&b, &f[1]);
    spa_pod_builder_prop(&b, SPA_PARAM_ROUTE_save, 0);
    spa_pod_builder_bool(&b, true);
    auto *pod = static_cast<spa_pod *>(spa_pod_builder_pop(&b, &f[0]));
    pw_device_set_param(reinterpret_cast<pw_device *>(d->proxy), SPA_PARAM_Route, 0, pod);
    return true;
}

void PipeWireBackend::setNodeProps(PwNode *n, const float *volumes, int channels, const bool *mute)
{
    uint8_t buffer[1024];
    spa_pod_builder b;
    spa_pod_builder_init(&b, buffer, sizeof(buffer));
    spa_pod_frame f;
    spa_pod_builder_push_object(&b, &f, SPA_TYPE_OBJECT_Props, SPA_PARAM_Props);
    if (volumes) {
        spa_pod_builder_prop(&b, SPA_PROP_channelVolumes, 0);
        spa_pod_builder_array(&b, sizeof(float), SPA_TYPE_Float, uint32_t(channels), volumes);
    }
    if (mute) {
        spa_pod_builder_prop(&b, SPA_PROP_mute, 0);
        spa_pod_builder_bool(&b, *mute);
    }
    auto *pod = static_cast<spa_pod *>(spa_pod_builder_pop(&b, &f));
    pw_node_set_param(reinterpret_cast<pw_node *>(n->proxy), SPA_PARAM_Props, 0, pod);
}

// ---- main thread -----------------------------------------------------------------

void PipeWireBackend::refreshGraph()
{
    if (!m_loop)
        return;
    QList<Route> routes;
    QHash<NodeId, NodeId> targets;
    QHash<quint32, QList<quint32>> allTargets;

    lock();
    for (const PwLink &l : std::as_const(m_links)) {
        const PwNode *o = m_pwNodes.value(l.outNode);
        const PwNode *i = m_pwNodes.value(l.inNode);
        if (!o || !i || !o->node.isDevice() || !i->node.isDevice())
            continue;
        const Route r{o->node.name, i->node.name};
        if (!routes.contains(r))
            routes.append(r);
    }
    for (const PwNode *n : std::as_const(m_pwNodes)) {
        if (!n->node.isStream())
            continue;
        auto t = linkedTargets(n->id, n->node.kind == NodeKind::PlaybackStream);
        std::sort(t.begin(), t.end());
        allTargets.insert(n->id, t);
        targets.insert(n->id, t.isEmpty() ? InvalidNode : NodeId(t.first()));
    }
    unlock();

    for (auto it = targets.cbegin(); it != targets.cend(); ++it) {
        if (!hasNode(it.key()))
            continue;
        AudioNode n = node(it.key());
        if (n.target != it.value()) {
            n.target = it.value();
            upsertNode(n);
        }
    }
    setRoutesList(routes);
    if (allTargets != m_lastTargets) {
        m_lastTargets = allTargets;
        emit streamTargetsChanged();
    }
}

void PipeWireBackend::applyVolumes(NodeId id, const QVector<double> &volumes)
{
    if (!m_loop || volumes.isEmpty() || volumes.size() > SPA_AUDIO_MAX_CHANNELS)
        return;
    float lin[SPA_AUDIO_MAX_CHANNELS];
    for (int i = 0; i < volumes.size(); ++i)
        lin[i] = float(std::pow(std::max(volumes[i], 0.0), 3.0));
    lock();
    if (PwNode *n = m_pwNodes.value(quint32(id))) {
        if (!setDeviceRoute(n, lin, volumes.size(), nullptr))
            setNodeProps(n, lin, volumes.size(), nullptr);
    }
    unlock();
}

void PipeWireBackend::setMute(NodeId id, bool mute)
{
    if (!m_loop)
        return;
    lock();
    if (PwNode *n = m_pwNodes.value(quint32(id))) {
        if (!setDeviceRoute(n, nullptr, 0, &mute))
            setNodeProps(n, nullptr, 0, &mute);
    }
    unlock();
}

void PipeWireBackend::setDefault(NodeId id)
{
    if (!m_loop || !hasNode(id))
        return;
    const AudioNode n = node(id);
    const char *key = nullptr;
    if (n.kind == NodeKind::Sink)
        key = "default.configured.audio.sink";
    else if (n.kind == NodeKind::Source)
        key = "default.configured.audio.source";
    else
        return;
    QJsonObject obj;
    obj.insert(QStringLiteral("name"), n.name);
    const QByteArray value = QJsonDocument(obj).toJson(QJsonDocument::Compact);
    lock();
    if (m_metadata)
        pw_metadata_set_property(reinterpret_cast<pw_metadata *>(m_metadata), PW_ID_CORE, key, "Spa:String:JSON",
                                 value.constData());
    unlock();
}

void PipeWireBackend::moveStream(NodeId stream, NodeId device)
{
    if (!m_loop)
        return;
    lock();
    PwNode *d = m_pwNodes.value(quint32(device));
    if (m_metadata && d && d->serial && m_pwNodes.contains(quint32(stream))) {
        const QByteArray serial = QByteArray::number(d->serial);
        auto *md = reinterpret_cast<pw_metadata *>(m_metadata);
        pw_metadata_set_property(md, quint32(stream), "target.node", nullptr, nullptr);
        pw_metadata_set_property(md, quint32(stream), "target.object", "Spa:Id", serial.constData());
    }
    unlock();
}

QList<NodeId> PipeWireBackend::streamTargets(NodeId stream) const
{
    if (!m_loop || !hasNode(stream))
        return {};
    const bool playback = node(stream).kind == NodeKind::PlaybackStream;
    lock();
    const auto t = linkedTargets(quint32(stream), playback);
    unlock();
    QList<NodeId> out;
    for (quint32 id : t)
        out.append(id);
    return out;
}

void PipeWireBackend::setStreamTargets(NodeId stream, const QList<NodeId> &devices)
{
    if (!m_loop || devices.isEmpty() || !hasNode(stream))
        return;
    if (node(stream).kind != NodeKind::PlaybackStream) {
        moveStream(stream, devices.first());
        return;
    }
    const QList<NodeId> current = streamTargets(stream);

    NodeId primary = devices.first();
    for (NodeId d : devices) {
        if (current.contains(d)) {
            primary = d;
            break;
        }
    }
    if (!current.contains(primary) || current.size() > devices.size())
        moveStream(stream, primary);

    lock();
    for (NodeId d : devices) {
        if (d != primary && !current.contains(d))
            linkNodes(quint32(stream), quint32(d));
    }
    for (NodeId c : current) {
        if (!devices.contains(c))
            unlinkNodes(quint32(stream), quint32(c));
    }
    unlock();
}

void PipeWireBackend::createVirtualDevice(NodeKind kind, const QString &name, const QString &description)
{
    if (!m_loop || (kind != NodeKind::Sink && kind != NodeKind::Source))
        return;
    const QByteArray n = name.toUtf8();
    const QByteArray d = description.toUtf8();
    lock();
    pw_properties *p = pw_properties_new(
        "factory.name", "support.null-audio-sink", PW_KEY_NODE_NAME, n.constData(), PW_KEY_NODE_DESCRIPTION,
        d.constData(), PW_KEY_MEDIA_CLASS, kind == NodeKind::Sink ? "Audio/Sink" : "Audio/Source/Virtual",
        "audio.position", "FL,FR", PW_KEY_OBJECT_LINGER, "true", "monitor.channel-volumes", "true",
        "monitor.passthrough", "true", "voicecontroller.virtual", "true", nullptr);
    auto *proxy = static_cast<pw_proxy *>(
        pw_core_create_object(m_core, "adapter", PW_TYPE_INTERFACE_Node, PW_VERSION_NODE, &p->dict, 0));
    pw_properties_free(p);
    if (proxy)
        m_created.append(proxy);
    unlock();
}

void PipeWireBackend::removeVirtualDevice(const QString &name)
{
    if (!m_loop)
        return;
    lock();
    for (PwNode *n : std::as_const(m_pwNodes)) {
        if (n->node.name == name && n->node.isOurs)
            pw_registry_destroy(m_registry, n->id);
    }
    unlock();
}

bool PipeWireBackend::canRouteTo(const AudioNode &n) const
{
    if (n.hidden)
        return false;
    if (n.kind == NodeKind::Sink)
        return true;
    return n.kind == NodeKind::Source && m_inputCapableSources.contains(n.id);
}

void PipeWireBackend::setRoute(const QString &from, const QString &to, bool enabled)
{
    if (!m_loop)
        return;
    lock();
    PwNode *o = pwNodeByName(from);
    PwNode *i = pwNodeByName(to);
    if (o && i && o != i) {
        if (enabled)
            linkNodes(o->id, i->id);
        else
            unlinkNodes(o->id, i->id);
    }
    unlock();
}

void PipeWireBackend::setMetersEnabled(bool enabled)
{
    m_metersOn.store(enabled);
    if (!m_loop)
        return;
    lock();
    if (enabled) {
        for (PwNode *n : std::as_const(m_pwNodes)) {
            if (n->hasInfo && !n->node.hidden && n->node.kind != NodeKind::CaptureStream)
                createMeter(n);
        }
    } else {
        const auto ids = m_meters.keys();
        for (quint32 id : ids)
            destroyMeter(id);
    }
    unlock();
}
