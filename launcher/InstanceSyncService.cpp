// SPDX-License-Identifier: GPL-3.0-only
#include "InstanceSyncService.h"

#include "BaseInstance.h"
#include "InstanceList.h"
#include "settings/SettingsObject.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>

InstanceSyncService::InstanceSyncService(InstanceList* instances, SettingsObject* settings, QObject* parent)
    : QObject(parent), m_instances(instances), m_settings(settings)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(650);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &InstanceSyncService::onDirectoryChanged);
    connect(&m_debounce, &QTimer::timeout, this, &InstanceSyncService::processPendingChanges);

    loadGroups();
    rebuildWatchers();
}

QStringList InstanceSyncService::instanceIds() const
{
    QStringList ids;
    if (!m_instances)
        return ids;

    ids.reserve(m_instances->count());
    for (int i = 0; i < m_instances->count(); ++i) {
        if (auto* instance = m_instances->at(i))
            ids.append(instance->id());
    }
    return ids;
}

QString InstanceSyncService::instanceName(const QString& id) const
{
    if (!m_instances)
        return id;
    if (auto* instance = m_instances->getInstanceById(id))
        return instance->name();
    return id;
}

QList<QStringList> InstanceSyncService::groups() const
{
    return m_groups;
}

bool InstanceSyncService::linkInstances(const QString& firstId, const QString& secondId, QString* error)
{
    if (!m_instances || !m_instances->getInstanceById(firstId) || !m_instances->getInstanceById(secondId)) {
        if (error)
            *error = tr("One of the selected instances no longer exists.");
        return false;
    }
    if (firstId == secondId) {
        if (error)
            *error = tr("Choose two different instances.");
        return false;
    }

    QStringList merged{ firstId, secondId };
    QList<QStringList> remaining;
    for (const auto& group : m_groups) {
        const bool intersects = group.contains(firstId) || group.contains(secondId);
        if (intersects) {
            for (const auto& id : group) {
                if (!merged.contains(id))
                    merged.append(id);
            }
        } else {
            remaining.append(group);
        }
    }

    if (merged.size() < 2) {
        if (error)
            *error = tr("At least two instances are required.");
        return false;
    }

    remaining.append(merged);
    m_groups = remaining;
    saveGroups();
    rebuildWatchers();
    return true;
}

void InstanceSyncService::unlinkGroup(int index)
{
    if (index < 0 || index >= m_groups.size())
        return;
    m_groups.removeAt(index);
    saveGroups();
    rebuildWatchers();
}

void InstanceSyncService::loadGroups()
{
    m_groups.clear();
    if (!m_settings)
        return;

    const auto setting = m_settings->getOrRegisterSetting(QStringLiteral("PinnecomnSyncGroups"), QStringLiteral("[]"));
    const auto document = QJsonDocument::fromJson(setting->get().toString().toUtf8());
    if (!document.isArray())
        return;

    for (const auto& value : document.array()) {
        if (!value.isArray())
            continue;
        QStringList group;
        for (const auto& member : value.toArray()) {
            const auto id = member.toString();
            if (!id.isEmpty() && !group.contains(id) && m_instances && m_instances->getInstanceById(id))
                group.append(id);
        }
        if (group.size() > 1)
            m_groups.append(group);
    }
    saveGroups();
}

void InstanceSyncService::saveGroups()
{
    if (!m_settings)
        return;

    QJsonArray groupsArray;
    for (const auto& group : m_groups) {
        QJsonArray members;
        for (const auto& id : group)
            members.append(id);
        groupsArray.append(members);
    }
    const auto value = QString::fromUtf8(QJsonDocument(groupsArray).toJson(QJsonDocument::Compact));
    m_settings->set(QStringLiteral("PinnecomnSyncGroups"), value);
}

void InstanceSyncService::rebuildWatchers()
{
    const auto watched = m_watcher.directories();
    if (!watched.isEmpty())
        m_watcher.removePaths(watched);

    m_watchedDirectories.clear();
    m_snapshots.clear();
    m_pendingInstanceIds.clear();

    for (const auto& group : m_groups) {
        for (const auto& id : group) {
            auto* instance = m_instances ? m_instances->getInstanceById(id) : nullptr;
            if (!instance)
                continue;

            const QString rawModsPath = instance->modsRoot();
            if (rawModsPath.isEmpty())
                continue;
            const QString modsPath = QDir::cleanPath(QFileInfo(rawModsPath).absoluteFilePath());
            if (!QDir().mkpath(modsPath))
                continue;

            m_snapshots.insert(id, scanSnapshot(modsPath));
            m_watchedDirectories.insert(modsPath, id);
            if (!m_watcher.directories().contains(modsPath))
                m_watcher.addPath(modsPath);
        }
    }
}

QHash<QString, QByteArray> InstanceSyncService::scanSnapshot(const QString& modsPath) const
{
    QHash<QString, QByteArray> snapshot;
    const QDir directory(modsPath);
    const auto files = directory.entryList({ QStringLiteral("*.jar") }, QDir::Files | QDir::NoSymLinks, QDir::Name);
    for (const auto& fileName : files) {
        const auto hash = hashFile(directory.filePath(fileName));
        if (!hash.isEmpty())
            snapshot.insert(fileName, hash);
    }
    return snapshot;
}

