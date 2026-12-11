// SPDX-License-Identifier: GPL-3.0-only
#include "ModSyncManager.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QLoggingCategory>
#include <QQueue>
#include <QSaveFile>

#include "BaseInstance.h"
#include "InstanceList.h"

Q_LOGGING_CATEGORY(pinnecomnModSyncLog, "launcher.modsync")

ModSyncManager::ModSyncManager(InstanceList* instances, QObject* parent)
    : QObject(parent), m_instances(instances)
{
    m_debounce.setSingleShot(true);
    m_debounce.setInterval(650);

    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, &ModSyncManager::onDirectoryChanged);
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, &ModSyncManager::onFileChanged);
    connect(&m_debounce, &QTimer::timeout, this, &ModSyncManager::processPendingSync);

    if (m_instances) {
        connect(m_instances, &InstanceList::instancesChanged, this, &ModSyncManager::rebuildWatchers);
    }
    rebuildWatchers();
}

bool ModSyncManager::linkInstances(BaseInstance* first, BaseInstance* second)
{
    if (!first || !second || first == second || first->id() == second->id()) {
        return false;
    }

    auto firstLinks = first->getLinkedInstances();
    auto secondLinks = second->getLinkedInstances();

    if (!firstLinks.contains(second->id())) {
        firstLinks.append(second->id());
        first->setLinkedInstances(firstLinks);
        first->saveNow();
    }
    if (!secondLinks.contains(first->id())) {
        secondLinks.append(first->id());
        second->setLinkedInstances(secondLinks);
        second->saveNow();
    }

    rebuildWatchers();

    // Merge additions from both sides once on link. Conflicts are left untouched.
    synchronizeComponent(first->id());
    return true;
}

bool ModSyncManager::unlinkInstances(BaseInstance* first, BaseInstance* second)
{
    if (!first || !second || first == second) {
        return false;
    }

    const bool removedFirst = first->removeLinkedInstanceId(second->id());
    const bool removedSecond = second->removeLinkedInstanceId(first->id());
    if (removedFirst) {
        first->saveNow();
    }
    if (removedSecond) {
        second->saveNow();
    }

    rebuildWatchers();
    return removedFirst || removedSecond;
}

void ModSyncManager::rebuildWatchers()
{
    const auto oldDirectories = m_watcher.directories();
    const auto oldFiles = m_watcher.files();
    if (!oldDirectories.isEmpty()) {
        m_watcher.removePaths(oldDirectories);
    }
    if (!oldFiles.isEmpty()) {
        m_watcher.removePaths(oldFiles);
    }
    m_pathToInstanceId.clear();
    m_filePathToInstanceId.clear();

    if (!m_instances) {
        return;
    }

    for (int i = 0; i < m_instances->count(); ++i) {
        BaseInstance* instance = m_instances->at(i);
        if (!instance) {
            continue;
        }

        const QDir modsDir(instance->modsRoot());
        const QString modsPath = modsDir.absolutePath();
        if (!modsDir.exists()) {
            continue;
        }

        if (m_watcher.addPath(modsPath)) {
            m_pathToInstanceId.insert(QDir::cleanPath(modsPath), instance->id());
        }

        // Watching the actual jar files helps us wait for the installer to finish
        // writing a file instead of reacting only to its initial directory entry.
        QDirIterator iterator(modsPath, QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks,
                              QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            const QString filePath = iterator.next();
            const QString relativePath = modsDir.relativeFilePath(filePath);
            if (isModFile(relativePath) && m_watcher.addPath(filePath)) {
                m_filePathToInstanceId.insert(QDir::cleanPath(QFileInfo(filePath).absoluteFilePath()), instance->id());
            }
        }
    }
}

void ModSyncManager::onDirectoryChanged(const QString& path)
{
    const auto key = QDir::cleanPath(QDir(path).absolutePath());
    const auto it = m_pathToInstanceId.constFind(key);
    if (it != m_pathToInstanceId.cend()) {
        scheduleSync(*it);
    }

    // Rebuild file watches so newly added mods are monitored while their contents finish downloading.
    rebuildWatchers();
}

void ModSyncManager::onFileChanged(const QString& path)
{
    const auto key = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    const auto it = m_filePathToInstanceId.constFind(key);
    if (it != m_filePathToInstanceId.cend()) {
        scheduleSync(*it);
    }

    // QFileSystemWatcher may drop a file watch after a write or atomic replacement.
    if (QFileInfo::exists(path) && !m_watcher.files().contains(path)) {
        m_watcher.addPath(path);
    }
}

void ModSyncManager::scheduleSync(const QString& instanceId)
{
    if (instanceId.isEmpty()) {
        return;
    }
    m_pendingInstanceIds.insert(instanceId);
    m_debounce.start();
}

void ModSyncManager::processPendingSync()
{
    const auto pending = m_pendingInstanceIds;
    m_pendingInstanceIds.clear();

    for (const auto& instanceId : pending) {
        synchronizeComponent(instanceId);
    }
}

