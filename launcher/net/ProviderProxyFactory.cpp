// SPDX-License-Identifier: GPL-3.0-only
#include "ProviderProxyFactory.h"

#include <QUrl>

void ProviderProxyFactory::setProviderProxy(const QNetworkProxy& proxy)
{
    m_providerProxy = proxy;
    m_providerProxyEnabled = proxy.type() != QNetworkProxy::NoProxy && proxy.type() != QNetworkProxy::DefaultProxy;
}

bool ProviderProxyFactory::matchesDomain(const QString& host, const QString& domain)
{
    return host == domain || host.endsWith(QStringLiteral(".") + domain);
}

QList<QNetworkProxy> ProviderProxyFactory::queryProxy(const QNetworkProxyQuery& query)
{
    if (m_providerProxyEnabled) {
        const QString host = query.url().host().toLower();
        static const QStringList providerDomains = {
            QStringLiteral("modrinth.com"),
            QStringLiteral("modrinth-labs.com"),
            QStringLiteral("curseforge.com"),
            QStringLiteral("forgecdn.net"),
            QStringLiteral("cursecdn.com"),
        };

        for (const QString& domain : providerDomains) {
            if (matchesDomain(host, domain)) {
                return { m_providerProxy };
            }
        }
    }

    if (m_fallbackProxy.type() == QNetworkProxy::DefaultProxy) {
        const auto systemProxies = QNetworkProxyFactory::systemProxyForQuery(query);
        return systemProxies.isEmpty() ? QList<QNetworkProxy>{ QNetworkProxy(QNetworkProxy::NoProxy) } : systemProxies;
    }

    return { m_fallbackProxy };
}
