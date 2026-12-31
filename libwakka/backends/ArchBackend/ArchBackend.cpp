/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#include "ArchBackend.h"
#include "ArchResource.h"
#include "ArchSourcesBackend.h"
#include "ArchTransaction.h"
#include "ArchUpdater.h"
#include "libwakka_backend_arch_debug.h"

#include <AppStreamQt/pool.h>
#include <appstream/AppStreamUtils.h>
#include <Category/Category.h>
#include <KLocalizedString>
#include <appstream/OdrsReviewsBackend.h>
#include <QFile>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QTextStream>
#include <QTimer>
#include <QUrlQuery>
#include <QtConcurrentRun>
#include <alpm.h>
#include <algorithm>
#include <resources/ResourcesModel.h>
#include <resources/SourcesModel.h>

using namespace Qt::StringLiterals;

WAKKA_BACKEND_PLUGIN(ArchBackend)

namespace
{
QStringList alpmListToStringList(alpm_list_t *list)
{
    QStringList ret;
    for (alpm_list_t *i = list; i; i = alpm_list_next(i)) {
        if (i->data) {
            ret.append(QString::fromUtf8(static_cast<const char *>(i->data)));
        }
    }
    return ret;
}

QStringList alpmDepListToStringList(alpm_list_t *list)
{
    QStringList ret;
    for (alpm_list_t *i = list; i; i = alpm_list_next(i)) {
        auto *dep = static_cast<alpm_depend_t *>(i->data);
        if (dep && dep->name) {
            QString item = QString::fromUtf8(dep->name);
            if (dep->desc) {
                item += QStringLiteral(": ") + QString::fromUtf8(dep->desc);
            }
            ret.append(item);
        }
    }
    return ret;
}

ArchPackageInfo packageFromAlpm(alpm_pkg_t *pkg, const QString &repoName, bool installed)
{
    ArchPackageInfo info;
    info.packageName = QString::fromUtf8(alpm_pkg_get_name(pkg));
    info.repoName = repoName;
    const QString ver = QString::fromUtf8(alpm_pkg_get_version(pkg));
    if (installed) {
        info.installedVersion = ver;
        info.isInstalled = true;
    } else {
        info.availableVersion = ver;
    }
    if (const char *desc = alpm_pkg_get_desc(pkg)) {
        info.description = QString::fromUtf8(desc);
    }
    if (const char *url = alpm_pkg_get_url(pkg)) {
        info.url = QString::fromUtf8(url);
    }
    if (const char *packager = alpm_pkg_get_packager(pkg)) {
        info.packager = QString::fromUtf8(packager);
    }
    info.licenses = alpmListToStringList(alpm_pkg_get_licenses(pkg));
    info.groups = alpmListToStringList(alpm_pkg_get_groups(pkg));
    info.depends = alpmDepListToStringList(alpm_pkg_get_depends(pkg));
    info.optdepends = alpmDepListToStringList(alpm_pkg_get_optdepends(pkg));
    info.downloadSize = static_cast<quint64>(qMax<off_t>(0, alpm_pkg_get_size(pkg)));
    info.installedSize = static_cast<quint64>(qMax<off_t>(0, alpm_pkg_get_isize(pkg)));
    const alpm_time_t bt = alpm_pkg_get_builddate(pkg);
    if (bt > 0) {
        info.buildDate = QDateTime::fromSecsSinceEpoch(bt).date();
    }
    return info;
}
} // namespace