QStringList ModSyncManager::linkedComponent(const QString& instanceId) const
{
    QStringList result;
    if (!m_instances || instanceId.isEmpty()) {
        return result;
    }

    QQueue<QString> queue;
    QSet<QString> visited;
    queue.enqueue(instanceId);

    while (!queue.isEmpty()) {
        const QString currentId = queue.dequeue();
        if (visited.contains(currentId)) {
            continue;
        }
        visited.insert(currentId);

        BaseInstance* current = m_instances->getInstanceById(currentId);
        if (!current) {
            continue;
        }

        result.append(currentId);
        for (const QString& linkedId : current->getLinkedInstances()) {
            if (!visited.contains(linkedId) && m_instances->getInstanceById(linkedId)) {
                queue.enqueue(linkedId);
            }
        }
    }

    return result;
}

bool ModSyncManager::isModFile(const QString& relativePath) const
{
    const QString lower = relativePath.toLower();
    return lower.endsWith(".jar") || lower.endsWith(".jar.disabled");
}

QByteArray ModSyncManager::sha256ForFile(const QString& path) const
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() <= 0) {
        return {};
    }

    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!file.atEnd()) {
        const QByteArray chunk = file.read(1024 * 1024);
        if (chunk.isEmpty() && file.error() != QFileDevice::NoError) {
            return {};
        }
        hash.addData(chunk);
    }
    return hash.result();
}

bool ModSyncManager::copyAtomically(const QString& sourcePath, const QString& targetPath, QString* error) const
{
    QFile input(sourcePath);
    if (!input.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = tr("Cannot read mod file: %1").arg(input.errorString());
        }
        return false;
    }

    const QFileInfo targetInfo(targetPath);
    if (!QDir().mkpath(targetInfo.absolutePath())) {
        if (error) {
            *error = tr("Cannot create the target mods directory.");
        }
        return false;
    }

    QSaveFile output(targetPath);
    output.setDirectWriteFallback(false);
    if (!output.open(QIODevice::WriteOnly)) {
        if (error) {
            *error = tr("Cannot write mod file: %1").arg(output.errorString());
        }
        return false;
    }

    while (!input.atEnd()) {
        const QByteArray chunk = input.read(1024 * 1024);
        if (chunk.isEmpty() && input.error() != QFileDevice::NoError) {
            output.cancelWriting();
            if (error) {
                *error = tr("The source mod changed or became unreadable during synchronization.");
            }
            return false;
        }
        if (output.write(chunk) != chunk.size()) {
            output.cancelWriting();
            if (error) {
                *error = tr("The target disk could not accept the complete mod file.");
            }
            return false;
        }
    }

    // Do not replace a file another installer may have created while the copy was running.
    if (QFileInfo::exists(targetPath)) {
        output.cancelWriting();
        return false;
    }

    if (!output.commit()) {
        if (error) {
            *error = tr("Could not finalize the synchronized mod: %1").arg(output.errorString());
        }
        return false;
    }
    return true;
}

void ModSyncManager::synchronizeComponent(const QString& changedInstanceId)
{
    if (!m_instances) {
        return;
    }

    const QStringList component = linkedComponent(changedInstanceId);
    if (component.size() < 2) {
        return;
    }

    // Every instance is a possible source. This makes links transitive without recursive
    // file notifications and ensures additions converge across the whole linked component.
    for (const QString& sourceId : component) {
        BaseInstance* source = m_instances->getInstanceById(sourceId);
        if (!source) {
            continue;
        }

        const QDir sourceDir(source->modsRoot());
        if (!sourceDir.exists()) {
            continue;
        }

        QDirIterator iterator(sourceDir.absolutePath(),
                              QDir::Files | QDir::NoDotAndDotDot | QDir::NoSymLinks,
                              QDirIterator::Subdirectories);
        while (iterator.hasNext()) {
            const QString sourcePath = iterator.next();
            const QFileInfo sourceInfo(sourcePath);
            const QString relativePath = QDir::cleanPath(sourceDir.relativeFilePath(sourcePath));

            if (sourceInfo.isSymLink() || !isModFile(relativePath)) {
                continue;
            }

            const QByteArray sourceHash = sha256ForFile(sourcePath);
            if (sourceHash.isEmpty()) {
                continue;
            }

            for (const QString& targetId : component) {
                if (targetId == sourceId) {
                    continue;
                }

                BaseInstance* target = m_instances->getInstanceById(targetId);
                if (!target) {
                    continue;
                }

                const QString targetPath = QDir(target->modsRoot()).filePath(relativePath);
                if (QFileInfo::exists(targetPath)) {
                    const QByteArray targetHash = sha256ForFile(targetPath);
                    if (!targetHash.isEmpty() && targetHash != sourceHash) {
                        emit syncConflict(sourceId, targetId, relativePath);
                        qCWarning(pinnecomnModSyncLog)
                            << "Sync conflict; leaving both files untouched:" << sourceId << targetId << relativePath;
                    }
                    continue;
                }

                QString error;
                if (copyAtomically(sourcePath, targetPath, &error)) {
                    emit fileSynchronized(sourceId, targetId, relativePath);
                    qCInfo(pinnecomnModSyncLog) << "Synchronized mod:" << relativePath << "from" << sourceId << "to"
                                                << targetId;
                } else if (!error.isEmpty()) {
                    emit syncError(error);
                    qCWarning(pinnecomnModSyncLog) << error;
                }
            }
        }
    }
}
