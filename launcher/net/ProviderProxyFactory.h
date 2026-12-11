// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QNetworkProxy>
#include <QNetworkProxyFactory>

/**
 * Routes only Modrinth and CurseForge web traffic through the managed local proxy.
 * Other launcher traffic continues to use the user's regular proxy configuration.
 */
class ProviderProxyFactory final : public QNetworkProxyFactory {
public:
    void setFallbackProxy(const QNetworkProxy& proxy) { m_fallbackProxy = proxy; }
    void setProviderProxy(const QNetworkProxy& proxy);

protected:
    QList<QNetworkProxy> queryProxy(const QNetworkProxyQuery& query = QNetworkProxyQuery()) override;

private:
    static bool matchesDomain(const QString& host, const QString& domain);

    QNetworkProxy m_fallbackProxy = QNetworkProxy(QNetworkProxy::DefaultProxy);
    QNetworkProxy m_providerProxy = QNetworkProxy(QNetworkProxy::NoProxy);
    bool m_providerProxyEnabled = false;
};