ArchBackend::ArchBackend(QObject *parent)
    : AbstractResourcesBackend(parent)
    , m_updater(new ArchUpdater(this))
    , m_sources(new ArchSourcesBackend(this))
    , m_reviews(OdrsReviewsBackend::global())
    , m_nam(new QNetworkAccessManager(this))
{
    m_threadPool.setMaxThreadCount(2);

    // Pacman and AUR helpers can modify the local package database while Wakka
    // is open. Watch the database directory so installed resources stay current.
    m_localDbReloadTimer.setSingleShot(true);
    m_localDbReloadTimer.setInterval(500);
    connect(&m_localDbWatcher, &QFileSystemWatcher::directoryChanged, this, [this] {
        if (!m_localDbReloadTimer.isActive()) {
            m_localDbReloadTimer.start();
        }
    });
    connect(&m_localDbReloadTimer, &QTimer::timeout, this, &ArchBackend::reloadDatabase);
    m_localDbWatcher.addPath(QStringLiteral("/var/lib/pacman/local"));

    auto *pool = new AppStream::Pool;
    m_appstreamPool.reset(pool, &m_threadPool);
    connect(&m_appstreamPool, &AppStream::ConcurrentPool::loadFinished, this, [this](bool ok) {
        Q_UNUSED(ok);
        if (m_alpmLoaded) {
            mergeAppStreamComponents();
        } else {
            m_appstreamLoaded = true;
        }
    });
    m_appstreamPool.loadAsync();

    SourcesModel::global()->addSourcesBackend(m_sources);
    connect(m_reviews.data(), &OdrsReviewsBackend::ratingsReady, this, &AbstractResourcesBackend::emitRatingsReady);

    reloadDatabase();
}

ArchBackend::~ArchBackend() = default;

bool ArchBackend::isValid() const
{
    return QFile::exists(QStringLiteral("/etc/pacman.conf"));
}

QString ArchBackend::displayName() const
{
    return i18n("Arch Linux & AUR");
}

AbstractReviewsBackend *ArchBackend::reviewsBackend() const
{
    return m_reviews.data();
}

AbstractBackendUpdater *ArchBackend::backendUpdater() const
{
    return m_updater;
}

int ArchBackend::updatesCount() const
{
    return m_updatesCount;
}

bool ArchBackend::hasSecurityUpdates() const
{
    return m_hasSecurityUpdates;
}

QStringList ArchBackend::parsePacmanConfRepos(QString &dbPathOut)
{
    dbPathOut = QStringLiteral("/var/lib/pacman");
    QStringList repos;
    QFile file(QStringLiteral("/etc/pacman.conf"));
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return {QStringLiteral("core"), QStringLiteral("extra"), QStringLiteral("multilib")};
    }

    QTextStream in(&file);
    static const QRegularExpression sectionRe(QStringLiteral(R"(^\s*\[([^\]]+)\]\s*$)"));
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        if (line.startsWith(u"DBPath"_s)) {
            const QString val = line.section(QLatin1Char('='), 1).trimmed();
            if (!val.isEmpty()) {
                dbPathOut = val;
            }
            continue;
        }
        const auto m = sectionRe.match(line);
        if (m.hasMatch()) {
            const QString sec = m.captured(1).trimmed();
            if (sec != u"options"_s && !repos.contains(sec)) {
                repos.append(sec);
            }
        }
    }
    return repos;
}

