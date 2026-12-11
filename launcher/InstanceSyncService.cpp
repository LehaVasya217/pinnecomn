// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceSyncService.h"

#include "BaseInstance.h"
#include "InstanceList.h"
#include "settings/Setting.h"
#include "settings/SettingsObject.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

InstanceSyncService::InstanceSyncService(InstanceList* instances, SettingsObject* settings, QObject* parent)
    : QObject(parent), m_instances(instances), m_settings(settings)
{
    loadGroups();

    if (m_settings) {
        // Preserve the enabled state of groups created by an earlier development build.
        const auto enabledSetting =
            m_settings->getOrRegisterSetting(QStringLiteral("PinnecomnSyncEnabled"), !m_groups.isEmpty());
        m_enabled = enabledSetting->get().toBool();
    }

    loadSyncedHashes();
}

QStringList InstanceSyncService::instanceIds() const
{
    QStringList ids;
    if (m_instances == nullptr) {
        return ids;
    }

    ids.reserve(m_instances->count());
    for (int i = 0; i < m_instances->count(); ++i) {
        if (auto* instance = m_instances->at(i)) {
            ids.append(instance->id());
        }
    }
    return ids;
}

QString InstanceSyncService::instanceName(const QString& id) const
{
    if (m_instances == nullptr) {
        return id;
    }
    if (auto* instance = m_instances->getInstanceById(id)) {
        return instance->name();
    }
    return id;
}

QList<QStringList> InstanceSyncService::groups() const
{
    return m_groups;
}

void InstanceSyncService::setEnabled(bool enabled)
{
    if (m_enabled == enabled) {
        return;
    }

    m_enabled = enabled;
    if (m_settings != nullptr) {
        m_settings->set(QStringLiteral("PinnecomnSyncEnabled"), enabled);
    }
    emit enabledChanged(enabled);
}

bool InstanceSyncService::hasLinkedInstance(const QString& instanceId) const
{
    return membersFor(instanceId).size() > 1;
}

bool InstanceSyncService::linkInstances(const QString& firstId, const QString& secondId, QString* error)
{
    if (m_instances == nullptr || m_instances->getInstanceById(firstId) == nullptr
        || m_instances->getInstanceById(secondId) == nullptr) {
        if (error != nullptr) {
            *error = tr("One of the selected instances no longer exists.");
        }
        return false;
    }
    if (firstId == secondId) {
        if (error != nullptr) {
            *error = tr("Choose two different instances.");
        }
        return false;
    }

    QStringList merged{ firstId, secondId };
    QList<QStringList> remaining;
    for (const auto& group : m_groups) {
        const bool intersects = group.contains(firstId) || group.contains(secondId);
        if (intersects) {
            for (const auto& id : group) {
                if (!merged.contains(id)) {
                    merged.append(id);
                }
            }
        } else {
            remaining.append(group);
        }
    }

    if (merged.size() < 2) {
        if (error != nullptr) {
            *error = tr("At least two instances are required.");
        }
        return false;
    }

    remaining.append(merged);
    m_groups = remaining;
    saveGroups();
    setEnabled(true);
    return true;
}

void InstanceSyncService::unlinkGroup(int index)
{
    if (index < 0 || index >= m_groups.size()) {
        return;
    }
    m_groups.removeAt(index);
    saveGroups();
}

void InstanceSyncService::loadGroups()
{
    m_groups.clear();
    if (m_settings == nullptr) {
        return;
    }

    const auto setting =
        m_settings->getOrRegisterSetting(QStringLiteral("PinnecomnSyncGroups"), QStringLiteral("[]"));
    const auto document = QJsonDocument::fromJson(setting->get().toString().toUtf8());
    if (!document.isArray()) {
        return;
    }

    for (const auto& value : document.array()) {
        if (!value.isArray()) {
            continue;
        }
        QStringList group;
        for (const auto& member : value.toArray()) {
            const auto id = member.toString();
            if (!id.isEmpty() && !group.contains(id) && m_instances != nullptr
                && m_instances->getInstanceById(id) != nullptr) {
                group.append(id);
            }
        }
        if (group.size() > 1) {
            m_groups.append(group);
        }
    }
    saveGroups();
}

void InstanceSyncService::saveGroups()
{
    if (m_settings == nullptr) {
        return;
    }

    QJsonArray groupsArray;
    for (const auto& group : m_groups) {
        QJsonArray members;
        for (const auto& id : group) {
            members.append(id);
        }
        groupsArray.append(members);
    }
    const auto value = QString::fromUtf8(QJsonDocument(groupsArray).toJson(QJsonDocument::Compact));
    m_settings->set(QStringLiteral("PinnecomnSyncGroups"), value);
}

