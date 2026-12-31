/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#include "ArchResource.h"
#include "ArchBackend.h"

#include <AppStreamQt/developer.h>
#include <AppStreamQt/icon.h>
#include <AppStreamQt/launchable.h>
#include <AppStreamQt/release.h>
#include <AppStreamQt/screenshot.h>
#include <alpm.h>
#include <appstream/AppStreamUtils.h>
#include <KIO/ApplicationLauncherJob>
#include <KLocalizedString>
#include <KService>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace
{
int configuredPreviousVersions()
{
    QString settingsPath = QDir::homePath() + QStringLiteral("/.config/wakka/settings.json");
    if (!QFile::exists(settingsPath)) {
        settingsPath = QDir::homePath() + QStringLiteral("/.config/jav-pkgadmin/settings.json");
    }
    QFile file(settingsPath);
    if (!file.open(QIODevice::ReadOnly)) {
        return 1;
    }
    const QJsonObject settings = QJsonDocument::fromJson(file.readAll()).object();
    return qBound(0, settings.value(QStringLiteral("packageVersionsToKeep")).toInt(1), 3);
}
}

ArchResource::ArchResource(const ArchPackageInfo &info, ArchBackend *parent)
    : AbstractResource(parent)
    , m_info(info)
{
    setObjectName(info.packageName);
}

ArchResource::ArchResource(const ArchPackageInfo &info, const AppStream::Component &component, ArchBackend *parent)
    : AbstractResource(parent)
    , m_info(info)
    , m_component(component)
    , m_hasComponent(component.isValid())
{
    setObjectName(info.packageName);
}

QString ArchResource::packageName() const
{
    return m_info.packageName;
}

QString ArchResource::name() const
{
    if (m_hasComponent && !m_component.name().isEmpty()) {
        return m_component.name();
    }
    return m_info.packageName;
}

QString ArchResource::comment()
{
    if (m_hasComponent && !m_component.summary().isEmpty()) {
        return m_component.summary();
    }
    return m_info.description;
}

QVariant ArchResource::icon() const
{
    if (m_cachedIcon.isValid()) {
        return m_cachedIcon;
    }
    if (m_hasComponent) {
        const QIcon ic = AppStreamUtils::iconForComponent(m_component);
        if (!ic.isNull()) {
            m_cachedIcon = ic;
            return m_cachedIcon;
        }
    }
    if (m_info.isAur) {
        m_cachedIcon = QStringLiteral("system-software-install");
    } else {
        m_cachedIcon = QStringLiteral("package-x-generic");
    }
    return m_cachedIcon;
}

bool ArchResource::canExecute() const
{
    if (!m_info.isInstalled || !m_hasComponent) {
        return false;
    }
    const auto launchables = m_component.launchables();
    for (const auto &l : launchables) {
        if (l.kind() == AppStream::Launchable::KindDesktopId && !l.entries().isEmpty()) {
            return KService::serviceByDesktopName(l.entries().constFirst()) != nullptr;
        }
    }
    return false;
}

void ArchResource::invokeApplication() const
{
    if (!m_hasComponent) {
        return;
    }
    const auto launchables = m_component.launchables();
    for (const auto &l : launchables) {
        if (l.kind() == AppStream::Launchable::KindDesktopId && !l.entries().isEmpty()) {
            if (auto service = KService::serviceByDesktopName(l.entries().constFirst())) {
                auto *job = new KIO::ApplicationLauncherJob(service);
                job->start();
                return;
            }
        }
    }
}

AbstractResource::State ArchResource::state()
{
    if (m_info.isInstalled) {
        if (!m_info.availableVersion.isEmpty() && m_info.availableVersion != m_info.installedVersion) {
            return AbstractResource::Upgradeable;
        }
        return AbstractResource::Installed;
    }
    return AbstractResource::None;
}

bool ArchResource::hasCategory(const QString &category) const
{
    if (m_info.isAur && category == u"AUR"_s) {
        return true;
    }
    if (m_hasComponent) {
        if (m_component.categories().contains(category, Qt::CaseInsensitive)) {
            return true;
        }
    }
    return m_info.groups.contains(category, Qt::CaseInsensitive);
}

AbstractResource::Type ArchResource::type() const
{
    if (m_hasComponent) {
        switch (m_component.kind()) {
        case AppStream::Component::KindAddon:
            return AbstractResource::Addon;
        case AppStream::Component::KindDesktopApp:
        case AppStream::Component::KindConsoleApp:
        case AppStream::Component::KindWebApp:
            return AbstractResource::Application;
        default:
            break;
        }
    }
    if (m_info.isAur) {
        return AbstractResource::Application;
    }
    return AbstractResource::System;
}

