// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QDialog>

class QLineEdit;
class QLabel;
class QSpinBox;
class LocalProxyManager;

class LocalProxyDialog final : public QDialog {
    Q_OBJECT

public:
    explicit LocalProxyDialog(LocalProxyManager* manager, QWidget* parent = nullptr);

private slots:
    void startProxy();
    void stopProxy();
    void refreshState();

private:
    LocalProxyManager* m_manager = nullptr;
    QLineEdit* m_host = nullptr;
    QSpinBox* m_upstreamPort = nullptr;
    QLineEdit* m_username = nullptr;
    QLineEdit* m_password = nullptr;
    QSpinBox* m_localPort = nullptr;
    QLabel* m_status = nullptr;
};
