/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#pragma once

#include <AppStreamQt/component.h>
#include <QDate>
#include <QIcon>
#include <QStringList>
#include <resources/AbstractResource.h>

class ArchBackend;

struct ArchPackageInfo {
    QString packageName;
    QString repoName; // "core", "extra", "multilib", "AUR", "local"
    QString installedVersion;
    QString availableVersion;
    QString description;
    QString url;
    QString packager;
    QStringList licenses;
    QStringList groups;
    QStringList depends;
    QStringList optdepends;
    quint64 downloadSize = 0;
    quint64 installedSize = 0;
    QDate buildDate;
    bool isInstalled = false;
    bool isForeign = false;
    bool isAur = false;
    int aurVotes = 0;
    double aurPopularity = 0.0;
};

class ArchResource : public AbstractResource
{
    Q_OBJECT
public:
    explicit ArchResource(const ArchPackageInfo &info, ArchBackend *parent);
    explicit ArchResource(const ArchPackageInfo &info, const AppStream::Component &component, ArchBackend *parent);

    QString packageName() const override;
    QString name() const override;
    QString comment() override;
    QVariant icon() const override;
    bool canExecute() const override;
    void invokeApplication() const override;
    State state() override;
    bool hasCategory(const QString &category) const override;
    Type type() const override;
    quint64 size() override;
    QJsonArray licenses() override;
    QString installedVersion() const override;
    QString availableVersion() const override;
    QStringList previousVersions() const override;
    bool supportsRollback() const override;
    QString cachedArchiveForVersion(const QString &version) const;
    QString longDescription() override;
    QString origin() const override;
    QString displayOrigin() const override;
    QString section() override;
    QString author() const override;
    QStringList mimetypes() const override;
    QList<PackageState> addonsInformation() override;
    QStringList extends() const override;
    QString appstreamId() const override;
    QUrl url() const override;
    QUrl homepage() override;
    QString sourceIcon() const override;
    QDate releaseDate() const override;
    bool isRemovable() const override;
    QString verifiedMessage() const override;
    QString verifiedIconName() const override;

    void fetchScreenshots() override;
    void fetchChangelog() override;

    void updatePackageInfo(const ArchPackageInfo &info);
    void setAppStreamComponent(const AppStream::Component &component);
    void setUpgradeAvailable(const QString &newVersion);
    void setInstalledState(bool installed, const QString &installedVer);

    const ArchPackageInfo &info() const
    {
        return m_info;
    }
    bool isAur() const
    {
        return m_info.isAur;
    }
    bool hasAppStream() const
    {
        return m_hasComponent;
    }

private:
    ArchPackageInfo m_info;
    AppStream::Component m_component;
    bool m_hasComponent = false;
    mutable QVariant m_cachedIcon;
};
