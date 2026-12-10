#include "VirtualDeviceDialog.h"

#include "Mixer.h"
#include "core/AudioBackend.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {

QList<VirtualType> allTypes()
{
    return {VirtualType::VirtualOutput, VirtualType::VirtualInput, VirtualType::MergeOutputs,
            VirtualType::MergeInputs,   VirtualType::CloneOutput,  VirtualType::CloneInput};
}

bool needsMembers(VirtualType t)
{
    return t == VirtualType::MergeOutputs || t == VirtualType::MergeInputs;
}

bool needsMaster(VirtualType t)
{
    return t == VirtualType::CloneOutput || t == VirtualType::CloneInput;
}

bool usesOutputs(VirtualType t)
{
    return t == VirtualType::MergeOutputs || t == VirtualType::CloneOutput;
}

} // namespace

VirtualDeviceDialog::VirtualDeviceDialog(const MixerContext &ctx, VirtualType preset, const QString &presetMember,
                                         QWidget *parent)
    : QDialog(parent)
    , m_ctx(ctx)
    , m_presetMember(presetMember)
{
    setObjectName(QStringLiteral("VirtualDeviceDialog"));
    setWindowTitle(tr("New virtual device"));
    setMinimumWidth(460);

    auto *lay = new QVBoxLayout(this);
    auto *form = new QFormLayout;
    m_form = form;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);

    m_type = new QComboBox(this);
    for (VirtualType t : allTypes())
        m_type->addItem(RouteManager::typeLabel(t), int(t));
    m_type->setCurrentIndex(int(allTypes().indexOf(preset)));
    form->addRow(tr("Type:"), m_type);

    m_description = new QLabel(this);
    m_description->setObjectName(QStringLiteral("HintLabel"));
    m_description->setWordWrap(true);
    form->addRow(QString(), m_description);

    m_name = new QLineEdit(this);
    m_name->setPlaceholderText(tr("Name shown in applications"));
    connect(m_name, &QLineEdit::textEdited, this, [this] {
        m_nameEdited = true;
        validate();
    });
    form->addRow(tr("Name:"), m_name);

    m_master = new QComboBox(this);
    form->addRow(tr("Device:"), m_master);

    m_membersLabel = new QLabel(tr("Devices:"), this);
    m_members = new QListWidget(this);
    m_members->setMinimumHeight(140);
    connect(m_members, &QListWidget::itemChanged, this, &VirtualDeviceDialog::validate);
    form->addRow(m_membersLabel, m_members);
    lay->addLayout(form);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_buttons->button(QDialogButtonBox::Ok)->setText(tr("Create"));
    m_buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancel"));
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    lay->addWidget(m_buttons);

    connect(m_type, &QComboBox::currentIndexChanged, this, &VirtualDeviceDialog::updateForType);
    connect(m_master, &QComboBox::currentIndexChanged, this, &VirtualDeviceDialog::validate);
    updateForType();
}

VirtualType VirtualDeviceDialog::currentType() const
{
    return VirtualType(m_type->currentData().toInt());
}

void VirtualDeviceDialog::updateForType()
{
    const VirtualType t = currentType();
    m_description->setText(RouteManager::typeDescription(t));

    const NodeKind kind = usesOutputs(t) ? NodeKind::Sink : NodeKind::Source;
    QList<AudioNode> devices;
    if (m_ctx.backend) {
        for (const AudioNode &n : m_ctx.backend->nodes()) {
            if (!n.hidden && n.kind == kind)
                devices.append(n);
        }
    }

    m_master->blockSignals(true);
    m_master->clear();
    m_members->blockSignals(true);
    m_members->clear();
    for (const AudioNode &n : devices) {
        m_master->addItem(Mixer::icon(n), n.displayName(), n.name);
        auto *item = new QListWidgetItem(Mixer::icon(n), n.displayName(), m_members);
        item->setData(Qt::UserRole, n.name);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(n.name == m_presetMember ? Qt::Checked : Qt::Unchecked);
        if (n.name == m_presetMember)
            m_master->setCurrentIndex(m_master->count() - 1);
    }
    m_master->blockSignals(false);
    m_members->blockSignals(false);

    m_master->setVisible(needsMaster(t));
    if (QWidget *label = m_form->labelForField(m_master))
        label->setVisible(needsMaster(t));
    m_members->setVisible(needsMembers(t));
    m_membersLabel->setVisible(needsMembers(t));
    m_membersLabel->setText(usesOutputs(t) ? tr("Outputs:") : tr("Inputs:"));
    validate();
}

void VirtualDeviceDialog::validate()
{
    const VirtualType t = currentType();
    if (!m_nameEdited) {
        QString suggestion = RouteManager::typeLabel(t);
        if (needsMaster(t) && m_master->currentIndex() >= 0)
            suggestion = tr("%1 (copy)").arg(m_master->currentText());
        m_name->setText(suggestion);
    }
    bool ok = !m_name->text().trimmed().isEmpty();
    if (needsMembers(t)) {
        int checked = 0;
        for (int i = 0; i < m_members->count(); ++i)
            checked += m_members->item(i)->checkState() == Qt::Checked;
        ok = ok && checked >= 1;
    }
    if (needsMaster(t))
        ok = ok && m_master->currentIndex() >= 0;
    m_buttons->button(QDialogButtonBox::Ok)->setEnabled(ok);
}

