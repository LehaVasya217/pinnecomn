// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDialog>

class QComboBox;
class QLabel;
class QListWidget;
class InstanceList;
class InstanceSyncService;

class InstanceSyncDialog final : public QDialog {
    Q_OBJECT

public:
    explicit InstanceSyncDialog(InstanceSyncService* service, InstanceList* instances, QWidget* parent = nullptr);

private slots:
    void refresh();
    void linkSelectedInstances();
    void unlinkSelectedGroup();

private:
    InstanceSyncService* m_service = nullptr;
    InstanceList* m_instances = nullptr;
    QComboBox* m_firstInstance = nullptr;
    QComboBox* m_secondInstance = nullptr;
    QListWidget* m_groups = nullptr;
    QLabel* m_status = nullptr;
};
