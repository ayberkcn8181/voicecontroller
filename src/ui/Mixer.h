#pragma once

#include "core/AudioBackend.h"
#include "core/AudioTypes.h"
#include "core/RouteManager.h"

#include <QIcon>
#include <QList>
#include <QPointer>

class QMenu;
class QWidget;

// What every view needs to talk to the audio system.
struct MixerContext {
    QPointer<AudioBackend> backend;
    QPointer<RouteManager> routes;
};

// A destination audio can be sent to (an output, or a virtual microphone).
struct BusInfo {
    NodeId id = InvalidNode;
    QString name;
    QString label; // short label: A1, A2 ... for hardware, B1 ... for virtual
    QString title; // long human readable name
    NodeKind kind = NodeKind::Sink;
    bool hardware = true;
};

namespace Mixer {

QList<BusInfo> buses(const AudioBackend *backend);
QString busLabelFor(const AudioBackend *backend, const QString &name);

QIcon icon(const AudioNode &node);
QString kindLabel(const AudioNode &node);

// Sends (routes) of a device: from `from` into bus `to`.
bool isRouted(const MixerContext &ctx, const QString &from, const QString &to);
void setRouted(const MixerContext &ctx, const QString &from, const QString &to, bool on);

// Multi output for playback streams. Returns false if the change would leave
// the stream without any output (the caller should revert the UI).
bool setStreamTarget(const MixerContext &ctx, NodeId stream, NodeId device, bool on);

// Context menu actions shared by both views for a device.
void fillDeviceMenu(QMenu *menu, const AudioNode &node, const MixerContext &ctx, QWidget *dialogParent);

QString volumeText(const AudioNode &node);

} // namespace Mixer
