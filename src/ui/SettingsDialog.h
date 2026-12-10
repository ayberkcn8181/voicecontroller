#pragma once

#include <QDialog>

class QCheckBox;
class QComboBox;

class SettingsDialog : public QDialog
{
    Q_OBJECT
public:
    explicit SettingsDialog(const QString &activeBackend, QWidget *parent = nullptr);

    // Writes the chosen values into AppSettings.
    void apply();

private:
    QComboBox *m_theme;
    QComboBox *m_layout;
    QComboBox *m_language;
    QComboBox *m_backend;
    QComboBox *m_maxVolume;
    QCheckBox *m_meters;
    QCheckBox *m_titleBar;
};