void InstanceSyncService::loadSyncedHashes()
{
    m_syncedHashes.clear();
    if (m_settings == nullptr) {
        return;
    }

    const auto setting =
        m_settings->getOrRegisterSetting(QStringLiteral("PinnecomnSyncedFiles"), QStringLiteral("[]"));
    const auto document = QJsonDocument::fromJson(setting->get().toString().toUtf8());
    if (!document.isArray()) {
        return;
    }

    for (const auto& value : document.array()) {
        const auto object = value.toObject();
        const auto targetId = object.value(QStringLiteral("target")).toString();
        const auto fileName = object.value(QStringLiteral("file")).toString();
        const auto hash = QByteArray::fromHex(object.value(QStringLiteral("sha256")).toString().toLatin1());
        if (!targetId.isEmpty() && !fileName.isEmpty() && !hash.isEmpty()) {
            m_syncedHashes.insert(syncedHashKey(targetId, fileName), hash);
        }
    }
}

void InstanceSyncService::saveSyncedHashes()
{
    if (m_settings == nullptr) {
        return;
    }

    QJsonArray entries;
    for (auto it = m_syncedHashes.cbegin(); it != m_syncedHashes.cend(); ++it) {
        const auto separator = it.key().indexOf(QLatin1Char('\n'));
        if (separator <= 0) {
            continue;
        }

        QJsonObject entry;
        entry.insert(QStringLiteral("target"), it.key().left(separator));
        entry.insert(QStringLiteral("file"), it.key().mid(separator + 1));
        entry.insert(QStringLiteral("sha256"), QString::fromLatin1(it.value().toHex()));
        entries.append(entry);
    }

    const auto value = QString::fromUtf8(QJsonDocument(entries).toJson(QJsonDocument::Compact));
    m_settings->set(QStringLiteral("PinnecomnSyncedFiles"), value);
}

QString InstanceSyncService::syncedHashKey(const QString& targetId, const QString& fileName)
{
    return targetId + QLatin1Char('\n') + fileName;
}

QByteArray InstanceSyncService::hashFile(const QString& path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd()) {
        const auto chunk = file.read(static_cast<qint64>(1024) * 1024);
        if (chunk.isEmpty() && file.error() != QFileDevice::NoError) {
            return {};
        }
        hash.addData(chunk);
    }
    return hash.result();
}

bool InstanceSyncService::copyVerifiedFile(const QString& sourcePath, const QString& destinationPath,
                                           const QByteArray& expectedHash, QString* error)
{
    QFile source(sourcePath);
    if (!source.open(QIODevice::ReadOnly)) {
        if (error != nullptr) {
            *error = source.errorString();
        }
        return false;
    }

    QSaveFile destination(destinationPath);
    if (!destination.open(QIODevice::WriteOnly)) {
        if (error != nullptr) {
            *error = destination.errorString();
        }
        return false;
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!source.atEnd()) {
        const auto chunk = source.read(static_cast<qint64>(1024) * 1024);
        if (chunk.isEmpty() && source.error() != QFileDevice::NoError) {
            destination.cancelWriting();
            if (error != nullptr) {
                *error = source.errorString();
            }
            return false;
        }
        hash.addData(chunk);
        if (destination.write(chunk) != chunk.size()) {
            destination.cancelWriting();
            if (error != nullptr) {
                *error = destination.errorString();
            }
            return false;
        }
    }

    if (hash.result() != expectedHash) {
        destination.cancelWriting();
        if (error != nullptr) {
            *error = QObject::tr("The downloaded mod changed while it was being copied.");
        }
        return false;
    }

    if (!destination.commit()) {
        if (error != nullptr) {
            *error = destination.errorString();
        }
        return false;
    }
    return true;
}

QStringList InstanceSyncService::membersFor(const QString& instanceId) const
{
    for (const auto& group : m_groups) {
        if (group.contains(instanceId)) {
            return group;
        }
    }
    return {};
}