ArchBackend::LoadedDbData ArchBackend::loadAlpmSnapshot()
{
    LoadedDbData data;
    QString dbPath;
    data.repos = parsePacmanConfRepos(dbPath);

    alpm_errno_t err = ALPM_ERR_OK;
    alpm_handle_t *handle = alpm_initialize("/", dbPath.toUtf8().constData(), &err);
    if (!handle) {
        data.error = QString::fromUtf8(alpm_strerror(err));
        return data;
    }

    // Register sync DBs
    for (const QString &repo : std::as_const(data.repos)) {
        alpm_register_syncdb(handle, repo.toUtf8().constData(), ALPM_SIG_USE_DEFAULT);
    }

    alpm_db_t *localDb = alpm_get_localdb(handle);
    alpm_list_t *syncDbs = alpm_get_syncdbs(handle);

    // Load sync DB packages first
    for (alpm_list_t *dbNode = syncDbs; dbNode; dbNode = alpm_list_next(dbNode)) {
        auto *syncDb = static_cast<alpm_db_t *>(dbNode->data);
        const QString repoName = QString::fromUtf8(alpm_db_get_name(syncDb));
        alpm_list_t *pkgCache = alpm_db_get_pkgcache(syncDb);
        for (alpm_list_t *p = pkgCache; p; p = alpm_list_next(p)) {
            auto *pkg = static_cast<alpm_pkg_t *>(p->data);
            ArchPackageInfo info = packageFromAlpm(pkg, repoName, false);
            if (!data.packages.contains(info.packageName)) {
                data.packages.insert(info.packageName, info);
            }
        }
    }

    // Merge installed packages from local DB
    if (localDb) {
        alpm_list_t *localPkgs = alpm_db_get_pkgcache(localDb);
        for (alpm_list_t *p = localPkgs; p; p = alpm_list_next(p)) {
            auto *pkg = static_cast<alpm_pkg_t *>(p->data);
            const QString name = QString::fromUtf8(alpm_pkg_get_name(pkg));
            const QString localVer = QString::fromUtf8(alpm_pkg_get_version(pkg));
            auto it = data.packages.find(name);
            if (it != data.packages.end()) {
                it->isInstalled = true;
                it->installedVersion = localVer;
                if (alpm_pkg_t *upgradePkg = alpm_sync_get_new_version(pkg, syncDbs)) {
                    it->availableVersion = QString::fromUtf8(alpm_pkg_get_version(upgradePkg));
                } else {
                    // Installed version is up to date (or newer than the sync DB):
                    // keep availableVersion == installedVersion so the resource is
                    // not reported as upgradeable.
                    it->availableVersion = localVer;
                }
            } else {
                // Foreign / AUR / local package
                ArchPackageInfo info = packageFromAlpm(pkg, QStringLiteral("AUR"), true);
                info.isForeign = true;
                info.isAur = true;
                info.availableVersion = localVer;
                data.packages.insert(name, info);
            }
        }
    }

    alpm_release(handle);
    return data;
}

void ArchBackend::reloadDatabase()
{
    auto *watcher = new QFutureWatcher<LoadedDbData>(this);
    connect(watcher, &QFutureWatcher<LoadedDbData>::finished, this, [this, watcher]() {
        const LoadedDbData data = watcher->result();
        watcher->deleteLater();

        if (!data.error.isEmpty()) {
            qCWarning(LIBWAKKA_BACKEND_ARCH_LOG) << "ALPM initialization error:" << data.error;
        }

        m_repos = data.repos;
        m_sources->setRepositories(m_repos, m_aurEnabled);
        m_foreignPackages.clear();

        // Foreign packages disappear entirely from the local ALPM snapshot
        // when removed outside Wakka. Keep their cached resource searchable,
        // but clear its installed state.
        for (ArchResource *resource : std::as_const(m_resources)) {
            if (resource->isInstalled() && !data.packages.contains(resource->packageName())) {
                resource->setInstalledState(false, QString());
            }
        }

        for (auto it = data.packages.cbegin(); it != data.packages.cend(); ++it) {
            upsertResource(it.value());
            if (it.value().isForeign) {
                m_foreignPackages.append(it.key());
            }
        }

        m_alpmLoaded = true;
        onDatabaseLoaded();
    });
    watcher->setFuture(QtConcurrent::run(&m_threadPool, &ArchBackend::loadAlpmSnapshot));
}

ArchResource *ArchBackend::upsertResource(const ArchPackageInfo &info)
{
    auto it = m_resources.find(info.packageName);
    if (it != m_resources.end()) {
        it.value()->updatePackageInfo(info);
        return it.value();
    }
    auto *res = new ArchResource(info, this);
    m_resources.insert(info.packageName, res);
    return res;
}

