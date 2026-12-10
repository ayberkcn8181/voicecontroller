#pragma once

#include <QString>

namespace I18n {

// lang: "system", "tr" or "en". Installs the application and Qt translators.
void apply(const QString &lang);

} // namespace I18n
