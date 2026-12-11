// SPDX-License-Identifier: GPL-3.0-only
#include "LocalProxyManager.h"

#include "settings/SettingsObject.h"

#include <QByteArray>
#include <QStringList>
#include <utility>
#include <QHostAddress>
#include <QNetworkAccessManager>
#include <QNetworkProxyFactory>
#include <QNetworkProxyQuery>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

namespace {
enum class SessionState {
    ClientGreeting,
    ClientRequest,
    ConnectingUpstream,
    UpstreamGreeting,
    UpstreamAuthentication,
    UpstreamConnect,
    Relay,
    Closed
};

QByteArray makeSocksReply(quint8 result)
{
    return QByteArray::fromHex("05010001000000000000").replace(1, 1, QByteArray(1, char(result)));
}

int socksAddressLength(const QByteArray& buffer, int offset)
{
    if (buffer.size() <= offset + 3)
        return -1;

    const auto addressType = static_cast<quint8>(buffer.at(offset + 3));
    if (addressType == 0x01)
        return 4;
    if (addressType == 0x04)
        return 16;
    if (addressType == 0x03) {
        if (buffer.size() <= offset + 4)
            return -1;
        return 1 + static_cast<quint8>(buffer.at(offset + 4));
    }
    return 0;
}

int socksPacketLength(const QByteArray& buffer, int offset)
{
    const int addressLength = socksAddressLength(buffer, offset);
    if (addressLength < 0)
        return -1;
    if (addressLength == 0)
        return 0;
    return 4 + addressLength + 2;
}

class ProviderProxyFactory final : public QNetworkProxyFactory {
public:
    ProviderProxyFactory(quint16 localPort, QNetworkProxy fallback)
        : m_localPort(localPort), m_fallback(std::move(fallback))
    {
    }

    QList<QNetworkProxy> queryProxy(const QNetworkProxyQuery& query = QNetworkProxyQuery()) override
    {
        const QString host = query.url().host().toLower();
        static const QStringList providerDomains = {
            QStringLiteral("modrinth.com"),
            QStringLiteral("modrinth.net"),
            QStringLiteral("curseforge.com"),
            QStringLiteral("curseforge.net"),
            QStringLiteral("forgecdn.net")
        };

        for (const auto& domain : providerDomains) {
            if (host == domain || host.endsWith(QStringLiteral(".") + domain)) {
                return { QNetworkProxy(QNetworkProxy::Socks5Proxy, QHostAddress(QHostAddress::LocalHost).toString(),
                                       m_localPort) };
            }
        }

        if (m_fallback.type() == QNetworkProxy::DefaultProxy)
            return QNetworkProxyFactory::systemProxyForQuery(query);
        return { m_fallback };
    }

private:
    quint16 m_localPort;
    QNetworkProxy m_fallback;
};
}  // namespace

class ProxySession final : public QObject {
public:
    ProxySession(QTcpSocket* client, QString upstreamHost, quint16 upstreamPort,
                 QString username, QString password, QObject* parent)
        : QObject(parent),
          m_client(client),
          m_upstreamHost(std::move(upstreamHost)),
          m_upstreamPort(upstreamPort),
          m_username(std::move(username)),
          m_password(std::move(password))
    {
        m_client->setParent(this);
        m_upstream = new QTcpSocket(this);
        m_timeout.setSingleShot(true);
        m_timeout.setInterval(15000);
        connect(&m_timeout, &QTimer::timeout, this, [this] { fail(0x04); });
        connect(m_client, &QTcpSocket::readyRead, this, [this] { onClientData(); });
        connect(m_upstream, &QTcpSocket::readyRead, this, [this] { onUpstreamData(); });
        connect(m_upstream, &QTcpSocket::connected, this, [this] { beginUpstreamHandshake(); });
        connect(m_client, &QTcpSocket::disconnected, this, [this] { closeSession(); });
        connect(m_upstream, &QTcpSocket::disconnected, this, [this] { closeSession(); });
        connect(m_upstream, &QTcpSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
            if (m_state != SessionState::Relay && m_state != SessionState::Closed)
                fail(0x04);
            else
                closeSession();
        });
        m_timeout.start();
    }

    ~ProxySession() override
    {
        if (m_client)
            m_client->abort();
        if (m_upstream)
            m_upstream->abort();
    }

