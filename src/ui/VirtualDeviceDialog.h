#pragma once

#include "Mixer.h"
#include "core/RouteManager.h"

#include <QDialog>

class QComboBox;
class QDialogButtonBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QTreeWidget;

// Creates a virtual output / microphone, or merges / clones devices.
class VirtualDeviceDialog : public QDialog
{
    Q_OBJECT
public:
    VirtualDeviceDialog(const MixerContext &ctx, VirtualType preset, const QString &presetMember,
                        QWidget *parent = nullptr);

    VirtualDeviceSpec spec() const;

    // Shows the dialog and creates the device when accepted.
    static bool run(const MixerContext &ctx, QWidget *parent, VirtualType preset = VirtualType::VirtualOutput,
                    const QString &presetMember = QString());

private:
    void updateForType();
    void validate();
    VirtualType currentType() const;

    MixerContext m_ctx;
    QFormLayout *m_form;
    QComboBox *m_type;
    QLabel *m_description;
    QLineEdit *m_name;
    QLabel *m_membersLabel;
    QListWidget *m_members;
    QComboBox *m_master;
    QDialogButtonBox *m_buttons;
    QString m_presetMember;
    bool m_nameEdited = false;
};

// Lists every managed virtual device and lets the user add / remove them.
class VirtualDevicesDialog : public QDialog
{
    Q_OBJECT
public:
    VirtualDevicesDialog(const MixerContext &ctx, QWidget *parent = nullptr);

private:
    void reload();

    MixerContext m_ctx;
    QTreeWidget *m_tree;
};
