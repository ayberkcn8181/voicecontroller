#include "I18n.h"

#include <QCoreApplication>
#include <QLibraryInfo>
#include <QLocale>
#include <QTranslator>

namespace I18n {

void apply(const QString &lang)
{
    static QTranslator *app = nullptr;
    static QTranslator *qt = nullptr;
    if (app) {
        QCoreApplication::removeTranslator(app);
        delete app;
        app = nullptr;
    }
    if (qt) {
        QCoreApplication::removeTranslator(qt);
        delete qt;
        qt = nullptr;
    }

    QString code = lang;
    if (code.isEmpty() || code == QLatin1String("system"))
        code = QLocale::system().name().startsWith(QLatin1String("tr")) ? QStringLiteral("tr") : QStringLiteral("en");

    QLocale::setDefault(QLocale(code == QLatin1String("tr") ? QLocale::Turkish : QLocale::English));
    if (code == QLatin1String("en"))
        return; // source strings are English

    app = new QTranslator;
    if (app->load(QStringLiteral(":/i18n/voicecontroller_%1.qm").arg(code)))
        QCoreApplication::installTranslator(app);
    qt = new QTranslator;
    if (qt->load(QStringLiteral("qtbase_%1").arg(code), QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        QCoreApplication::installTranslator(qt);
}

} // namespace I18n
