#include "BackendFactory.h"

#include "backends/pulse/PulseBackend.h"
#ifdef HAVE_PIPEWIRE
#include "backends/pipewire/PipeWireBackend.h"
#endif

namespace BackendFactory {

AudioBackend *create(const QString &preference, QObject *parent)
{
#ifdef HAVE_PIPEWIRE
    if (preference == QLatin1String("pipewire")
        || (preference != QLatin1String("pulse") && PipeWireBackend::isAvailable()))
        return new PipeWireBackend(parent);
#else
    Q_UNUSED(preference);
#endif
    return new PulseBackend(parent);
}

AudioBackend *createFallback(const AudioBackend *failed, QObject *parent)
{
    if (failed && failed->name() != QLatin1String("PulseAudio"))
        return new PulseBackend(parent);
    return nullptr;
}

bool pipeWireCompiled()
{
#ifdef HAVE_PIPEWIRE
    return true;
#else
    return false;
#endif
}

} // namespace BackendFactory
