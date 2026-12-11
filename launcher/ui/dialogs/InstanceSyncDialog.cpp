// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceSyncDialog.h"

#include "InstanceSyncService.h"
#include "InstanceList.h"

#include <QAbstractAnimation>
#include <QCheckBox>
#include <QComboBox>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QPropertyAnimation>
#include <QSignalBlocker>
#include <QVBoxLayout>

InstanceSyncDialog::InstanceSyncDialog(InstanceSyncService* service, InstanceList* instances, QWidget* parent)
    : QDialog(parent), m_service(service), m_instances(instances)
{
    setWindowTitle(tr("Synchronized mod lists"));
    setObjectName(QStringLiteral("PinnecomnFeatureDialog"));
    setStyleSheet(QStringLiteral(
        "QDialog#PinnecomnFeatureDialog { background: palette(window); }"
        "QComboBox, QListWidget { border: 1px solid palette(mid); border-radius: 8px; padding: 6px; }"
        "QPushButton { border: 1px solid palette(mid); border-radius: 8px; padding: 8px 14px; }"
        "QPushButton:hover { border-color: palette(highlight); background: palette(midlight); }"
        "QPushButton:default { border-color: palette(highlight); }"
    ));
    setMinimumSize(540, 460);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(24, 22, 24, 20);
    root->setSpacing(14);

    auto* title = new QLabel(tr("Synchronize downloaded mods"), this);
    QFont titleFont = title->font();
    titleFont.setPointSize(titleFont.pointSize() + 4);
    titleFont.setBold(true);
    title->setObjectName(QStringLiteral("FeatureTitle"));
    title->setFont(titleFont);
    root->addWidget(title);

    auto* description = new QLabel(
        tr("Link instances to mirror individual mods downloaded through the launcher's Modrinth or CurseForge browser. Existing files and manually copied mods are never scanned or copied."),
        this);
    description->setWordWrap(true);
    description->setProperty("class", "muted");
    root->addWidget(description);

    m_enabled = new QCheckBox(tr("Enable mod synchronization"), this);
    m_enabled->setChecked(m_service->isEnabled());
    connect(m_enabled, &QCheckBox::toggled, m_service, &InstanceSyncService::setEnabled);
    connect(m_service, &InstanceSyncService::enabledChanged, this, [this](bool enabled) {
        const QSignalBlocker blocker(m_enabled);
        m_enabled->setChecked(enabled);
        m_status->setText(enabled ? tr("Synchronization enabled.") : tr("Synchronization paused."));
    });
    root->addWidget(m_enabled);

    auto* form = new QFormLayout();
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(10);
    m_firstInstance = new QComboBox(this);
    m_secondInstance = new QComboBox(this);
    form->addRow(tr("First instance"), m_firstInstance);
    form->addRow(tr("Link with"), m_secondInstance);
    root->addLayout(form);

    auto* linkButton = new QPushButton(tr("Link instances"), this);
    linkButton->setDefault(true);
    connect(linkButton, &QPushButton::clicked, this, &InstanceSyncDialog::linkSelectedInstances);
    root->addWidget(linkButton);

    auto* groupTitle = new QLabel(tr("Linked instance groups"), this);
    QFont groupFont = groupTitle->font();
    groupFont.setBold(true);
    groupTitle->setFont(groupFont);
    root->addWidget(groupTitle);

    m_groups = new QListWidget(this);
    m_groups->setAlternatingRowColors(true);
    root->addWidget(m_groups, 1);

    auto* footer = new QHBoxLayout();
    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    footer->addWidget(m_status, 1);

    auto* unlinkButton = new QPushButton(tr("Remove group"), this);
    connect(unlinkButton, &QPushButton::clicked, this, &InstanceSyncDialog::unlinkSelectedGroup);
    footer->addWidget(unlinkButton);
    auto* closeButton = new QPushButton(tr("Close"), this);
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
    footer->addWidget(closeButton);
    root->addLayout(footer);

    connect(m_service, &InstanceSyncService::modSynchronized, this,
            [this](const QString&, const QString&, const QString& fileName) {
                m_status->setText(tr("Synchronized downloaded mod: %1").arg(fileName));
            });
    connect(m_service, &InstanceSyncService::syncConflict, this,
            [this](const QString&, const QString&, const QString& fileName, const QString& reason) {
                m_status->setText(tr("%1: %2").arg(fileName, reason));
            });
    connect(m_service, &InstanceSyncService::syncError, this,
            [this](const QString&, const QString& fileName, const QString& reason) {
                m_status->setText(tr("Could not sync %1: %2").arg(fileName, reason));
            });

    refresh();

    auto* fade = new QPropertyAnimation(this, "windowOpacity", this);
    fade->setDuration(180);
    fade->setStartValue(0.0);
    fade->setEndValue(1.0);
    fade->start(QAbstractAnimation::DeleteWhenStopped);
}

void InstanceSyncDialog::refresh()
{
    const auto firstId = m_firstInstance->currentData().toString();
    const auto secondId = m_secondInstance->currentData().toString();

    m_firstInstance->clear();
    m_secondInstance->clear();
    for (const auto& id : m_service->instanceIds()) {
        const auto name = m_service->instanceName(id);
        m_firstInstance->addItem(name, id);
        m_secondInstance->addItem(name, id);
    }

    const int firstIndex = m_firstInstance->findData(firstId);
    const int secondIndex = m_secondInstance->findData(secondId);
    if (firstIndex >= 0)
        m_firstInstance->setCurrentIndex(firstIndex);
    if (secondIndex >= 0)
        m_secondInstance->setCurrentIndex(secondIndex);
    else if (m_secondInstance->count() > 1)
        m_secondInstance->setCurrentIndex(1);

    m_groups->clear();
    const auto groups = m_service->groups();
    for (const auto& group : groups) {
        QStringList names;
        for (const auto& id : group)
            names.append(m_service->instanceName(id));
        auto* item = new QListWidgetItem(names.join(QStringLiteral("  ↔  ")), m_groups);
        item->setData(Qt::UserRole, m_groups->count() - 1);
    }

    const QSignalBlocker blocker(m_enabled);
    m_enabled->setChecked(m_service->isEnabled());
}

void InstanceSyncDialog::linkSelectedInstances()
{
    const auto firstId = m_firstInstance->currentData().toString();
    const auto secondId = m_secondInstance->currentData().toString();
    QString error;
    if (!m_service->linkInstances(firstId, secondId, &error)) {
        m_status->setText(error);
        return;
    }
    m_status->setText(tr("Instances linked. Only new mods downloaded while synchronization is enabled will be copied."));
    refresh();
}

void InstanceSyncDialog::unlinkSelectedGroup()
{
    const int row = m_groups->currentRow();
    if (row < 0) {
        m_status->setText(tr("Select a sync group first."));
        return;
    }
    m_service->unlinkGroup(row);
    m_status->setText(tr("Sync group removed."));
    refresh();
}