bool InstanceSyncService::synchronizeDownloadedMod(const QString& sourceId, const QString& fileName, QString* error)
{
    const QString safeFileName = QFileInfo(fileName).fileName();
    if (safeFileName.isEmpty() || safeFileName != fileName
        || !safeFileName.endsWith(QStringLiteral(".jar"), Qt::CaseInsensitive)) {
        if (error != nullptr) {
            *error = tr("Only downloaded JAR mods can be synchronized.");
        }
        return false;
    }

    const auto members = membersFor(sourceId);
    if (members.size() < 2) {
        if (error != nullptr) {
            *error = tr("The source instance is not linked to another instance.");
        }
        return false;
    }

    auto* sourceInstance = m_instances != nullptr ? m_instances->getInstanceById(sourceId) : nullptr;
    if (sourceInstance == nullptr || sourceInstance->modsRoot().isEmpty()) {
        if (error != nullptr) {
            *error = tr("The source instance or its mods folder is unavailable.");
        }
        return false;
    }

    const QString sourcePath = QDir(sourceInstance->modsRoot()).filePath(safeFileName);
    const QFileInfo sourceInfo(sourcePath);
    if (!sourceInfo.isFile() || sourceInfo.isSymLink()) {
        if (error != nullptr) {
            *error = tr("The downloaded mod file is not a regular file.");
        }
        return false;
    }

    const QByteArray sourceHash = hashFile(sourcePath);
    if (sourceHash.isEmpty()) {
        if (error != nullptr) {
            *error = tr("Could not calculate the downloaded mod's SHA-256 hash.");
        }
        return false;
    }

    bool allSucceeded = true;
    bool hashesChanged = false;

    // The source is also part of the managed set from this point on. This
    // allows a later download in another linked instance to update it safely.
    const QString sourceHashKey = syncedHashKey(sourceId, safeFileName);
    if (m_syncedHashes.value(sourceHashKey) != sourceHash) {
        m_syncedHashes.insert(sourceHashKey, sourceHash);
        hashesChanged = true;
    }

    for (const auto& targetId : members) {
        if (targetId == sourceId) {
            continue;
        }

        auto* targetInstance = m_instances->getInstanceById(targetId);
        if (targetInstance == nullptr || targetInstance->modsRoot().isEmpty()) {
            allSucceeded = false;
            emit syncError(sourceId, safeFileName, tr("A linked instance or its mods folder is unavailable."));
            continue;
        }

        const QString modsPath = targetInstance->modsRoot();
        if (!QDir().mkpath(modsPath)) {
            allSucceeded = false;
            emit syncError(sourceId, safeFileName, tr("Could not create the target mods folder."));
            continue;
        }

        const QString destinationPath = QDir(modsPath).filePath(safeFileName);
        const QFileInfo destinationInfo(destinationPath);
        const QString hashKey = syncedHashKey(targetId, safeFileName);

        if (destinationInfo.exists() || destinationInfo.isSymLink()) {
            if (!destinationInfo.isFile() || destinationInfo.isSymLink()) {
                allSucceeded = false;
                emit syncConflict(sourceId, targetId, safeFileName,
                                  tr("A non-regular file already uses this name. It was left untouched."));
                continue;
            }

            const QByteArray targetHash = hashFile(destinationPath);
            const QByteArray lastSyncedHash = m_syncedHashes.value(hashKey);
            if (targetHash == sourceHash) {
                // An identical file that was never copied by Pinnecomn may be a
                // user's pre-existing mod. Leave it untracked so future updates
                // cannot silently overwrite it. Keep the tracking hash only for
                // copies that Pinnecomn already owns.
                if (!lastSyncedHash.isEmpty() && lastSyncedHash != sourceHash) {
                    m_syncedHashes.insert(hashKey, sourceHash);
                    hashesChanged = true;
                }
                continue;
            }

            if (lastSyncedHash.isEmpty() || targetHash != lastSyncedHash) {
                allSucceeded = false;
                emit syncConflict(sourceId, targetId, safeFileName,
                                  tr("A different mod with this name already exists. It was not overwritten."));
                continue;
            }
        }

        QString copyError;
        if (!copyVerifiedFile(sourcePath, destinationPath, sourceHash, &copyError)) {
            allSucceeded = false;
            emit syncError(sourceId, safeFileName, copyError);
            continue;
        }

        m_syncedHashes.insert(hashKey, sourceHash);
        hashesChanged = true;
        emit modSynchronized(sourceId, targetId, safeFileName);
    }

    if (hashesChanged) {
        saveSyncedHashes();
    }

    if (!allSucceeded && error != nullptr) {
        *error = tr("Some linked instances could not be updated. Check the sync status for details.");
    }
    return allSucceeded;
}