void ArchBackend::onDatabaseLoaded()
{
    if (m_appstreamLoaded) {
        m_appstreamLoaded = false;
        mergeAppStreamComponents();
    } else {
        m_appstreamLoaded = true;
    }
    if (m_updater && m_updater->isProgressing()) {
        // Do not refresh the count or start a check while an update transaction
        // is running; finishAll() triggers a fresh reload once it is done.
        Q_EMIT contentsChanged();
        return;
    }
    // Start the update check first so fetching progress drops below 100 before
    // the count changes; observers defer notifications until it reaches 100.
    checkForUpdates();
    if (m_updater) {
        m_updater->refreshUpgradeableList();
    }
    refreshUpdateCount();
    Q_EMIT contentsChanged();
}

void ArchBackend::mergeAppStreamComponents()
{
    if (!m_appstreamPool.get()) {
        m_appstreamLoaded = true;
        Q_EMIT loaded();
        Q_EMIT contentsChanged();
        return;
    }
    auto future = m_appstreamPool.components();
    future.then(this, [this](const AppStream::ComponentBox &box) {
        for (const AppStream::Component &comp : box) {
            const auto kind = comp.kind();
            if (kind != AppStream::Component::KindDesktopApp && kind != AppStream::Component::KindConsoleApp
                && kind != AppStream::Component::KindAddon) {
                continue;
            }
            const QStringList pkgNames = comp.packageNames();
            if (pkgNames.isEmpty()) {
                continue;
            }
            const QString pkgName = pkgNames.constFirst();
            if (auto *res = m_resources.value(pkgName)) {
                if (!res->hasAppStream() || kind == AppStream::Component::KindDesktopApp) {
                    res->setAppStreamComponent(comp);
                }
                const QString cid = comp.id();
                m_appstreamIndex.insert(cid, res);
                m_appstreamIndex.insert(cid.toLower(), res);
                if (cid.endsWith(u".desktop"_s, Qt::CaseInsensitive)) {
                    const QString stripped = cid.left(cid.size() - 8);
                    m_appstreamIndex.insert(stripped, res);
                    m_appstreamIndex.insert(stripped.toLower(), res);
                }
            }
        }
        m_appstreamLoaded = true;
        Q_EMIT loaded();
        Q_EMIT contentsChanged();
    });
}

void ArchBackend::refreshInstalledPackage(const QString &pkgName)
{
    QString dbPath;
    parsePacmanConfRepos(dbPath);
    alpm_errno_t err = ALPM_ERR_OK;
    alpm_handle_t *handle = alpm_initialize("/", dbPath.toUtf8().constData(), &err);
    if (!handle) {
        return;
    }
    alpm_db_t *localDb = alpm_get_localdb(handle);
    alpm_pkg_t *pkg = localDb ? alpm_db_get_pkg(localDb, pkgName.toUtf8().constData()) : nullptr;
    if (auto *res = m_resources.value(pkgName)) {
        if (pkg) {
            res->setInstalledState(true, QString::fromUtf8(alpm_pkg_get_version(pkg)));
        } else {
            res->setInstalledState(false, QString());
        }
    }
    alpm_release(handle);
    m_updater->refreshUpgradeableList();
    refreshUpdateCount();
}

void ArchBackend::refreshUpdateCount()
{
    int upCount = 0;
    bool hasSecurityUpdates = false;
    QStringList upgradable;
    static const QStringList secNames = {QStringLiteral("linux"), QStringLiteral("openssl"), QStringLiteral("glibc"), QStringLiteral("sudo"), QStringLiteral("systemd")};
    for (ArchResource *r : std::as_const(m_resources)) {
        if (r->state() == AbstractResource::Upgradeable) {
            ++upCount;
            upgradable.append(r->packageName() + QLatin1Char('@') + r->availableVersion());
            hasSecurityUpdates |= secNames.contains(r->packageName());
        }
    }
    upgradable.sort();
    const QString signature = upgradable.join(QLatin1Char('\n'));
    const bool changed = m_updatesCount != upCount || m_hasSecurityUpdates != hasSecurityUpdates || m_upgradeSignature != signature;
    m_updatesCount = upCount;
    m_hasSecurityUpdates = hasSecurityUpdates;
    m_upgradeSignature = signature;
    if (changed) {
        Q_EMIT updatesCountChanged();
    }
}

