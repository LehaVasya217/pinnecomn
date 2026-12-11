// SPDX-License-Identifier: GPL-3.0-only
#include "ProviderProxyManager.h"

#include <QFileInfo>
#include <QHostAddress>
#include <QNetworkProxy>
#include <QStandardPaths>
#include <QTcpSocket>

#include "ProviderProxyFactory.h"
#include "settings/SettingsObject.h"

ProviderProxyManager::ProviderProxyManager(SettingsObject* settings, ProviderProxyFactory* proxyFactory, QObject* parent)
    : QObject(parent), m_settings(settings), m_proxyFactory(proxyFactory)
{
    connect(&m_process, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus exitStatus) {
        Q_UNUSED(exitCode);
        Q_UNUSED(exitStatus);
        setInactive(tr("Local provider proxy stopped."));
    });
    connect(&m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            setInactive(tr("Could not start the local proxy process: %1").arg(m_process.errorString()));
        }
    });
}

ProviderProxyManager::~ProviderProxyManager()
{
    stop();
}

bool ProviderProxyManager::startFromSettings(QString* error)
{
    if (m_active && m_process.state() != QProcess::NotRunning) {
        return true;
    }

    if (!m_settings || !m_proxyFactory) {
        if (error) {
            *error = tr("The proxy manager has not been initialized.");
        }
        return false;
    }

    const QString executable = m_settings->get("ProviderProxyExecutable").toString().trimmed();
    const QString configPath = m_settings->get("ProviderProxyConfig").toString().trimmed();
    const int port = m_settings->get("ProviderProxyPort").toInt() > 0 ? m_settings->get("ProviderProxyPort").toInt() : 20808;

    const QFileInfo configInfo(configPath);
    if (executable.isEmpty()) {
        if (error) {
            *error = tr("Select the sing-box executable first.");
        }
        return false;
    }
    if (!QFileInfo(executable).isFile() && QStandardPaths::findExecutable(executable).isEmpty()) {
        if (error) {
            *error = tr("The configured proxy executable does not exist.");
        }
        return false;
    }
    if (!configInfo.isFile()) {
        if (error) {
            *error = tr("Select a valid sing-box configuration file.");
        }
        return false;
    }
    if (port < 1 || port > 65535) {
        if (error) {
            *error = tr("The local proxy port must be between 1 and 65535.");
        }
        return false;
    }

    m_process.setProgram(executable);
    m_process.setArguments({ QStringLiteral("run"), QStringLiteral("-c"), configInfo.absoluteFilePath() });
    m_process.setWorkingDirectory(configInfo.absolutePath());
    m_process.setProcessChannelMode(QProcess::MergedChannels);
    m_process.start();

    if (!m_process.waitForStarted(3000)) {
        if (error) {
            *error = tr("The local proxy process could not be started: %1").arg(m_process.errorString());
        }
        return false;
    }

    // Verify that the configured inbound is actually listening before routing requests to it.
    QTcpSocket probe;
    probe.connectToHost(QHostAddress::LocalHost, static_cast<quint16>(port));
    if (!probe.waitForConnected(5000)) {
        const QString processOutput = QString::fromLocal8Bit(m_process.readAll()).trimmed();
        const QString details = processOutput.isEmpty() ? probe.errorString() : processOutput;
        m_process.terminate();
        if (!m_process.waitForFinished(1200)) {
            m_process.kill();
            m_process.waitForFinished(1200);
        }
        if (error) {
            *error = tr("The proxy started, but 127.0.0.1:%1 did not accept connections. Check the inbound address and port in your sing-box config. %2")
                         .arg(port)
                         .arg(details);
        }
        return false;
    }
    probe.disconnectFromHost();

    m_proxyFactory->setProviderProxy(
        QNetworkProxy(QNetworkProxy::Socks5Proxy, QStringLiteral("127.0.0.1"), static_cast<quint16>(port)));
    m_active = true;
    emit activeChanged(true);
    emit stateChanged(tr("Connected. Modrinth and CurseForge traffic is routed through 127.0.0.1:%1.").arg(port));
    return true;
}

void ProviderProxyManager::stop()
{
    if (m_proxyFactory) {
        m_proxyFactory->setProviderProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    }

    const bool wasActive = m_active;
    m_active = false;

    if (m_process.state() != QProcess::NotRunning) {
        m_process.terminate();
        if (!m_process.waitForFinished(1500)) {
            m_process.kill();
            m_process.waitForFinished(1500);
        }
    }

    if (wasActive) {
        emit activeChanged(false);
        emit stateChanged(tr("Local provider proxy is disabled."));
    }
}

void ProviderProxyManager::setInactive(const QString& message)
{
    if (m_proxyFactory) {
        m_proxyFactory->setProviderProxy(QNetworkProxy(QNetworkProxy::NoProxy));
    }

    const bool wasActive = m_active;
    m_active = false;
    if (wasActive) {
        emit activeChanged(false);
    }
    emit stateChanged(message);
}
