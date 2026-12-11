// SPDX-License-Identifier: GPL-3.0-only
#include "LocalProxyDialog.h"

#include "LocalProxyManager.h"

#include <QAbstractAnimation>
#include <QFont>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QPropertyAnimation>
#include <QSpinBox>
#include <QVBoxLayout>

LocalProxyDialog::LocalProxyDialog(LocalProxyManager* manager, QWidget* parent)
    : QDialog(parent), m_manager(manager)
{
    setWindowTitle(tr("Local download proxy"));
    setObjectName(QStringLiteral("PinnecomnFeatureDialog"));
    setStyleSheet(QStringLiteral(
        "QDialog#PinnecomnFeatureDialog { background: palette(window); }"
        "QLineEdit, QSpinBox { border: 1px solid palette(mid); border-radius: 8px; padding: 6px; }"
        "QPushButton { border: 1px solid palette(mid); border-radius: 8px; padding: 8px 14px; }"
        "QPushButton:hover { border-color: palette(highlight); background: palette(midlight); }"
        "QPushButton:default { border-color: palette(highlight); }"
    ));
    setMinimumWidth(500);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(24, 22, 24, 20);
    root->setSpacing(14);

    auto* title = new QLabel(tr("Route mod downloads through your own proxy"), this);
    QFont titleFont = title->font();
    titleFont.setPointSize(titleFont.pointSize() + 4);
    titleFont.setBold(true);
    title->setObjectName(QStringLiteral("FeatureTitle"));
    title->setFont(titleFont);
    root->addWidget(title);

    auto* description = new QLabel(
        tr("The launcher starts a loopback-only SOCKS5 relay and forwards Modrinth and CurseForge traffic to an upstream SOCKS5 server. Other launcher traffic keeps its existing route."),
        this);
    description->setWordWrap(true);
    root->addWidget(description);

    auto* form = new QFormLayout();
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(10);

    m_host = new QLineEdit(m_manager->savedUpstreamHost(), this);
    m_host->setPlaceholderText(tr("your-vps.example"));
    m_upstreamPort = new QSpinBox(this);
    m_upstreamPort->setRange(1, 65535);
    m_upstreamPort->setValue(m_manager->savedUpstreamPort() ? m_manager->savedUpstreamPort() : 1080);
    m_username = new QLineEdit(m_manager->savedUsername(), this);
    m_username->setPlaceholderText(tr("Optional"));
    m_password = new QLineEdit(this);
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(tr("Not saved to disk"));
    m_localPort = new QSpinBox(this);
    m_localPort->setRange(1024, 65535);
    m_localPort->setValue(m_manager->savedLocalPort() ? m_manager->savedLocalPort() : 10808);

    form->addRow(tr("Upstream SOCKS5 host"), m_host);
    form->addRow(tr("Upstream port"), m_upstreamPort);
    form->addRow(tr("Username"), m_username);
    form->addRow(tr("Password"), m_password);
    form->addRow(tr("Local port"), m_localPort);
    root->addLayout(form);

    auto* securityNote = new QLabel(
        tr("Use a SOCKS5 endpoint you control or trust. The password stays in memory and is not written to the launcher settings file. When authentication is enabled, start the relay manually after each restart."),
        this);
    securityNote->setWordWrap(true);
    root->addWidget(securityNote);

    m_status = new QLabel(this);
    m_status->setWordWrap(true);
    root->addWidget(m_status);

    auto* buttons = new QHBoxLayout();
    buttons->addStretch(1);
    auto* start = new QPushButton(tr("Start proxy"), this);
    auto* stop = new QPushButton(tr("Stop proxy"), this);
    auto* close = new QPushButton(tr("Close"), this);
    connect(start, &QPushButton::clicked, this, &LocalProxyDialog::startProxy);
    connect(stop, &QPushButton::clicked, this, &LocalProxyDialog::stopProxy);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    buttons->addWidget(start);
    buttons->addWidget(stop);
    buttons->addWidget(close);
    root->addLayout(buttons);

    connect(m_manager, &LocalProxyManager::stateChanged, this, &LocalProxyDialog::refreshState);
    connect(m_manager, &LocalProxyManager::proxyError, m_status, &QLabel::setText);
    refreshState();

    auto* fade = new QPropertyAnimation(this, "windowOpacity", this);
    fade->setDuration(180);
    fade->setStartValue(0.0);
    fade->setEndValue(1.0);
    fade->start(QAbstractAnimation::DeleteWhenStopped);
}

void LocalProxyDialog::startProxy()
{
    QString error;
    if (!m_manager->start(m_host->text(), static_cast<quint16>(m_upstreamPort->value()),
                          m_username->text(), m_password->text(),
                          static_cast<quint16>(m_localPort->value()), &error)) {
        m_status->setText(tr("Could not start proxy: %1").arg(error));
        return;
    }
    m_status->setText(tr("Proxy running at 127.0.0.1:%1. Modrinth and CurseForge requests are routed through it.")
                          .arg(m_manager->localPort()));
    m_password->clear();
}

void LocalProxyDialog::stopProxy()
{
    m_manager->stop();
    m_status->setText(tr("Local proxy stopped. Existing network routing has been restored."));
    m_password->clear();
}

void LocalProxyDialog::refreshState()
{
    if (m_manager->isRunning())
        m_status->setText(tr("Running — 127.0.0.1:%1").arg(m_manager->localPort()));
    else
        m_status->setText(tr("Stopped"));
}