void ArchBackend::setFetchingProgress(int progress)
{
    if (m_fetchingUpdatesProgress != progress) {
        m_fetchingUpdatesProgress = progress;
        m_updater->setFetchingUpdates(progress < 100);
        Q_EMIT fetchingUpdatesProgressChanged();
    }
}

void ArchBackend::checkForUpdates()
{
    if (m_checkUpdatesProc && m_checkUpdatesProc->state() != QProcess::NotRunning) {
        return;
    }
    if (m_updater && m_updater->isProgressing()) {
        // Do not run a check while an update transaction is modifying the
        // system; the database reload after it finishes will trigger a check.
        return;
    }
    setFetchingProgress(20);
    m_checkUpdatesProc = new QProcess(this);
    const QPointer<QProcess> process = m_checkUpdatesProc;
    connect(m_checkUpdatesProc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        if (m_checkUpdatesProc) {
            m_checkUpdatesProc->deleteLater();
            m_checkUpdatesProc = nullptr;
        }
        setFetchingProgress(70);
        checkAurUpdates(m_foreignPackages, false);
    });
    connect(m_checkUpdatesProc, &QProcess::finished, this, &ArchBackend::onCheckUpdatesFinished);
    m_checkUpdatesProc->start(QStringLiteral("/usr/bin/checkupdates"), {QStringLiteral("--nocolor")});
    QTimer::singleShot(60000, this, [this, process] {
        if (process && process == m_checkUpdatesProc && process->state() != QProcess::NotRunning) {
            qCWarning(LIBWAKKA_BACKEND_ARCH_LOG) << "checkupdates timed out; continuing with available update data";
            process->kill();
        }
    });
}

void ArchBackend::onCheckUpdatesFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    const QString stdoutText = m_checkUpdatesProc ? QString::fromUtf8(m_checkUpdatesProc->readAllStandardOutput()) : QString();
    if (m_checkUpdatesProc) {
        m_checkUpdatesProc->deleteLater();
        m_checkUpdatesProc = nullptr;
    }

    int repoUpdateCount = 0;
    // checkupdates returns 0 if updates exist, 2 if no updates
    if (exitStatus == QProcess::NormalExit && (exitCode == 0 || exitCode == 2)) {
        static const QRegularExpression lineRe(QStringLiteral(R"(^(\S+)\s+(\S+)\s+->\s+(\S+)$)"));
        QSet<QString> updatedPkgs;
        for (const QString &line : stdoutText.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            const auto m = lineRe.match(line.trimmed());
            if (m.hasMatch()) {
                const QString pkg = m.captured(1);
                const QString newVer = m.captured(3);
                updatedPkgs.insert(pkg);
                if (auto *res = m_resources.value(pkg)) {
                    res->setUpgradeAvailable(newVer);
                }
            }
        }
        repoUpdateCount = updatedPkgs.size();
        // Clear stale repo upgrades not in checkupdates output
        for (ArchResource *res : std::as_const(m_resources)) {
            if (!res->isAur() && res->state() == AbstractResource::Upgradeable && !updatedPkgs.contains(res->packageName())) {
                res->setUpgradeAvailable(res->installedVersion());
            }
        }
    }

    if (repoUpdateCount > 0) {
        triggerBackgroundCacheSync(repoUpdateCount);
    }

    setFetchingProgress(70);
    checkAurUpdates(m_foreignPackages, repoUpdateCount > 0);
}

