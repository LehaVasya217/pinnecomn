// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QObject>
#include <QByteArray>
#include <QStringList>
#include <QFileSystemWatcher>
#include <QHash>
#include <QSet>
#include <QTimer>

class BaseInstance;
class InstanceList;

/**
 * Keeps mod files in linked instances in sync.
 *
 * Synchronization is intentionally additive: new .jar and .jar.disabled files
 * are copied to linked instances, but files are never deleted or overwritten.
 * A same-name/different-content collision is reported instead of guessed.
 */
class ModSyncManager final : public QObject {
    Q_OBJECT

public:
    explicit ModSyncManager(InstanceList* instances, QObject* parent = nullptr);

    bool linkInstances(BaseInstance* first, BaseInstance* second);
    bool unlinkInstances(BaseInstance* first, BaseInstance* second);

signals:
    void fileSynchronized(const QString& sourceInstanceId, const QString& targetInstanceId, const QString& relativePath);
    void syncConflict(const QString& sourceInstanceId, const QString& targetInstanceId, const QString& relativePath);
    void syncError(const QString& message);

private slots:
    void onDirectoryChanged(const QString& path);
    void onFileChanged(const QString& path);
    void processPendingSync();

private:
    void rebuildWatchers();
    void scheduleSync(const QString& instanceId);
    QStringList linkedComponent(const QString& instanceId) const;
    void synchronizeComponent(const QString& changedInstanceId);
    bool isModFile(const QString& relativePath) const;
    QByteArray sha256ForFile(const QString& path) const;
    bool copyAtomically(const QString& sourcePath, const QString& targetPath, QString* error) const;

    InstanceList* m_instances = nullptr;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QHash<QString, QString> m_pathToInstanceId;
    QHash<QString, QString> m_filePathToInstanceId;
    QSet<QString> m_pendingInstanceIds;
};
