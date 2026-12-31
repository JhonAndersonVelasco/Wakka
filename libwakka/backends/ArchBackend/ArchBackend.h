/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#pragma once

#include "ArchResource.h"
#include <appstream/AppStreamConcurrentPool.h>
#include <QHash>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QThreadPool>
#include <resources/AbstractResourcesBackend.h>

class ArchSourcesBackend;
class ArchUpdater;
class OdrsReviewsBackend;
class QNetworkAccessManager;
class QProcess;

class ArchBackend : public AbstractResourcesBackend
{
    Q_OBJECT
public:
    explicit ArchBackend(QObject *parent = nullptr);
    ~ArchBackend() override;

    bool isValid() const override;
    ResultsStream *search(const AbstractResourcesBackend::Filters &search) override;
    AbstractReviewsBackend *reviewsBackend() const override;
    AbstractBackendUpdater *backendUpdater() const override;
    int updatesCount() const override;
    bool hasSecurityUpdates() const override;
    QString displayName() const override;
    bool hasApplications() const override
    {
        return true;
    }
    int fetchingUpdatesProgress() const override
    {
        return m_fetchingUpdatesProgress;
    }

    Transaction *installApplication(AbstractResource *app) override;
    Transaction *installApplication(AbstractResource *app, const AddonList &addons) override;
    Transaction *removeApplication(AbstractResource *app) override;
    Transaction *rollbackApplication(AbstractResource *app, const QString &version) override;
    void checkForUpdates() override;

    QList<ArchResource *> allResources() const
    {
        return m_resources.values();
    }

    void reloadDatabase();
    void refreshInstalledPackage(const QString &pkgName);
    void refreshUpdateCount();

Q_SIGNALS:
    void loaded();

private Q_SLOTS:
    void onDatabaseLoaded();
    void onCheckUpdatesFinished(int exitCode, QProcess::ExitStatus exitStatus);

private:
    struct LoadedDbData {
        QStringList repos;
        QHash<QString, ArchPackageInfo> packages;
        QString error;
    };

    static LoadedDbData loadAlpmSnapshot();
    static QStringList parsePacmanConfRepos(QString &dbPathOut);
    void mergeAppStreamComponents();
    void checkAurUpdates(const QStringList &foreignPkgs, bool hasRepoUpdates);
    void triggerBackgroundCacheSync(int repoUpdateCount);
    void queryAurSearch(const QString &term, const QPointer<ResultsStream> &stream, const AbstractResourcesBackend::Filters &filter);
    void setFetchingProgress(int progress);
    ArchResource *upsertResource(const ArchPackageInfo &info);

    QHash<QString, ArchResource *> m_resources; // key: pkgname (or pkgname::appstreamid if multiple apps)
    QHash<QString, ArchResource *> m_appstreamIndex;
    QStringList m_repos;
    QStringList m_foreignPackages;
    AppStream::ConcurrentPool m_appstreamPool;
    QThreadPool m_threadPool;
    ArchUpdater *m_updater = nullptr;
    ArchSourcesBackend *m_sources = nullptr;
    QSharedPointer<OdrsReviewsBackend> m_reviews;
    QNetworkAccessManager *m_nam = nullptr;
    QPointer<QProcess> m_checkUpdatesProc;
    QPointer<QProcess> m_cacheSyncProc;
    QFileSystemWatcher m_localDbWatcher;
    QTimer m_localDbReloadTimer;

    bool m_alpmLoaded = false;
    bool m_appstreamLoaded = false;
    bool m_aurEnabled = true;
    int m_fetchingUpdatesProgress = 100;
    int m_updatesCount = 0;
    int m_lastCacheSyncedCount = -1;
    bool m_hasSecurityUpdates = false;
    QString m_upgradeSignature;
};