void ArchBackend::triggerBackgroundCacheSync(int repoUpdateCount)
{
    if (repoUpdateCount <= 0 || repoUpdateCount == m_lastCacheSyncedCount) {
        return;
    }
    if (!QFile::exists(QStringLiteral("/usr/lib/wakka/wakka-helper-bg"))) {
        return;
    }
    if (m_cacheSyncProc && m_cacheSyncProc->state() != QProcess::NotRunning) {
        return;
    }
    m_lastCacheSyncedCount = repoUpdateCount;
    m_cacheSyncProc = new QProcess(this);
    connect(m_cacheSyncProc, &QProcess::finished, this, [this](int, QProcess::ExitStatus) {
        if (m_cacheSyncProc) {
            m_cacheSyncProc->deleteLater();
            m_cacheSyncProc = nullptr;
        }
    });
    m_cacheSyncProc->start(QStringLiteral("/usr/bin/pkexec"),
                           {QStringLiteral("/usr/lib/wakka/wakka-helper-bg"), QStringLiteral("sync-cache")});
}

void ArchBackend::checkAurUpdates(const QStringList &foreignPkgs, bool /*hasRepoUpdates*/)
{
    auto finalizeUpdates = [this]() {
        if (m_updater && !m_updater->isProgressing()) {
            m_updater->refreshUpgradeableList();
        }
        // Update the count before reporting progress 100 so observers (tray,
        // notification, UpdateModel) see the final count when fetching ends.
        refreshUpdateCount();
        setFetchingProgress(100);
    };

    if (!m_aurEnabled || foreignPkgs.isEmpty()) {
        finalizeUpdates();
        return;
    }

    QUrl url(QStringLiteral("https://aur.archlinux.org/rpc/v5/info"));
    QUrlQuery query;
    const int limit = qMin(foreignPkgs.size(), 150);
    for (int i = 0; i < limit; ++i) {
        query.addQueryItem(QStringLiteral("arg[]"), foreignPkgs.at(i));
    }
    url.setQuery(query);

    QNetworkRequest req(url);
    req.setTransferTimeout(8000);
    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, finalizeUpdates]() {
        reply->deleteLater();
        if (reply->error() == QNetworkReply::NoError) {
            const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
            const QJsonArray results = doc.object().value(u"results"_s).toArray();
            QSet<QString> aurUpgradable;
            for (const QJsonValue &val : results) {
                const QJsonObject obj = val.toObject();
                const QString name = obj.value(u"Name"_s).toString();
                const QString ver = obj.value(u"Version"_s).toString();
                if (auto *res = m_resources.value(name)) {
                    if (alpm_pkg_vercmp(ver.toUtf8().constData(), res->installedVersion().toUtf8().constData()) > 0) {
                        res->setUpgradeAvailable(ver);
                        aurUpgradable.insert(name);
                    }
                }
            }
            // Clear stale AUR upgrades that are no longer offered by the AUR.
            for (ArchResource *res : std::as_const(m_resources)) {
                if (res->isAur() && res->state() == AbstractResource::Upgradeable && !aurUpgradable.contains(res->packageName())) {
                    res->setUpgradeAvailable(res->installedVersion());
                }
            }
        }
        finalizeUpdates();
    });
}