VirtualDeviceSpec VirtualDeviceDialog::spec() const
{
    VirtualDeviceSpec s;
    s.type = currentType();
    s.description = m_name->text().trimmed();
    if (needsMembers(s.type)) {
        for (int i = 0; i < m_members->count(); ++i) {
            if (m_members->item(i)->checkState() == Qt::Checked)
                s.members << m_members->item(i)->data(Qt::UserRole).toString();
        }
    } else if (needsMaster(s.type)) {
        s.members << m_master->currentData().toString();
    }
    return s;
}

bool VirtualDeviceDialog::run(const MixerContext &ctx, QWidget *parent, VirtualType preset,
                              const QString &presetMember)
{
    if (!ctx.routes)
        return false;
    VirtualDeviceDialog dlg(ctx, preset, presetMember, parent);
    if (dlg.exec() != QDialog::Accepted)
        return false;
    ctx.routes->createDevice(dlg.spec());
    return true;
}

// ---------------------------------------------------------------------------

VirtualDevicesDialog::VirtualDevicesDialog(const MixerContext &ctx, QWidget *parent)
    : QDialog(parent)
    , m_ctx(ctx)
{
    setObjectName(QStringLiteral("VirtualDevicesDialog"));
    setWindowTitle(tr("Virtual devices"));
    resize(640, 360);

    auto *lay = new QVBoxLayout(this);
    auto *hint = new QLabel(tr("Virtual devices created here are re-created automatically every time VoiceController "
                               "starts or the audio server restarts."),
                            this);
    hint->setObjectName(QStringLiteral("HintLabel"));
    hint->setWordWrap(true);
    lay->addWidget(hint);

    m_tree = new QTreeWidget(this);
    m_tree->setHeaderLabels({tr("Name"), tr("Type"), tr("Devices"), tr("Status")});
    m_tree->setRootIsDecorated(false);
    m_tree->setAlternatingRowColors(true);
    m_tree->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_tree->header()->setStretchLastSection(true);
    lay->addWidget(m_tree, 1);

    auto *buttons = new QHBoxLayout;
    auto *add = new QPushButton(QIcon::fromTheme(QStringLiteral("list-add")), tr("New..."), this);
    auto *remove = new QPushButton(QIcon::fromTheme(QStringLiteral("list-remove")), tr("Remove"), this);
    auto *close = new QPushButton(tr("Close"), this);
    buttons->addWidget(add);
    buttons->addWidget(remove);
    buttons->addStretch(1);
    buttons->addWidget(close);
    lay->addLayout(buttons);

    connect(add, &QPushButton::clicked, this, [this] { VirtualDeviceDialog::run(m_ctx, this); });
    connect(remove, &QPushButton::clicked, this, [this] {
        auto *item = m_tree->currentItem();
        if (!item || !m_ctx.routes)
            return;
        const auto answer = QMessageBox::question(this, tr("Remove virtual device"),
                                                  tr("Remove \"%1\"?").arg(item->text(0)));
        if (answer == QMessageBox::Yes)
            m_ctx.routes->removeDevice(item->data(0, Qt::UserRole).toString());
    });
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    connect(m_tree, &QTreeWidget::itemSelectionChanged, this,
            [this, remove] { remove->setEnabled(m_tree->currentItem() != nullptr); });
    remove->setEnabled(false);

    if (m_ctx.routes)
        connect(m_ctx.routes, &RouteManager::devicesChanged, this, &VirtualDevicesDialog::reload);
    if (m_ctx.backend) {
        connect(m_ctx.backend, &AudioBackend::nodeAdded, this, &VirtualDevicesDialog::reload);
        connect(m_ctx.backend, &AudioBackend::nodeRemoved, this, &VirtualDevicesDialog::reload);
    }
    reload();
}

void VirtualDevicesDialog::reload()
{
    m_tree->clear();
    if (!m_ctx.routes)
        return;
    for (const VirtualDeviceSpec &d : m_ctx.routes->devices()) {
        QStringList members;
        for (const QString &m : d.members) {
            const AudioNode *n = m_ctx.backend ? m_ctx.backend->findByName(m) : nullptr;
            members << (n ? n->displayName() : m);
        }
        const bool active = m_ctx.backend && m_ctx.backend->findByName(d.name);
        auto *item = new QTreeWidgetItem(m_tree, {d.description, RouteManager::typeLabel(d.type),
                                                  members.join(QStringLiteral(", ")),
                                                  active ? tr("Active") : tr("Waiting")});
        item->setData(0, Qt::UserRole, d.name);
        item->setToolTip(0, d.name);
    }
}
