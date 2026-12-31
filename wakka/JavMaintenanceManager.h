/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#pragma once

#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QVariantList>
#include <QVariantMap>

class JavMaintenanceManager : public QObject
{
    Q_OBJECT

    // Cleaner properties
    Q_PROPERTY(QVariantList cleanerItems READ cleanerItems NOTIFY cleanerItemsChanged)
    Q_PROPERTY(bool cleanerBusy READ cleanerBusy NOTIFY cleanerBusyChanged)
    Q_PROPERTY(qint64 cleanerUserBytes READ cleanerUserBytes NOTIFY cleanerItemsChanged)
    Q_PROPERTY(qint64 cleanerAdminBytes READ cleanerAdminBytes NOTIFY cleanerItemsChanged)
    Q_PROPERTY(qint64 cleanerTotalReclaimableBytes READ cleanerTotalReclaimableBytes NOTIFY cleanerItemsChanged)
    Q_PROPERTY(QString cleanerStatusText READ cleanerStatusText NOTIFY cleanerStatusTextChanged)

    // Malware properties
    Q_PROPERTY(bool malwareBusy READ malwareBusy NOTIFY malwareBusyChanged)
    Q_PROPERTY(int malwareProgress READ malwareProgress NOTIFY malwareProgressChanged)
    Q_PROPERTY(QString malwareStatusText READ malwareStatusText NOTIFY malwareStatusTextChanged)
    Q_PROPERTY(QString malwareDbStatus READ malwareDbStatus NOTIFY malwareDbStatusChanged)
    Q_PROPERTY(QVariantList malwareThreats READ malwareThreats NOTIFY malwareThreatsChanged)
    Q_PROPERTY(QVariantList quarantineItems READ quarantineItems NOTIFY quarantineItemsChanged)
    Q_PROPERTY(QString malwareLog READ malwareLog NOTIFY malwareLogChanged)

    // Scheduler properties
    Q_PROPERTY(QVariantMap scheduleConfig READ scheduleConfig NOTIFY scheduleConfigChanged)
    Q_PROPERTY(QVariantMap scheduleStatus READ scheduleStatus NOTIFY scheduleStatusChanged)
    Q_PROPERTY(QVariantList managedPacmanRepositories READ managedPacmanRepositories NOTIFY managedPacmanRepositoriesChanged)
    Q_PROPERTY(bool systemConfigBusy READ systemConfigBusy NOTIFY systemConfigBusyChanged)
    Q_PROPERTY(QString systemConfigStatus READ systemConfigStatus NOTIFY systemConfigStatusChanged)
    Q_PROPERTY(bool reflectorAvailable READ reflectorAvailable CONSTANT)

public:
    explicit JavMaintenanceManager(QObject *parent = nullptr);
    ~JavMaintenanceManager() override;

    QVariantList cleanerItems() const
    {
        return m_cleanerItems;
    }
    bool cleanerBusy() const
    {
        return m_cleanerBusy;
    }
    qint64 cleanerUserBytes() const
    {
        return m_cleanerUserBytes;
    }
    qint64 cleanerAdminBytes() const
    {
        return m_cleanerAdminBytes;
    }
    qint64 cleanerTotalReclaimableBytes() const
    {
        return m_cleanerUserBytes + m_cleanerAdminBytes;
    }
    QString cleanerStatusText() const
    {
        return m_cleanerStatusText;
    }

    bool malwareBusy() const
    {
        return m_malwareBusy;
    }
    int malwareProgress() const
    {
        return m_malwareProgress;
    }
    QString malwareStatusText() const
    {
        return m_malwareStatusText;
    }
    QString malwareDbStatus() const
    {
        return m_malwareDbStatus;
    }
    QVariantList malwareThreats() const
    {
        return m_malwareThreats;
    }
    QVariantList quarantineItems() const
    {
        return m_quarantineItems;
    }
    QString malwareLog() const
    {
        return m_malwareLog;
    }

