#include "core/AppSettings.h"
#include "core/AudioBackend.h"
#include "core/BackendFactory.h"
#include "ui/I18n.h"
#include "ui/MainWindow.h"
#include "ui/ThemeManager.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QTimer>

#include <cstdio>

namespace {

const char *kindName(NodeKind k)
{
    switch (k) {
    case NodeKind::Sink: return "output";
    case NodeKind::Source: return "input";
    case NodeKind::PlaybackStream: return "playback";
    case NodeKind::CaptureStream: return "recording";
    }
    return "?";
}

// Prints what the backend sees and exits. Handy for bug reports.
int listAndExit(QApplication &app, const QString &backendPref)
{
    AudioBackend *backend = BackendFactory::create(backendPref, &app);
    int rc = 0;
    QObject::connect(backend, &AudioBackend::ready, &app, [&] {
        // Give meters / links a moment to settle.
        QTimer::singleShot(300, &app, [&] {
            std::printf("backend: %s (%s)\n", qPrintable(backend->name()), qPrintable(backend->serverInfo()));
            std::printf("default output: %s\ndefault input: %s\n", qPrintable(backend->defaultSinkName()),
                        qPrintable(backend->defaultSourceName()));
            for (const AudioNode &n : backend->nodes()) {
                if (n.hidden)
                    continue;
                QString target;
                if (n.isStream() && backend->hasNode(n.target))
                    target = QStringLiteral(" -> ") + backend->node(n.target).displayName();
                std::printf("  [%-9s] %-40s vol=%3d%% %s%s%s\n", kindName(n.kind), qPrintable(n.displayName()),
                            int(n.volume() * 100 + 0.5), n.muted ? "muted " : "", n.isVirtual ? "virtual " : "",
                            qPrintable(target));
            }
            for (const Route &r : backend->routes())
                std::printf("  route: %s => %s\n", qPrintable(r.from), qPrintable(r.to));
            backend->stop();
            app.quit();
        });
    });
    QObject::connect(backend, &AudioBackend::stateChanged, &app, [&](AudioBackend::State st, const QString &msg) {
        if (st == AudioBackend::State::Failed) {
            std::fprintf(stderr, "connection failed: %s\n", qPrintable(msg));
            rc = 1;
            app.quit();
        }
    });
    QTimer::singleShot(8000, &app, [&] {
        std::fprintf(stderr, "timeout waiting for the audio server\n");
        rc = 2;
        app.quit();
    });
    backend->setMetersEnabled(false);
    backend->start();
    app.exec();
    return rc;
}

} // namespace

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setApplicationName(QStringLiteral("voicecontroller"));
    QApplication::setOrganizationName(QStringLiteral("voicecontroller"));
    QApplication::setApplicationDisplayName(QStringLiteral("VoiceController"));
    QApplication::setApplicationVersion(QStringLiteral(VOICECONTROLLER_VERSION));
    QApplication::setDesktopFileName(QStringLiteral("voicecontroller"));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/voicecontroller.svg")));

    auto *settings = AppSettings::instance();

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Per-application audio mixer and router"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption backendOpt(QStringLiteral("backend"), QStringLiteral("Audio backend: auto, pipewire, pulse"),
                                  QStringLiteral("name"));
    QCommandLineOption themeOpt(QStringLiteral("theme"),
                                QStringLiteral("Theme: modern-dark, modern-light, win95, winxp, win7"),
                                QStringLiteral("id"));
    QCommandLineOption langOpt(QStringLiteral("lang"), QStringLiteral("Language: system, tr, en"),
                               QStringLiteral("code"));
    QCommandLineOption listOpt(QStringLiteral("list"), QStringLiteral("Print devices, streams and routes, then exit"));
    parser.addOptions({backendOpt, themeOpt, langOpt, listOpt});
    parser.process(app);

    if (parser.isSet(listOpt))
        return listAndExit(app, parser.isSet(backendOpt) ? parser.value(backendOpt) : settings->backend());

    // Command line choices apply to this session only.
    if (parser.isSet(backendOpt))
        settings->setOverride(QLatin1String(AppSettings::kBackend), parser.value(backendOpt));
    if (parser.isSet(themeOpt))
        settings->setOverride(QLatin1String(AppSettings::kTheme), parser.value(themeOpt));
    if (parser.isSet(langOpt))
        settings->setOverride(QLatin1String(AppSettings::kLanguage), parser.value(langOpt));

    I18n::apply(settings->language());
    ThemeManager::instance()->apply(settings->theme());

    MainWindow window;
    window.show();
    return app.exec();
}
