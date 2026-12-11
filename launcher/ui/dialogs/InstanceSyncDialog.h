// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QListWidget;
class InstanceSyncService;

class InstanceSyncDialog final : public QDialog {
    Q_OBJECT

public:
    explicit InstanceSyncDialog(InstanceSyncService* service, QWidget* parent = nullptr);

private slots:
    void refresh();
    void linkSelectedInstances();
    void unlinkSelectedGroup();

private:
    InstanceSyncService* m_service = nullptr;
    QCheckBox* m_enabled = nullptr;
    QComboBox* m_firstInstance = nullptr;
    QComboBox* m_secondInstance = nullptr;
    QListWidget* m_groups = nullptr;
    QLabel* m_status = nullptr;
};