quint64 ArchResource::size()
{
    return m_info.downloadSize > 0 ? m_info.downloadSize : m_info.installedSize;
}

QJsonArray ArchResource::licenses()
{
    if (m_hasComponent) {
        const QJsonArray arr = AppStreamUtils::licenses(m_component);
        if (!arr.isEmpty()) {
            return arr;
        }
    }
    QJsonArray ret;
    for (const QString &lic : m_info.licenses) {
        QJsonObject obj;
        obj.insert(QStringLiteral("name"), lic);
        ret.append(obj);
    }
    return ret;
}

QString ArchResource::installedVersion() const
{
    return m_info.installedVersion;
}

QString ArchResource::availableVersion() const
{
    return !m_info.availableVersion.isEmpty() ? m_info.availableVersion : m_info.installedVersion;
}

QStringList ArchResource::previousVersions() const
{
    const int keep = configuredPreviousVersions();
    if (!m_info.isInstalled || keep == 0 || m_info.installedVersion.isEmpty()) {
        return {};
    }

    QDir cacheDir(QStringLiteral("/var/cache/pacman/pkg"));
    const QRegularExpression archivePattern(QStringLiteral("^%1-(.+)-[^-]+\\.pkg\\.tar\\.(?:zst|xz|gz)$")
                                                .arg(QRegularExpression::escape(m_info.packageName)));
    QStringList versions;
    const QByteArray installed = m_info.installedVersion.toUtf8();
    for (const QString &fileName : cacheDir.entryList(QDir::Files)) {
        const auto match = archivePattern.match(fileName);
        if (!match.hasMatch()) {
            continue;
        }
        const QString version = match.captured(1);
        if (alpm_pkg_vercmp(version.toUtf8().constData(), installed.constData()) < 0 && !versions.contains(version)) {
            versions.append(version);
        }
    }
    std::sort(versions.begin(), versions.end(), [](const QString &a, const QString &b) {
        const QByteArray aVersion = a.toUtf8();
        const QByteArray bVersion = b.toUtf8();
        return alpm_pkg_vercmp(aVersion.constData(), bVersion.constData()) > 0;
    });
    versions.resize(qMin(versions.size(), static_cast<qsizetype>(keep)));
    return versions;
}

bool ArchResource::supportsRollback() const
{
    return m_info.isInstalled;
}

QString ArchResource::cachedArchiveForVersion(const QString &version) const
{
    if (!previousVersions().contains(version)) {
        return {};
    }
    QDir cacheDir(QStringLiteral("/var/cache/pacman/pkg"));
    const QRegularExpression archivePattern(QStringLiteral("^%1-%2-[^-]+\\.pkg\\.tar\\.(?:zst|xz|gz)$")
                                                .arg(QRegularExpression::escape(m_info.packageName), QRegularExpression::escape(version)));
    for (const QString &fileName : cacheDir.entryList(QDir::Files)) {
        if (archivePattern.match(fileName).hasMatch()) {
            return cacheDir.filePath(fileName);
        }
    }
    return {};
}

QString ArchResource::longDescription()
{
    QString desc;
    if (m_hasComponent && !m_component.description().isEmpty()) {
        desc = m_component.description();
    } else {
        desc = m_info.description;
    }
    if (!m_info.depends.isEmpty()) {
        desc += QStringLiteral("\n\n") + i18n("Dependencies: %1", m_info.depends.join(QStringLiteral(", ")));
    }
    if (m_info.isAur) {
        desc += QStringLiteral("\n\n") + i18n("AUR Votes: %1 | Popularity: %2", m_info.aurVotes, QString::number(m_info.aurPopularity, 'f', 2));
    }
    return desc;
}

QString ArchResource::origin() const
{
    if (m_info.isAur) {
        return QStringLiteral("AUR");
    }
    return m_info.repoName.isEmpty() ? QStringLiteral("arch") : m_info.repoName;
}

QString ArchResource::displayOrigin() const
{
    if (m_info.isAur) {
        return i18n("AUR (Arch User Repository)");
    }
    return i18n("Arch Linux (%1)", origin());
}

QString ArchResource::section()
{
    if (m_hasComponent && !m_component.categories().isEmpty()) {
        return m_component.categories().constFirst();
    }
    return origin();
}

QString ArchResource::author() const
{
    if (m_hasComponent && !m_component.developer().name().isEmpty()) {
        return m_component.developer().name();
    }
    return m_info.packager;
}

QStringList ArchResource::mimetypes() const
{
    if (!m_hasComponent) {
        return {};
    }
    QStringList mimes;
    const auto provideds = m_component.provided();
    for (const auto &p : provideds) {
        if (p.kind() == AppStream::Provided::KindMimetype) {
            mimes.append(p.items());
        }
    }
    return mimes;
}

