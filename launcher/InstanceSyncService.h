// SPDX-License-Identifier: GPL-3.0-only
#pragma once

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QStringList>

class InstanceList;
class SettingsObject;

/**
 * Mirrors only individual mod JARs after the launcher's mod download task
 * reports success. It deliberately does not watch instance folders or scan
 * existing mod lists, so linking two packs never copies either pack's contents.
 */
class InstanceSyncService final : public QObject {
    Q_OBJECT

public:
    explicit InstanceSyncService(InstanceList* instances, SettingsObject* settings, QObject* parent = nullptr);

    QStringList instanceIds() const;
    QString instanceName(const QString& id) const;
    QList<QStringList> groups() const;

    bool isEnabled() const { return m_enabled; }
    void setEnabled(bool enabled);
    bool hasLinkedInstance(const QString& instanceId) const;

    bool linkInstances(const QString& firstId, const QString& secondId, QString* error = nullptr);
    void unlinkGroup(int index);

    /**
     * Copies one successfully downloaded mod JAR to the other instances in
     * the source instance's group. The caller must only invoke this for a
     * download that began while synchronization was enabled.
     */
    bool synchronizeDownloadedMod(const QString& sourceId, const QString& fileName, QString* error = nullptr);

signals:
    void enabledChanged(bool enabled);
    void modSynchronized(const QString& sourceId, const QString& targetId, const QString& fileName);
    void syncConflict(const QString& sourceId, const QString& targetId, const QString& fileName,
                      const QString& reason);
    void syncError(const QString& instanceId, const QString& fileName, const QString& reason);

private:
    void loadGroups();
    void saveGroups();
    void loadSyncedHashes();
    void saveSyncedHashes();

    static QByteArray hashFile(const QString& path);
    static bool copyVerifiedFile(const QString& sourcePath, const QString& destinationPath,
                                 const QByteArray& expectedHash, QString* error);
    static QString syncedHashKey(const QString& targetId, const QString& fileName);
    QStringList membersFor(const QString& instanceId) const;

    InstanceList* m_instances = nullptr;
    SettingsObject* m_settings = nullptr;
    QList<QStringList> m_groups;
    QHash<QString, QByteArray> m_syncedHashes;
    bool m_enabled = false;
};
