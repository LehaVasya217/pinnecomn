// SPDX-License-Identifier: GPL-3.0-only
/*
 *  Prism Launcher - Minecraft Launcher
 *  Copyright (c) 2022 Jamie Mansfield <jmansfield@cadixdev.org>
 *  Copyright (C) 2022 Sefa Eyeoglu <contact@scrumplex.net>
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, version 3.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <https://www.gnu.org/licenses/>.
 *
 * This file incorporates work covered by the following copyright and
 * permission notice:
 *
 *      Copyright 2013-2021 MultiMC Contributors
 *
 *      Licensed under the Apache License, Version 2.0 (the "License");
 *      you may not use this file except in compliance with the License.
 *      You may obtain a copy of the License at
 *
 *          http://www.apache.org/licenses/LICENSE-2.0
 *
 *      Unless required by applicable law or agreed to in writing, software
 *      distributed under the License is distributed on an "AS IS" BASIS,
 *      WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 *      See the License for the specific language governing permissions and
 *      limitations under the License.
 */

#include "ProxyPage.h"
#include "ui_ProxyPage.h"

#include <QButtonGroup>
#include <QTabBar>
#include <QCheckBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "Application.h"
#include "net/ProviderProxyManager.h"
#include "settings/SettingsObject.h"

ProxyPage::ProxyPage(QWidget* parent) : QWidget(parent), ui(new Ui::ProxyPage)
{
    ui->setupUi(this);
    buildProviderProxyControls();
    loadSettings();
    updateCheckboxStuff();

    connect(ui->proxyGroup, &QButtonGroup::buttonClicked, this, &ProxyPage::proxyGroupChanged);
}

ProxyPage::~ProxyPage()
{
    delete ui;
}

bool ProxyPage::apply()
{
    applySettings();
    return true;
}

void ProxyPage::updateCheckboxStuff()
{
    bool enableEditing = ui->proxyHTTPBtn->isChecked() || ui->proxySOCKS5Btn->isChecked();
    ui->proxyAddrBox->setEnabled(enableEditing);
    ui->proxyAuthBox->setEnabled(enableEditing);
}

void ProxyPage::proxyGroupChanged([[maybe_unused]] QAbstractButton* button)
{
    updateCheckboxStuff();
}

void ProxyPage::applySettings()
{
    auto s = APPLICATION->settings();

    // Proxy
    QString proxyType = "None";
    if (ui->proxyDefaultBtn->isChecked())
        proxyType = "Default";
    else if (ui->proxyNoneBtn->isChecked())
        proxyType = "None";
    else if (ui->proxySOCKS5Btn->isChecked())
        proxyType = "SOCKS5";
    else if (ui->proxyHTTPBtn->isChecked())
        proxyType = "HTTP";

    s->set("ProxyType", proxyType);
    s->set("ProxyAddr", ui->proxyAddrEdit->text());
    s->set("ProxyPort", ui->proxyPortEdit->value());
    s->set("ProxyUser", ui->proxyUserEdit->text());
    s->set("ProxyPass", ui->proxyPassEdit->text());

    APPLICATION->updateProxySettings(proxyType, ui->proxyAddrEdit->text(), ui->proxyPortEdit->value(), ui->proxyUserEdit->text(),
                                     ui->proxyPassEdit->text());

    saveProviderProxySettings();
    if (m_providerProxyAutoStart->isChecked() && APPLICATION->providerProxyManager() &&
        !APPLICATION->providerProxyManager()->isActive()) {
        QString error;
        if (!APPLICATION->providerProxyManager()->startFromSettings(&error)) {
            QMessageBox::warning(this, tr("Local provider proxy"), error);
        }
    }
}
void ProxyPage::loadSettings()
{
    auto s = APPLICATION->settings();
    // Proxy
    QString proxyType = s->get("ProxyType").toString();
    if (proxyType == "Default")
        ui->proxyDefaultBtn->setChecked(true);
    else if (proxyType == "None")
        ui->proxyNoneBtn->setChecked(true);
    else if (proxyType == "SOCKS5")
        ui->proxySOCKS5Btn->setChecked(true);
    else if (proxyType == "HTTP")
        ui->proxyHTTPBtn->setChecked(true);

    ui->proxyAddrEdit->setText(s->get("ProxyAddr").toString());
    ui->proxyPortEdit->setValue(s->get("ProxyPort").value<uint16_t>());
    ui->proxyUserEdit->setText(s->get("ProxyUser").toString());
    ui->proxyPassEdit->setText(s->get("ProxyPass").toString());

    m_providerProxyExecutable->setText(s->get("ProviderProxyExecutable").toString());
    m_providerProxyConfig->setText(s->get("ProviderProxyConfig").toString());
    const int savedPort = s->get("ProviderProxyPort").toInt();
    m_providerProxyPort->setValue(savedPort > 0 ? savedPort : 20808);
    m_providerProxyAutoStart->setChecked(s->get("ProviderProxyAutoStart").toBool());

    if (APPLICATION->providerProxyManager() && APPLICATION->providerProxyManager()->isActive()) {
        m_providerProxyStatus->setText(tr("Provider proxy is active."));
        m_providerProxyStart->setEnabled(false);
        m_providerProxyStop->setEnabled(true);
    }
}

