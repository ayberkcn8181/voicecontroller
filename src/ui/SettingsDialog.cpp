#include "SettingsDialog.h"

#include "ThemeManager.h"
#include "core/AppSettings.h"
#include "core/BackendFactory.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QStandardItemModel>
#include <QVBoxLayout>

namespace {
void selectData(QComboBox *box, const QVariant &value)
{
    const int i = box->findData(value);
    if (i >= 0)
        box->setCurrentIndex(i);
}
} // namespace

SettingsDialog::SettingsDialog(const QString &activeBackend, QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("SettingsDialog"));
    setWindowTitle(tr("Settings"));
    setMinimumWidth(420);
    auto *s = AppSettings::instance();

    auto *lay = new QVBoxLayout(this);
    auto *form = new QFormLayout;

    m_theme = new QComboBox(this);
    for (const QString &id : ThemeManager::themeIds())
        m_theme->addItem(ThemeManager::displayName(id), id);
    selectData(m_theme, s->theme());
    form->addRow(tr("Theme:"), m_theme);

    m_layout = new QComboBox(this);
    m_layout->addItem(tr("Mixer strips"), QStringLiteral("strips"));
    m_layout->addItem(tr("List"), QStringLiteral("list"));
    m_layout->addItem(tr("Blueprint"), QStringLiteral("blueprint"));
    selectData(m_layout, s->layout());
    form->addRow(tr("Layout:"), m_layout);

    m_language = new QComboBox(this);
    m_language->addItem(tr("System language"), QStringLiteral("system"));
    m_language->addItem(QStringLiteral("Türkçe"), QStringLiteral("tr"));
    m_language->addItem(QStringLiteral("English"), QStringLiteral("en"));
    selectData(m_language, s->language());
    form->addRow(tr("Language:"), m_language);

    m_backend = new QComboBox(this);
    m_backend->addItem(tr("Automatic"), QStringLiteral("auto"));
    m_backend->addItem(QStringLiteral("PipeWire"), QStringLiteral("pipewire"));
    m_backend->addItem(QStringLiteral("PulseAudio"), QStringLiteral("pulse"));
    if (!BackendFactory::pipeWireCompiled()) {
        if (auto *model = qobject_cast<QStandardItemModel *>(m_backend->model()))
            model->item(1)->setEnabled(false);
        m_backend->setItemData(1, tr("This build has no native PipeWire support"), Qt::ToolTipRole);
    }
    selectData(m_backend, s->backend());
    form->addRow(tr("Audio backend:"), m_backend);
    auto *active = new QLabel(tr("Currently connected with: %1").arg(activeBackend), this);
    active->setObjectName(QStringLiteral("HintLabel"));
    form->addRow(QString(), active);

    m_maxVolume = new QComboBox(this);
    m_maxVolume->addItem(QStringLiteral("100%"), 100);
    m_maxVolume->addItem(QStringLiteral("150%"), 150);
    selectData(m_maxVolume, s->maxVolume());
    form->addRow(tr("Maximum volume:"), m_maxVolume);

    m_meters = new QCheckBox(tr("Show level meters"), this);
    m_meters->setChecked(s->metersEnabled());
    form->addRow(QString(), m_meters);

    m_titleBar = new QCheckBox(tr("Use themed title bar"), this);
    m_titleBar->setChecked(s->customTitleBar());
    form->addRow(QString(), m_titleBar);

    lay->addLayout(form);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(tr("OK"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancel"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(buttons);
}

void SettingsDialog::apply()
{
    auto *s = AppSettings::instance();
    s->setTheme(m_theme->currentData().toString());
    s->setLayout(m_layout->currentData().toString());
    s->setLanguage(m_language->currentData().toString());
    s->setBackend(m_backend->currentData().toString());
    s->setMaxVolume(m_maxVolume->currentData().toInt());
    s->setMetersEnabled(m_meters->isChecked());
    s->setCustomTitleBar(m_titleBar->isChecked());
}
