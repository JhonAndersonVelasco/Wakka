/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#pragma once

#include <QDate>
#include <QJsonObject>
#include <QStringList>
#include <resources/AbstractResource.h>

class LocalPackageBackend;

class LocalPackageResource : public AbstractResource
{
    Q_OBJECT
public:
    enum Format {
        ArchArchive, // .pkg.tar.zst / .pkg.tar.xz / .pkg.tar.gz
        DebianDeb,   // .deb (Archalien-style conversion)
        AppImage,    // .AppImage
        FlatpakFile, // .flatpak / .flatpakref / .flatpakrepo
    };
    Q_ENUM(Format)

    explicit LocalPackageResource(const QString &filePath, Format format, LocalPackageBackend *parent);
    explicit LocalPackageResource(const QJsonObject &installedAppImageMeta, LocalPackageBackend *parent);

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
    QString longDescription() override;
    QString origin() const override;
    QString displayOrigin() const override;
    QString section() override;
    QString author() const override;
    QList<PackageState> addonsInformation() override;
    QString sourceIcon() const override;
    QDate releaseDate() const override;
    QUrl url() const override;
    QUrl homepage() override;
    bool isRemovable() const override;

    void fetchChangelog() override;

    Format format() const
    {
        return m_format;
    }
    QString filePath() const
    {
        return m_filePath;
    }
    QString desktopFilePath() const
    {
        return m_desktopFile;
    }
    QString iconFilePath() const
    {
        return m_iconFile;
    }

    void markInstalled(bool installed, const QString &installedPath = {}, const QString &desktopFile = {}, const QString &iconFile = {});

private:
    void inspectFile();

    QString m_filePath;
    Format m_format;
    QString m_packageName;
    QString m_displayName;
    QString m_version;
    QString m_summary;
    QString m_longDescription;
    QString m_author;
    QString m_homepage;
    QString m_license;
    QString m_arch;
    QStringList m_depends;
    QStringList m_unmappedDepends;
    quint64 m_size = 0;
    bool m_isInstalled = false;
    QString m_installedPath;
    QString m_desktopFile;
    QString m_iconFile;
};