private:
    void onClientData()
    {
        if (m_state == SessionState::Relay) {
            const auto payload = m_client->readAll();
            if (!payload.isEmpty())
                m_upstream->write(payload);
            return;
        }

        m_clientBuffer.append(m_client->readAll());
        processClientHandshake();
        if (m_state == SessionState::Relay && !m_clientBuffer.isEmpty()) {
            m_upstream->write(m_clientBuffer);
            m_clientBuffer.clear();
        }
    }

    void processClientHandshake()
    {
        while (true) {
            if (m_state == SessionState::ClientGreeting) {
                if (m_clientBuffer.size() < 2)
                    return;
                const int methodCount = static_cast<quint8>(m_clientBuffer.at(1));
                if (m_clientBuffer.size() < 2 + methodCount)
                    return;
                if (static_cast<quint8>(m_clientBuffer.at(0)) != 0x05) {
                    fail(0x01);
                    return;
                }

                bool supportsNoAuth = false;
                for (int i = 0; i < methodCount; ++i)
                    supportsNoAuth |= static_cast<quint8>(m_clientBuffer.at(2 + i)) == 0x00;
                m_clientBuffer.remove(0, 2 + methodCount);
                if (!supportsNoAuth) {
                    m_client->write(QByteArray::fromHex("05ff"));
                    closeSession();
                    return;
                }

                m_client->write(QByteArray::fromHex("0500"));
                m_state = SessionState::ClientRequest;
                continue;
            }

            if (m_state == SessionState::ClientRequest) {
                if (m_clientBuffer.size() < 4)
                    return;
                if (static_cast<quint8>(m_clientBuffer.at(0)) != 0x05
                    || static_cast<quint8>(m_clientBuffer.at(1)) != 0x01) {
                    fail(0x07);
                    return;
                }

                const int packetLength = socksPacketLength(m_clientBuffer, 0);
                if (packetLength < 0)
                    return;
                if (packetLength == 0) {
                    fail(0x08);
                    return;
                }
                if (m_clientBuffer.size() < packetLength)
                    return;

                m_connectRequest = m_clientBuffer.left(packetLength);
                m_clientBuffer.remove(0, packetLength);
                m_state = SessionState::ConnectingUpstream;
                m_upstream->connectToHost(m_upstreamHost, m_upstreamPort);
                return;
            }
            return;
        }
    }

    void beginUpstreamHandshake()
    {
        if (m_username.isEmpty()) {
            m_upstream->write(QByteArray::fromHex("050100"));
        } else {
            m_upstream->write(QByteArray::fromHex("05020002"));
        }
        m_state = SessionState::UpstreamGreeting;
    }

    void onUpstreamData()
    {
        if (m_state == SessionState::Relay) {
            const auto payload = m_upstream->readAll();
            if (!payload.isEmpty())
                m_client->write(payload);
            return;
        }

        m_upstreamBuffer.append(m_upstream->readAll());
        processUpstreamHandshake();
        if (m_state == SessionState::Relay) {
            if (!m_upstreamBuffer.isEmpty()) {
                m_client->write(m_upstreamBuffer);
                m_upstreamBuffer.clear();
            }
            // The application may send its first TLS/HTTP bytes in the same
            // packet as the SOCKS5 CONNECT request. They were buffered while
            // the upstream tunnel was being established.
            if (!m_clientBuffer.isEmpty()) {
                m_upstream->write(m_clientBuffer);
                m_clientBuffer.clear();
            }
        }
    }

    void processUpstreamHandshake()
    {
        if (m_state == SessionState::UpstreamGreeting) {
            if (m_upstreamBuffer.size() < 2)
                return;
            if (static_cast<quint8>(m_upstreamBuffer.at(0)) != 0x05) {
                fail(0x01);
                return;
            }

            const auto method = static_cast<quint8>(m_upstreamBuffer.at(1));
            m_upstreamBuffer.remove(0, 2);
            if (method == 0x00) {
                sendUpstreamConnectRequest();
                return;
            }
            if (method == 0x02 && !m_username.isEmpty()) {
                const auto user = m_username.toUtf8();
                const auto pass = m_password.toUtf8();
                QByteArray auth;
                auth.append(char(0x01));
                auth.append(char(user.size()));
                auth.append(user);
                auth.append(char(pass.size()));
                auth.append(pass);
                m_upstream->write(auth);
                m_state = SessionState::UpstreamAuthentication;
                return;
            }
            fail(0x02);
            return;
        }

        if (m_state == SessionState::UpstreamAuthentication) {
            if (m_upstreamBuffer.size() < 2)
                return;
            const bool authenticated = static_cast<quint8>(m_upstreamBuffer.at(0)) == 0x01
                                       && static_cast<quint8>(m_upstreamBuffer.at(1)) == 0x00;
            m_upstreamBuffer.remove(0, 2);
            if (!authenticated) {
                fail(0x02);
                return;
            }
            sendUpstreamConnectRequest();
            return;
        }

        if (m_state == SessionState::UpstreamConnect) {
            const int packetLength = socksPacketLength(m_upstreamBuffer, 0);
            if (packetLength < 0)
                return;
            if (packetLength == 0) {
                fail(0x01);
                return;
            }
            if (m_upstreamBuffer.size() < packetLength)
                return;

            const auto response = m_upstreamBuffer.left(packetLength);
            m_upstreamBuffer.remove(0, packetLength);
            const bool connected = static_cast<quint8>(response.at(1)) == 0x00;
            m_client->write(response);
            if (!connected) {
                closeSession();
                return;
            }

            m_state = SessionState::Relay;
            m_timeout.stop();
        }
    }

    void sendUpstreamConnectRequest()
    {
        m_upstream->write(m_connectRequest);
        m_state = SessionState::UpstreamConnect;
    }

    void fail(quint8 code)
    {
        if (m_state == SessionState::Closed)
            return;
        if (m_client && m_client->state() == QAbstractSocket::ConnectedState)
            m_client->write(makeSocksReply(code));
        closeSession();
    }

    void closeSession()
    {
        if (m_state == SessionState::Closed)
            return;
        m_state = SessionState::Closed;
        m_timeout.stop();
        if (m_client)
            m_client->disconnectFromHost();
        if (m_upstream)
            m_upstream->disconnectFromHost();
        deleteLater();
    }

    QTcpSocket* m_client = nullptr;
    QTcpSocket* m_upstream = nullptr;
    QString m_upstreamHost;
    quint16 m_upstreamPort = 0;
    QString m_username;
    QString m_password;
    QByteArray m_clientBuffer;
    QByteArray m_upstreamBuffer;
    QByteArray m_connectRequest;
    SessionState m_state = SessionState::ClientGreeting;
    QTimer m_timeout;
};

