#pragma once

#include <QString>

class AudioBackend;
class QObject;

namespace BackendFactory {

// preference: "auto", "pipewire" or "pulse".
AudioBackend *create(const QString &preference, QObject *parent = nullptr);

// Fallback used when the preferred backend fails to connect.
AudioBackend *createFallback(const AudioBackend *failed, QObject *parent = nullptr);

bool pipeWireCompiled();

} // namespace BackendFactory
