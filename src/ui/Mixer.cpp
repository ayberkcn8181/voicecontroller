#include "Mixer.h"

#include "VirtualDeviceDialog.h"
#include "core/AudioBackend.h"

#include <QMenu>
#include <QMessageBox>

#include <algorithm>
#include <cmath>

namespace Mixer {

QList<BusInfo> buses(const AudioBackend *backend)
{
    QList<BusInfo> hw, virt;
    if (!backend)
        return {};
    for (const AudioNode &n : backend->nodes()) {
        if (n.hidden || !n.isDevice() || !backend->canRouteTo(n))
            continue;
        BusInfo b;
        b.id = n.id;
        b.name = n.name;
        b.title = n.displayName();
        b.kind = n.kind;
        b.hardware = !n.isVirtual && n.kind == NodeKind::Sink;
        (b.hardware ? hw : virt).append(b);
    }
    auto byId = [](const BusInfo &a, const BusInfo &b) { return a.id < b.id; };
    std::sort(hw.begin(), hw.end(), byId);
    std::sort(virt.begin(), virt.end(), byId);
    for (int i = 0; i < hw.size(); ++i)
        hw[i].label = QStringLiteral("A%1").arg(i + 1);
    for (int i = 0; i < virt.size(); ++i)
        virt[i].label = QStringLiteral("B%1").arg(i + 1);
    return hw + virt;
}

QString busLabelFor(const AudioBackend *backend, const QString &name)
{
    for (const BusInfo &b : buses(backend)) {
        if (b.name == name)
            return b.label;
    }
    return {};
}

QIcon icon(const AudioNode &node)
{
    QIcon fallback;
    switch (node.kind) {
    case NodeKind::Sink:
        fallback = QIcon::fromTheme(node.isVirtual ? QStringLiteral("audio-volume-high")
                                                   : QStringLiteral("audio-speakers"),
                                    QIcon::fromTheme(QStringLiteral("audio-card")));
        break;
    case NodeKind::Source:
        fallback = QIcon::fromTheme(QStringLiteral("audio-input-microphone"),
                                    QIcon::fromTheme(QStringLiteral("audio-card")));
        break;
    case NodeKind::PlaybackStream:
        fallback = QIcon::fromTheme(QStringLiteral("applications-multimedia"),
                                    QIcon::fromTheme(QStringLiteral("audio-x-generic")));
        break;
    case NodeKind::CaptureStream:
        fallback = QIcon::fromTheme(QStringLiteral("media-record"),
                                    QIcon::fromTheme(QStringLiteral("audio-input-microphone")));
        break;
    }
    if (!node.iconName.isEmpty()) {
        const QIcon i = QIcon::fromTheme(node.iconName);
        if (!i.isNull())
            return i;
        const QIcon lower = QIcon::fromTheme(node.iconName.toLower());
        if (!lower.isNull())
            return lower;
    }
    if (fallback.isNull())
        return QIcon(QStringLiteral(":/icons/voicecontroller.svg"));
    return fallback;
}

QString kindLabel(const AudioNode &node)
{
    switch (node.kind) {
    case NodeKind::Sink:
        return node.isVirtual ? QObject::tr("Virtual output") : QObject::tr("Hardware output");
    case NodeKind::Source:
        return node.isVirtual ? QObject::tr("Virtual input") : QObject::tr("Hardware input");
    case NodeKind::PlaybackStream:
        return QObject::tr("Playback");
    case NodeKind::CaptureStream:
        return QObject::tr("Recording");
    }
    return {};
}

bool isRouted(const MixerContext &ctx, const QString &from, const QString &to)
{
    return ctx.backend && ctx.backend->hasRoute(from, to);
}

void setRouted(const MixerContext &ctx, const QString &from, const QString &to, bool on)
{
    if (ctx.routes)
        ctx.routes->setRoute(from, to, on);
    else if (ctx.backend)
        ctx.backend->setRoute(from, to, on);
}

bool setStreamTarget(const MixerContext &ctx, NodeId stream, NodeId device, bool on)
{
    if (!ctx.backend)
        return false;
    QList<NodeId> targets = ctx.backend->streamTargets(stream);
    if (on) {
        if (!targets.contains(device))
            targets.append(device);
    } else {
        targets.removeAll(device);
    }
    if (targets.isEmpty())
        return false;
    ctx.backend->setStreamTargets(stream, targets);
    return true;
}

void fillDeviceMenu(QMenu *menu, const AudioNode &node, const MixerContext &ctx, QWidget *dialogParent)
{
    if (!ctx.backend)
        return;
    QPointer<AudioBackend> backend = ctx.backend;
    const NodeId id = node.id;

    QAction *def = menu->addAction(QObject::tr("Set as default"));
    def->setEnabled(!backend->isDefault(node));
    QObject::connect(def, &QAction::triggered, backend, [backend, id] {
        if (backend)
            backend->setDefault(id);
    });

    QAction *mute = menu->addAction(node.muted ? QObject::tr("Unmute") : QObject::tr("Mute"));
    QObject::connect(mute, &QAction::triggered, backend, [backend, id, m = node.muted] {
        if (backend)
            backend->setMute(id, !m);
    });

    QAction *reset = menu->addAction(QObject::tr("Reset volume to 100%"));
    QObject::connect(reset, &QAction::triggered, backend, [backend, id] {
        if (backend)
            backend->setVolume(id, 1.0);
    });

    menu->addSeparator();
    const bool isSink = node.kind == NodeKind::Sink;
    QAction *clone = menu->addAction(isSink ? QObject::tr("Clone this output...") : QObject::tr("Clone this input..."));
    QObject::connect(clone, &QAction::triggered, dialogParent, [ctx, dialogParent, isSink, name = node.name] {
        VirtualDeviceDialog::run(ctx, dialogParent, isSink ? VirtualType::CloneOutput : VirtualType::CloneInput, name);
    });
    QAction *merge = menu->addAction(isSink ? QObject::tr("Merge with other outputs...")
                                            : QObject::tr("Merge with other inputs..."));
    QObject::connect(merge, &QAction::triggered, dialogParent, [ctx, dialogParent, isSink, name = node.name] {
        VirtualDeviceDialog::run(ctx, dialogParent, isSink ? VirtualType::MergeOutputs : VirtualType::MergeInputs,
                                 name);
    });

    const bool managed = ctx.routes && ctx.routes->isManagedDevice(node.name);
    if (managed || node.isOurs) {
        menu->addSeparator();
        QAction *remove = menu->addAction(QIcon::fromTheme(QStringLiteral("edit-delete")),
                                          QObject::tr("Remove virtual device"));
        QObject::connect(remove, &QAction::triggered, dialogParent, [ctx, dialogParent, name = node.name,
                                                                     label = node.displayName()] {
            const auto answer = QMessageBox::question(
                dialogParent, QObject::tr("Remove virtual device"),
                QObject::tr("Remove \"%1\"? Applications using it will be moved to another device.").arg(label));
            if (answer != QMessageBox::Yes)
                return;
            if (ctx.routes)
                ctx.routes->removeDevice(name);
            else if (ctx.backend)
                ctx.backend->removeVirtualDevice(name);
        });
    }
}

QString volumeText(const AudioNode &node)
{
    if (node.volumes.isEmpty())
        return QStringLiteral("—");
    return QStringLiteral("%1%").arg(int(std::lround(node.volume() * 100.0)));
}

} // namespace Mixer