void ProxyPage::buildProviderProxyControls()
{
    auto* group = new QGroupBox(tr("Local proxy for Modrinth and CurseForge"), this);
    auto* layout = new QGridLayout(group);

    auto* explanation = new QLabel(
        tr("Starts a local sing-box process and routes only Modrinth/CurseForge requests through it. "
           "Configure a reachable remote outbound in your sing-box config; the launcher does not bundle proxy servers or credentials."),
        group);
    explanation->setWordWrap(true);
    layout->addWidget(explanation, 0, 0, 1, 3);

    m_providerProxyExecutable = new QLineEdit(group);
    m_providerProxyExecutable->setPlaceholderText(tr("Path to sing-box executable"));
    auto* executableBrowse = new QPushButton(tr("Browse…"), group);
    layout->addWidget(new QLabel(tr("Executable:"), group), 1, 0);
    layout->addWidget(m_providerProxyExecutable, 1, 1);
    layout->addWidget(executableBrowse, 1, 2);

    m_providerProxyConfig = new QLineEdit(group);
    m_providerProxyConfig->setPlaceholderText(tr("Path to sing-box JSON/YAML config"));
    auto* configBrowse = new QPushButton(tr("Browse…"), group);
    layout->addWidget(new QLabel(tr("Config:"), group), 2, 0);
    layout->addWidget(m_providerProxyConfig, 2, 1);
    layout->addWidget(configBrowse, 2, 2);

    m_providerProxyPort = new QSpinBox(group);
    m_providerProxyPort->setRange(1, 65535);
    m_providerProxyPort->setValue(20808);
    layout->addWidget(new QLabel(tr("Local SOCKS5 port:"), group), 3, 0);
    layout->addWidget(m_providerProxyPort, 3, 1);

    m_providerProxyAutoStart = new QCheckBox(tr("Start automatically with the launcher"), group);
    layout->addWidget(m_providerProxyAutoStart, 4, 0, 1, 3);

    m_providerProxyStatus = new QLabel(tr("Provider proxy is not running."), group);
    layout->addWidget(m_providerProxyStatus, 5, 0, 1, 3);

    auto* buttons = new QVBoxLayout();
    m_providerProxyStart = new QPushButton(tr("Start local proxy"), group);
    m_providerProxyStop = new QPushButton(tr("Stop proxy"), group);
    m_providerProxyStop->setEnabled(false);
    buttons->addWidget(m_providerProxyStart);
    buttons->addWidget(m_providerProxyStop);
    layout->addLayout(buttons, 1, 3, 5, 1);

    connect(executableBrowse, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(this, tr("Select sing-box executable"));
        if (!path.isEmpty()) {
            m_providerProxyExecutable->setText(path);
        }
    });
    connect(configBrowse, &QPushButton::clicked, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(this, tr("Select sing-box config"), QString(),
                                                          tr("Configuration files (*.json *.yaml *.yml);;All files (*)"));
        if (!path.isEmpty()) {
            m_providerProxyConfig->setText(path);
        }
    });
    connect(m_providerProxyStart, &QPushButton::clicked, this, [this]() {
        saveProviderProxySettings();
        QString error;
        if (!APPLICATION->providerProxyManager() || !APPLICATION->providerProxyManager()->startFromSettings(&error)) {
            QMessageBox::warning(this, tr("Local provider proxy"),
                                 error.isEmpty() ? tr("The proxy manager is unavailable.") : error);
        }
    });
    connect(m_providerProxyStop, &QPushButton::clicked, this, [this]() {
        if (APPLICATION->providerProxyManager()) {
            APPLICATION->providerProxyManager()->stop();
        }
    });

    if (APPLICATION->providerProxyManager()) {
        connect(APPLICATION->providerProxyManager(), &ProviderProxyManager::stateChanged, this,
                [this](const QString& message) { m_providerProxyStatus->setText(message); });
        connect(APPLICATION->providerProxyManager(), &ProviderProxyManager::activeChanged, this, [this](bool active) {
            m_providerProxyStart->setEnabled(!active);
            m_providerProxyStop->setEnabled(active);
        });
    }

    ui->verticalLayout_2->insertWidget(qMax(0, ui->verticalLayout_2->count() - 1), group);
}

void ProxyPage::saveProviderProxySettings()
{
    auto* settings = APPLICATION->settings();
    settings->set("ProviderProxyExecutable", m_providerProxyExecutable->text().trimmed());
    settings->set("ProviderProxyConfig", m_providerProxyConfig->text().trimmed());
    settings->set("ProviderProxyPort", m_providerProxyPort->value());
    settings->set("ProviderProxyAutoStart", m_providerProxyAutoStart->isChecked());
}

void ProxyPage::retranslate()
{
    ui->retranslateUi(this);
}