QList<PackageState> ArchResource::addonsInformation()
{
    QList<PackageState> ret;
    for (const QString &opt : m_info.optdepends) {
        const QString pkg = opt.section(QLatin1Char(':'), 0, 0).trimmed();
        const QString desc = opt.section(QLatin1Char(':'), 1).trimmed();
        if (!pkg.isEmpty()) {
            ret.append(PackageState(pkg, desc.isEmpty() ? pkg : desc, false));
        }
    }
    return ret;
}

QStringList ArchResource::extends() const
{
    return m_hasComponent ? m_component.extends() : QStringList{};
}

QString ArchResource::appstreamId() const
{
    return m_hasComponent ? m_component.id() : QString();
}

QUrl ArchResource::url() const
{
    if (m_hasComponent && !m_component.id().isEmpty()) {
        return QUrl(QStringLiteral("appstream://") + m_component.id());
    }
    if (m_info.isAur) {
        return QUrl(QStringLiteral("aur://") + m_info.packageName);
    }
    return QUrl(QStringLiteral("arch://") + m_info.packageName);
}

QUrl ArchResource::homepage()
{
    if (m_hasComponent) {
        const QUrl hp = m_component.url(AppStream::Component::UrlKindHomepage);
        if (hp.isValid()) {
            return hp;
        }
    }
    return QUrl(m_info.url);
}

QString ArchResource::sourceIcon() const
{
    return m_info.isAur ? QStringLiteral("system-software-install") : QStringLiteral("wakka");
}

QDate ArchResource::releaseDate() const
{
    if (m_hasComponent) {
        const auto releases = m_component.releasesPlain().entries();
        if (!releases.isEmpty()) {
            return releases.constFirst().timestamp().date();
        }
    }
    return m_info.buildDate;
}

bool ArchResource::isRemovable() const
{
    // Protect critical base packages from accidental GUI removal
    static const QSet<QString> protectedPkgs = {
        QStringLiteral("base"),
        QStringLiteral("linux"),
        QStringLiteral("glibc"),
        QStringLiteral("pacman"),
        QStringLiteral("systemd"),
    };
    return !protectedPkgs.contains(m_info.packageName);
}

QString ArchResource::verifiedMessage() const
{
    if (!m_info.isAur && !m_info.repoName.isEmpty() && m_info.repoName != u"local"_s) {
        return i18n("Official signed repository package (%1)", m_info.repoName);
    }
    return {};
}

QString ArchResource::verifiedIconName() const
{
    return QStringLiteral("security-high");
}

void ArchResource::fetchScreenshots()
{
    if (m_hasComponent) {
        Q_EMIT screenshotsFetched(AppStreamUtils::fetchScreenshots(m_component));
    } else {
        Q_EMIT screenshotsFetched({});
    }
}

void ArchResource::fetchChangelog()
{
    if (m_hasComponent) {
        const QString html = AppStreamUtils::changelogToHtml(m_component);
        if (!html.isEmpty()) {
            Q_EMIT changelogFetched(html);
            return;
        }
    }
    Q_EMIT changelogFetched(i18n("Version %1 from %2", availableVersion(), displayOrigin()));
}

void ArchResource::updatePackageInfo(const ArchPackageInfo &info)
{
    const State oldState = state();
    const QString oldInstalled = m_info.installedVersion;
    const QString oldAvailable = m_info.availableVersion;
    m_info = info;
    if (oldState != state()) {
        Q_EMIT stateChanged();
    }
    if (oldInstalled != m_info.installedVersion || oldAvailable != m_info.availableVersion) {
        Q_EMIT versionsChanged();
    }
}

void ArchResource::setAppStreamComponent(const AppStream::Component &component)
{
    if (!component.isValid()) {
        return;
    }
    m_component = component;
    m_hasComponent = true;
    m_cachedIcon.clear();
    Q_EMIT iconChanged();
    Q_EMIT longDescriptionChanged();
}

void ArchResource::setUpgradeAvailable(const QString &newVersion)
{
    if (m_info.availableVersion != newVersion) {
        m_info.availableVersion = newVersion;
        Q_EMIT versionsChanged();
        Q_EMIT stateChanged();
    }
}

void ArchResource::setInstalledState(bool installed, const QString &installedVer)
{
    m_info.isInstalled = installed;
    m_info.installedVersion = installedVer;
    if (installed && m_info.availableVersion == installedVer) {
        // up to date
    }
    Q_EMIT versionsChanged();
    Q_EMIT stateChanged();
}

#include "moc_ArchResource.cpp"
