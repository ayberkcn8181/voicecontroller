#pragma once

#include <QMetaType>
#include <QString>
#include <QVector>
#include <QtGlobal>

#include <algorithm>

// Backend-neutral identifier. Each backend decides how to encode its own ids
// into it (PulseAudio has separate index spaces per object type, PipeWire uses
// global ids).
using NodeId = quint64;
constexpr NodeId InvalidNode = ~NodeId(0);

enum class NodeKind {
    Sink,           // output device (hardware or virtual)
    Source,         // input device (hardware or virtual)
    PlaybackStream, // application sending audio
    CaptureStream,  // application recording audio
};

struct AudioNode {
    NodeId id = InvalidNode;
    NodeKind kind = NodeKind::Sink;

    QString name;        // stable internal name (sink/source/node name)
    QString description; // human readable label
    QString appName;     // application name (streams)
    QString iconName;    // freedesktop icon name

    // Per channel volume, 1.0 == 100 %. Uses the "cubic" scale that
    // PulseAudio exposes to users so both backends feel identical.
    QVector<double> volumes;
    bool muted = false;

    bool isVirtual = false; // not backed by hardware
    bool isOurs = false;    // created and managed by voicecontroller
    bool hidden = false;    // helper object that should not be shown

    NodeId target = InvalidNode; // streams: device currently connected to

    double volume() const
    {
        if (volumes.isEmpty())
            return 0.0;
        return *std::max_element(volumes.cbegin(), volumes.cend());
    }

    bool isStream() const { return kind == NodeKind::PlaybackStream || kind == NodeKind::CaptureStream; }
    bool isDevice() const { return !isStream(); }

    QString displayName() const
    {
        if (isStream())
            return appName.isEmpty() ? (description.isEmpty() ? name : description) : appName;
        return description.isEmpty() ? name : description;
    }

    // Second line of text: what the stream is playing, or the internal name.
    QString detail() const
    {
        if (isStream())
            return description == appName ? QString() : description;
        return name;
    }
};

// A persistent "send" from one device to another (loopback). Endpoints are
// referenced by node name because ids change between sessions.
struct Route {
    QString from;
    QString to;

    bool operator==(const Route &o) const { return from == o.from && to == o.to; }
};

inline size_t qHash(const Route &r, size_t seed = 0) noexcept
{
    return qHashMulti(seed, r.from, r.to);
}

Q_DECLARE_METATYPE(AudioNode)