LocalSocks5Relay::LocalSocks5Relay(QObject* parent) : QObject(parent)
{
    connect(&m_server, &QTcpServer::newConnection, this, &LocalSocks5Relay::acceptPendingConnections);
}

LocalSocks5Relay::~LocalSocks5Relay()
{
    stop();
}

bool LocalSocks5Relay::start(const QString& upstreamHost, quint16 upstreamPort, const QString& username,
                             const QString& password, quint16 localPort, QString* error)
{
    stop();

    if (upstreamHost.trimmed().isEmpty() || upstreamPort == 0) {
        if (error)
            *error = tr("Enter a valid upstream SOCKS5 host and port.");
        return false;
    }
    if (username.isEmpty() && !password.isEmpty()) {
        if (error)
            *error = tr("A SOCKS5 password requires a username.");
        return false;
    }
    if (username.toUtf8().size() > 255 || password.toUtf8().size() > 255) {
        if (error)
            *error = tr("SOCKS5 username and password must each be 255 bytes or less.");
        return false;
    }

    m_upstreamHost = upstreamHost.trimmed();
    m_upstreamPort = upstreamPort;
    m_username = username;
    m_password = password;

    if (!m_server.listen(QHostAddress::LocalHost, localPort)) {
        if (error)
            *error = m_server.errorString();
        return false;
    }
    emit listeningChanged(true);
    return true;
}

void LocalSocks5Relay::stop()
{
    m_server.close();
    const auto sessions = m_sessions;
    for (auto* session : sessions) {
        if (session)
            session->deleteLater();
    }
    m_sessions.clear();
    m_password.clear();
    m_username.clear();
    emit listeningChanged(false);
}

bool LocalSocks5Relay::isRunning() const
{
    return m_server.isListening();
}

quint16 LocalSocks5Relay::localPort() const
{
    return m_server.serverPort();
}

