// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QProcess>

class ProviderProxyFactory;
class SettingsObject;

/**
 * Starts a user-installed sing-box-compatible local proxy process.
 * The proxy's remote outbound is configured by the user in its own config file;
 * no remote servers or credentials are bundled into the launcher.
 */
class ProviderProxyManager final : public QObject {
    Q_OBJECT

public:
    ProviderProxyManager(SettingsObject* settings, ProviderProxyFactory* proxyFactory, QObject* parent = nullptr);
    ~ProviderProxyManager() override;

    bool startFromSettings(QString* error = nullptr);
    void stop();
    bool isActive() const { return m_active; }

signals:
    void activeChanged(bool active);
    void stateChanged(const QString& message);

private:
    void setInactive(const QString& message);

    SettingsObject* m_settings = nullptr;
    ProviderProxyFactory* m_proxyFactory = nullptr;
    QProcess m_process;
    bool m_active = false;
};
