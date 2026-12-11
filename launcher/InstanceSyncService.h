// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QFileSystemWatcher>
#include <QHash>
#include <QSet>
#include <QObject>
#include <QStringList>
#include <QTimer>

class InstanceList;
class SettingsObject;

/**
 * Keeps mod JARs in explicitly linked instances in sync.
 *
 * Only newly added or changed JAR files are propagated. Existing files are
 * never silently overwritten: an update is applied only when the destination
 * still contains the previous version known to this service.
 */
class InstanceSyncService final : public QObject {
    Q_OBJECT

public:
    explicit InstanceSyncService(InstanceList* instances, SettingsObject* settings, QObject* parent = nullptr);

    QStringList instanceIds() const;
    QString instanceName(const QString& id) const;
    QList<QStringList> groups() const;

    bool linkInstances(const QString& firstId, const QString& secondId, QString* error = nullptr);
    void unlinkGroup(int index);

signals:
    void modSynchronized(const QString& sourceId, const QString& targetId, const QString& fileName);
    void syncConflict(const QString& sourceId, const QString& targetId, const QString& fileName,
                      const QString& reason);
    void syncError(const QString& instanceId, const QString& fileName, const QString& reason);

private slots:
    void onDirectoryChanged(const QString& path);
    void processPendingChanges();

private:
    void loadGroups();
    void saveGroups();
    void rebuildWatchers();
    QHash<QString, QByteArray> scanSnapshot(const QString& modsPath) const;
    QByteArray hashFile(const QString& path) const;
    bool copyVerifiedFile(const QString& sourcePath, const QString& destinationPath,
                          const QByteArray& expectedHash, QString* error) const;
    void propagateFile(const QString& sourceId, const QString& fileName,
                       const QByteArray& sourceHash, const QByteArray& previousSourceHash);
    QStringList membersFor(const QString& instanceId) const;

    InstanceList* m_instances = nullptr;
    SettingsObject* m_settings = nullptr;
    QFileSystemWatcher m_watcher;
    QTimer m_debounce;
    QHash<QString, QString> m_watchedDirectories;
    QHash<QString, QHash<QString, QByteArray>> m_snapshots;
    QSet<QString> m_pendingInstanceIds;
    QList<QStringList> m_groups;
};