ResultsStream *ArchBackend::search(const AbstractResourcesBackend::Filters &filter)
{
    auto *stream = new ResultsStream(QStringLiteral("ArchStream"));

    auto runSearch = [this, filter, stream]() {
        QVector<StreamResult> found;
        const QString searchTerm = filter.search.trimmed();

        // Direct URL lookup
        if (!filter.resourceUrl.isEmpty()) {
            const QString scheme = filter.resourceUrl.scheme();
            if (scheme == u"appstream"_s) {
                const QString id = filter.resourceUrl.host().isEmpty() ? filter.resourceUrl.path().remove(0, 1) : filter.resourceUrl.host();
                const QString idLower = id.toLower();
                if (auto *res = m_appstreamIndex.value(id)) {
                    found.append(StreamResult(res, 100));
                } else if (auto *res2 = m_appstreamIndex.value(id + u".desktop"_s)) {
                    found.append(StreamResult(res2, 100));
                } else if (auto *res3 = m_appstreamIndex.value(idLower)) {
                    found.append(StreamResult(res3, 100));
                } else if (auto *res4 = m_resources.value(idLower)) {
                    found.append(StreamResult(res4, 90));
                }
            } else if (scheme == u"arch"_s || scheme == u"aur"_s) {
                const QString pkg = filter.resourceUrl.host().isEmpty() ? filter.resourceUrl.path().remove(0, 1) : filter.resourceUrl.host();
                if (auto *res = m_resources.value(pkg)) {
                    found.append(StreamResult(res, 100));
                }
            }
            stream->resourcesFound(found);
            stream->finish();
            return;
        }

        const bool searchingText = !searchTerm.isEmpty();
        const int maxResults = searchingText ? 300 : 1500;

        for (ArchResource *res : std::as_const(m_resources)) {
            if (!filter.shouldFilter(res)) {
                continue;
            }
            // In browsing/category views without search text, prioritize real AppStream apps or installed/upgradeable packages
            if (!searchingText && filter.state == AbstractResource::Broken && !res->hasAppStream() && !res->isInstalled() && !res->isAur()) {
                continue;
            }
            uint score = 10;
            if (searchingText) {
                const QString pkg = res->packageName();
                const QString disp = res->name();
                const QString desc = res->comment();
                const QString appId = res->appstreamId();
                if (pkg.compare(searchTerm, Qt::CaseInsensitive) == 0 || disp.compare(searchTerm, Qt::CaseInsensitive) == 0) {
                    score = 100;
                } else if (pkg.startsWith(searchTerm, Qt::CaseInsensitive) || disp.startsWith(searchTerm, Qt::CaseInsensitive)) {
                    score = 70;
                } else if (pkg.contains(searchTerm, Qt::CaseInsensitive) || disp.contains(searchTerm, Qt::CaseInsensitive)) {
                    score = res->hasAppStream() ? 55 : 45;
                } else if (desc.contains(searchTerm, Qt::CaseInsensitive)
                           || (!appId.isEmpty() && appId.contains(searchTerm, Qt::CaseInsensitive))) {
                    score = res->hasAppStream() ? 30 : 20;
                } else {
                    const QStringList tokens = searchTerm.split(QLatin1Char(' '), Qt::SkipEmptyParts);
                    const bool allMatch = tokens.size() > 1
                        && std::all_of(tokens.cbegin(), tokens.cend(), [&](const QString &tok) {
                               return pkg.contains(tok, Qt::CaseInsensitive) || disp.contains(tok, Qt::CaseInsensitive)
                                   || desc.contains(tok, Qt::CaseInsensitive)
                                   || (!appId.isEmpty() && appId.contains(tok, Qt::CaseInsensitive));
                           });
                    if (!allMatch) {
                        continue;
                    }
                    score = res->hasAppStream() ? 25 : 15;
                }
            }
            found.append(StreamResult(res, score));
            if (!searchingText && found.size() >= maxResults) {
                break;
            }
        }

        if (searchingText && found.size() > maxResults) {
            std::sort(found.begin(), found.end(), [](const StreamResult &a, const StreamResult &b) {
                return a.sortScore > b.sortScore;
            });
            found.resize(maxResults);
        }

        if (!found.isEmpty()) {
            Q_EMIT stream->resourcesFound(found);
        }

        const bool shouldQueryAur = m_aurEnabled && searchingText && searchTerm.length() >= 2
            && filter.state != AbstractResource::Installed && filter.state != AbstractResource::Upgradeable
            && (filter.origin.isEmpty() || filter.origin == u"AUR"_s);

        if (shouldQueryAur) {
            queryAurSearch(searchTerm, stream, filter);
        } else {
            stream->finish();
        }
    };

    if (!m_alpmLoaded || !m_appstreamLoaded) {
        connect(this, &ArchBackend::loaded, stream, runSearch, Qt::SingleShotConnection);
    } else {
        QTimer::singleShot(0, stream, runSearch);
    }

    return stream;
}