QByteArray InstanceSyncService::hashFile(const QString& path) const
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};

    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd()) {
        const auto chunk = file.read(1024 * 1024);
        if (chunk.isEmpty() && file.error() != QFileDevice::NoError)
            return {};
        hash.addData(chunk);
    }
    return hash.result();
}

bool InstanceSyncService::copyVerifiedFile(const QString& sourcePath, const QString& destinationPath,
                                           const QByteArray& expectedHash, QString* error) const
{
    QFile source(sourcePath);
    if (!source.open(QIODevice::ReadOnly)) {
        if (error)
            *error = source.errorString();
        return false;
    }

    QSaveFile destination(destinationPath);
    if (!destination.open(QIODevice::WriteOnly)) {
        if (error)
            *error = destination.errorString();
        return false;
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!source.atEnd()) {
        const auto chunk = source.read(1024 * 1024);
        if (chunk.isEmpty() && source.error() != QFileDevice::NoError) {
            destination.cancelWriting();
            if (error)
                *error = source.errorString();
            return false;
        }
        hash.addData(chunk);
        if (destination.write(chunk) != chunk.size()) {
            destination.cancelWriting();
            if (error)
                *error = destination.errorString();
            return false;
        }
    }

    if (hash.result() != expectedHash) {
        destination.cancelWriting();
        if (error)
            *error = tr("The source file changed while it was being copied. It will be checked again.");
        return false;
    }

    if (!destination.commit()) {
        if (error)
            *error = destination.errorString();
        return false;
    }
    return true;
}

QStringList InstanceSyncService::membersFor(const QString& instanceId) const
{
    for (const auto& group : m_groups) {
        if (group.contains(instanceId))
            return group;
    }
    return {};
}

void InstanceSyncService::propagateFile(const QString& sourceId, const QString& fileName,
                                        const QByteArray& sourceHash, const QByteArray& previousSourceHash)
{
    const auto members = membersFor(sourceId);
    auto* sourceInstance = m_instances ? m_instances->getInstanceById(sourceId) : nullptr;
    if (!sourceInstance)
        return;

    const QString sourcePath = QDir(sourceInstance->modsRoot()).filePath(fileName);
    for (const auto& targetId : members) {
        if (targetId == sourceId)
            continue;

        auto* targetInstance = m_instances->getInstanceById(targetId);
        if (!targetInstance)
            continue;

        const QString destinationPath = QDir(targetInstance->modsRoot()).filePath(fileName);
        if (QFileInfo::exists(destinationPath)) {
            const auto targetHash = hashFile(destinationPath);
            if (targetHash == sourceHash) {
                m_snapshots[targetId].insert(fileName, sourceHash);
                continue;
            }

            const auto knownTargetHash = m_snapshots.value(targetId).value(fileName);
            const bool safeToReplace = !previousSourceHash.isEmpty()
                                       && knownTargetHash == previousSourceHash
                                       && targetHash == knownTargetHash;
            if (!safeToReplace) {
                emit syncConflict(sourceId, targetId, fileName,
                                  tr("A different file with this name already exists. Neither copy was changed."));
                continue;
            }
        }

        QString error;
        if (!copyVerifiedFile(sourcePath, destinationPath, sourceHash, &error)) {
            emit syncError(sourceId, fileName, error);
            continue;
        }

        m_snapshots[targetId].insert(fileName, sourceHash);
        emit modSynchronized(sourceId, targetId, fileName);
    }
}

void InstanceSyncService::onDirectoryChanged(const QString& path)
{
    const auto id = m_watchedDirectories.value(QDir::cleanPath(path));
    if (id.isEmpty())
        return;
    m_pendingInstanceIds.insert(id);
    m_debounce.start();
}

void InstanceSyncService::processPendingChanges()
{
    const auto pending = m_pendingInstanceIds;
    m_pendingInstanceIds.clear();

    bool filesStillChanging = false;
    for (const auto& id : pending) {
        auto* instance = m_instances ? m_instances->getInstanceById(id) : nullptr;
        if (!instance)
            continue;

        const auto current = scanSnapshot(instance->modsRoot());
        const auto previous = m_snapshots.value(id);
        auto stableSnapshot = previous;
        const QDir modsDirectory(instance->modsRoot());

        for (auto it = current.cbegin(); it != current.cend(); ++it) {
            const QFileInfo info(modsDirectory.filePath(it.key()));
            // Mod installers may create a JAR before they finish writing it.
            // Wait until its timestamp is stable before copying it to other instances.
            if (info.lastModified().msecsTo(QDateTime::currentDateTime()) < 1200) {
                filesStillChanging = true;
                m_pendingInstanceIds.insert(id);
                continue;
            }

            const auto previousHash = previous.value(it.key());
            if (previousHash != it.value())
                propagateFile(id, it.key(), it.value(), previousHash);
            stableSnapshot.insert(it.key(), it.value());
        }

        for (auto it = stableSnapshot.begin(); it != stableSnapshot.end();) {
            if (!current.contains(it.key()))
                it = stableSnapshot.erase(it);
            else
                ++it;
        }
        m_snapshots.insert(id, stableSnapshot);
    }

    if (filesStillChanging)
        m_debounce.start();
}