void LocalSocks5Relay::acceptPendingConnections()
{
    while (m_server.hasPendingConnections()) {
        auto* socket = m_server.nextPendingConnection();
        if (!socket)
            continue;
        auto* session = new ProxySession(socket, m_upstreamHost, m_upstreamPort, m_username, m_password, this);
        m_sessions.insert(session);
        connect(session, &QObject::destroyed, this, [this, session] { m_sessions.remove(session); });
    }
}

LocalProxyManager::LocalProxyManager(QNetworkAccessManager* network, SettingsObject* settings, QObject* parent)
    : QObject(parent), m_network(network), m_settings(settings), m_relay(this)
{
    connect(&m_relay, &LocalSocks5Relay::listeningChanged, this, &LocalProxyManager::stateChanged);

    // Re-enable a passwordless relay after restart. Passwords are intentionally
    // not persisted; authenticated upstreams must be started by the user.
    if (m_settings && m_settings->get(QStringLiteral("PinnecomnProxyEnabled")).toBool()) {
        QString error;
        if (!start(savedUpstreamHost(), savedUpstreamPort(), savedUsername(), QString(), savedLocalPort(), &error))
            emit proxyError(error);
    }
}

bool LocalProxyManager::start(const QString& upstreamHost, quint16 upstreamPort, const QString& username,
                              const QString& password, quint16 localPort, QString* error)
{
    if (!m_network) {
        if (error)
            *error = tr("The launcher's network manager is unavailable.");
        return false;
    }

    if (m_factoryInstalled)
        restoreNetworkProxy();

    if (!m_relay.start(upstreamHost, upstreamPort, username, password, localPort, error))
        return false;

    m_previousProxy = m_network->proxy();
    installProviderProxyFactory();

    if (m_settings) {
        m_settings->set(QStringLiteral("PinnecomnProxyHost"), upstreamHost.trimmed());
        m_settings->set(QStringLiteral("PinnecomnProxyPort"), upstreamPort);
        m_settings->set(QStringLiteral("PinnecomnProxyUser"), username);
        m_settings->set(QStringLiteral("PinnecomnProxyLocalPort"), m_relay.localPort());
        // Do not write the upstream password to the launcher INI file.
        m_settings->set(QStringLiteral("PinnecomnProxyEnabled"), username.isEmpty());
    }

    return true;
}

void LocalProxyManager::stop()
{
    // LocalSocks5Relay emits the stopped state; do not emit it a second time here.
    m_relay.stop();
    if (m_factoryInstalled)
        restoreNetworkProxy();
    if (m_settings)
        m_settings->set(QStringLiteral("PinnecomnProxyEnabled"), false);
}

bool LocalProxyManager::isRunning() const
{
    return m_relay.isRunning();
}

quint16 LocalProxyManager::localPort() const
{
    return m_relay.localPort();
}

QString LocalProxyManager::savedUpstreamHost() const
{
    return m_settings ? m_settings->get(QStringLiteral("PinnecomnProxyHost")).toString() : QString();
}

quint16 LocalProxyManager::savedUpstreamPort() const
{
    return m_settings ? m_settings->get(QStringLiteral("PinnecomnProxyPort")).toUInt() : 1080;
}

QString LocalProxyManager::savedUsername() const
{
    return m_settings ? m_settings->get(QStringLiteral("PinnecomnProxyUser")).toString() : QString();
}

quint16 LocalProxyManager::savedLocalPort() const
{
    return m_settings ? m_settings->get(QStringLiteral("PinnecomnProxyLocalPort")).toUInt() : 10808;
}

void LocalProxyManager::installProviderProxyFactory()
{
    if (!m_network || m_factoryInstalled)
        return;
    // QNetworkAccessManager ignores its proxy factory when a concrete proxy was
    // installed with setProxy(). DefaultProxy delegates selection to the factory.
    m_network->setProxy(QNetworkProxy(QNetworkProxy::DefaultProxy));
    m_network->setProxyFactory(new ProviderProxyFactory(m_relay.localPort(), m_previousProxy));
    m_factoryInstalled = true;
}

void LocalProxyManager::restoreNetworkProxy()
{
    if (!m_network || !m_factoryInstalled)
        return;
    m_network->setProxyFactory(nullptr);
    m_network->setProxy(m_previousProxy);
    m_factoryInstalled = false;
}