    QVariantMap scheduleConfig() const
    {
        return m_scheduleConfig;
    }
    QVariantMap scheduleStatus() const
    {
        return m_scheduleStatus;
    }
    QVariantList managedPacmanRepositories() const { return m_managedPacmanRepositories; }
    bool systemConfigBusy() const { return m_systemConfigBusy; }
    QString systemConfigStatus() const { return m_systemConfigStatus; }
    bool reflectorAvailable() const;

    Q_INVOKABLE void setCleanerItemEnabled(const QString &id, bool enabled);
    Q_INVOKABLE void analyzeCleanup(int previousVersionsToKeep = 1);
    Q_INVOKABLE void runCleanup(int previousVersionsToKeep = 1);
    Q_INVOKABLE QString formatBytes(qint64 bytes) const;

    Q_INVOKABLE void refreshMalwareDbStatus();
    Q_INVOKABLE void updateMalwareDatabase();
    Q_INVOKABLE void startMalwareScan(const QString &mode, const QString &customPath = {});
    Q_INVOKABLE void cancelMalwareScan();
    Q_INVOKABLE void quarantineThreat(int index);
    Q_INVOKABLE void deleteThreatFile(int index);
    Q_INVOKABLE void refreshQuarantine();
    Q_INVOKABLE void restoreQuarantineItem(const QString &id);
    Q_INVOKABLE void deleteQuarantineItem(const QString &id);

    Q_INVOKABLE void updateSchedule(const QString &task, bool enabled, const QString &frequency, const QVariantMap &extra = {});
    Q_INVOKABLE void runScheduledTaskNow(const QString &task);
    Q_INVOKABLE void syncCacheBackgroundNow();
    Q_INVOKABLE void refreshScheduleStatus();
    Q_INVOKABLE void refreshPacmanRepositories();
    Q_INVOKABLE void addPacmanRepository(const QString &name, const QString &sourceType, const QString &sourceValue);
    Q_INVOKABLE void removePacmanRepository(const QString &name);
    Q_INVOKABLE void runReflector(int latest, const QString &country, const QString &sort);

Q_SIGNALS:
    void cleanerItemsChanged();
    void cleanerBusyChanged();
    void cleanerStatusTextChanged();

    void malwareBusyChanged();
    void malwareProgressChanged();
    void malwareStatusTextChanged();
    void malwareDbStatusChanged();
    void malwareThreatsChanged();
    void quarantineItemsChanged();
    void malwareLogChanged();

    void scheduleConfigChanged();
    void scheduleStatusChanged();
    void managedPacmanRepositoriesChanged();
    void systemConfigBusyChanged();
    void systemConfigStatusChanged();

    void operationCompleted(const QString &title, const QString &message);
    void operationError(const QString &title, const QString &message);
    void updatesCacheSynced(int updateCount, bool downloadedToCache);

private:
    void initCleanerCatalog();
    void recalculateCleanerTotals();
    void runHeuristicScan(const QString &mode);
    void runClamScan(const QStringList &paths);
    void loadSchedules();
    void saveSchedulesAndApplySystemd();
    void writeSystemdUnit(const QString &task, bool enabled, const QString &frequency);
    static QString systemdOnCalendarFor(const QString &frequency);
    static QStringList resolveHelperCommand(bool backgroundMode);
    void startSystemConfigCommand(const QStringList &helperArgs, const QString &successMessage);

    QVariantList m_cleanerItems;
    bool m_cleanerBusy = false;
    qint64 m_cleanerUserBytes = 0;
    qint64 m_cleanerAdminBytes = 0;
    QString m_cleanerStatusText;

    bool m_malwareBusy = false;
    int m_malwareProgress = 0;
    QString m_malwareStatusText;
    QString m_malwareDbStatus;
    QVariantList m_malwareThreats;
    QVariantList m_quarantineItems;
    QString m_malwareLog;
    QString m_malwareLineBuffer;
    QPointer<QProcess> m_malwareProc;
    int m_scannedFilesCount = 0;

    QVariantMap m_scheduleConfig;
    QVariantMap m_scheduleStatus;
    QVariantList m_managedPacmanRepositories;
    QPointer<QProcess> m_systemConfigProc;
    QString m_systemConfigOutput;
    QString m_systemConfigStatus;
    bool m_systemConfigBusy = false;
};
