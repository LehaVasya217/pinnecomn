// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QTcpServer>
#include <QNetworkProxy>
#include <QSet>

class QNetworkAccessManager;
class SettingsObject;
class ProxySession;

class LocalSocks5Relay final : public QObject {
    Q_OBJECT

public:
    explicit LocalSocks5Relay(QObject* parent = nullptr);
    ~LocalSocks5Relay() override;

    bool start(const QString& upstreamHost, quint16 upstreamPort, const QString& username,
               const QString& password, quint16 localPort, QString* error = nullptr);
    void stop();
    bool isRunning() const;
    quint16 localPort() const;

signals:
    void listeningChanged(bool listening);

private:
    void acceptPendingConnections();

    QTcpServer m_server;
    QSet<ProxySession*> m_sessions;
    QString m_upstreamHost;
    quint16 m_upstreamPort = 0;
    QString m_username;
    QString m_password;
};

class LocalProxyManager final : public QObject {
    Q_OBJECT

public:
    explicit LocalProxyManager(QNetworkAccessManager* network, SettingsObject* settings,
                               QObject* parent = nullptr);

    bool start(const QString& upstreamHost, quint16 upstreamPort, const QString& username,
               const QString& password, quint16 localPort, QString* error = nullptr);
    void stop();

    bool isRunning() const;
    quint16 localPort() const;
    QString savedUpstreamHost() const;
    quint16 savedUpstreamPort() const;
    QString savedUsername() const;
    quint16 savedLocalPort() const;

signals:
    void stateChanged(bool running);
    void proxyError(const QString& message);

private:
    void installProviderProxyFactory();
    void restoreNetworkProxy();

    QNetworkAccessManager* m_network = nullptr;
    SettingsObject* m_settings = nullptr;
    LocalSocks5Relay m_relay;
    QNetworkProxy m_previousProxy;
    bool m_factoryInstalled = false;
};