void ArchBackend::queryAurSearch(const QString &term, const QPointer<ResultsStream> &stream, const AbstractResourcesBackend::Filters &filter)
{
    QUrl url(QStringLiteral("https://aur.archlinux.org/rpc/v5/search/") + QString::fromLatin1(QUrl::toPercentEncoding(term)));
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("by"), QStringLiteral("name-desc"));
    url.setQuery(query);

    QNetworkRequest req(url);
    req.setTransferTimeout(6000);
    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, stream, filter]() {
        reply->deleteLater();
        if (!stream) {
            return;
        }
        if (reply->error() == QNetworkReply::NoError) {
            const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
            const QJsonArray results = doc.object().value(u"results"_s).toArray();
            QVector<StreamResult> aurFound;
            const int limit = qMin(results.size(), 60);
            for (int i = 0; i < limit; ++i) {
                const QJsonObject obj = results.at(i).toObject();
                const QString pkgName = obj.value(u"Name"_s).toString();
                if (pkgName.isEmpty()) {
                    continue;
                }
                ArchPackageInfo info;
                info.packageName = pkgName;
                info.repoName = QStringLiteral("AUR");
                info.availableVersion = obj.value(u"Version"_s).toString();
                info.description = obj.value(u"Description"_s).toString();
                info.url = obj.value(u"URL"_s).toString();
                info.packager = obj.value(u"Maintainer"_s).toString();
                info.isAur = true;
                info.aurVotes = obj.value(u"NumVotes"_s).toInt();
                info.aurPopularity = obj.value(u"Popularity"_s).toDouble();

                if (auto *existing = m_resources.value(pkgName)) {
                    if (existing->isInstalled()) {
                        info.isInstalled = true;
                        info.installedVersion = existing->installedVersion();
                    }
                    existing->updatePackageInfo(info);
                    if (filter.shouldFilter(existing)) {
                        aurFound.append(StreamResult(existing, 35));
                    }
                } else {
                    auto *res = upsertResource(info);
                    if (filter.shouldFilter(res)) {
                        aurFound.append(StreamResult(res, 35));
                    }
                }
            }
            if (!aurFound.isEmpty()) {
                Q_EMIT stream->resourcesFound(aurFound);
            }
        }
        stream->finish();
    });
}

Transaction *ArchBackend::installApplication(AbstractResource *app)
{
    return installApplication(app, AddonList{});
}

Transaction *ArchBackend::installApplication(AbstractResource *app, const AddonList &addons)
{
    auto *archRes = qobject_cast<ArchResource *>(app);
    if (!archRes) {
        return nullptr;
    }
    return new ArchTransaction(archRes, Transaction::InstallRole, addons, this);
}

Transaction *ArchBackend::removeApplication(AbstractResource *app)
{
    auto *archRes = qobject_cast<ArchResource *>(app);
    if (!archRes) {
        return nullptr;
    }
    return new ArchTransaction(archRes, Transaction::RemoveRole, {}, this);
}

Transaction *ArchBackend::rollbackApplication(AbstractResource *app, const QString &version)
{
    auto *archRes = qobject_cast<ArchResource *>(app);
    if (!archRes) {
        return nullptr;
    }
    const QString archivePath = archRes->cachedArchiveForVersion(version);
    if (archivePath.isEmpty()) {
        return nullptr;
    }
    return new ArchTransaction(archRes, Transaction::InstallRole, {}, this, archivePath, version);
}

#include "ArchBackend.moc"
#include "moc_ArchBackend.cpp"
