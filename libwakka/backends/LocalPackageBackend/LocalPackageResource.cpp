/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#include "LocalPackageResource.h"
#include "LocalPackageBackend.h"

#include <KIO/ApplicationLauncherJob>
#include <KLocalizedString>
#include <KService>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

using namespace Qt::StringLiterals;

LocalPackageResource::LocalPackageResource(const QString &filePath, Format format, LocalPackageBackend *parent)
    : AbstractResource(parent)
    , m_filePath(filePath)
    , m_format(format)
{
    inspectFile();
    setObjectName(m_packageName);
}

LocalPackageResource::LocalPackageResource(const QJsonObject &meta, LocalPackageBackend *parent)
    : AbstractResource(parent)
    , m_filePath(meta.value(u"installed_path"_s).toString())
    , m_format(AppImage)
    , m_packageName(meta.value(u"package_name"_s).toString())
    , m_displayName(meta.value(u"name"_s).toString())
    , m_version(meta.value(u"version"_s).toString())
    , m_summary(meta.value(u"summary"_s).toString())
    , m_size(static_cast<quint64>(meta.value(u"size"_s).toDouble()))
    , m_isInstalled(true)
    , m_installedPath(meta.value(u"installed_path"_s).toString())
    , m_desktopFile(meta.value(u"desktop_file"_s).toString())
    , m_iconFile(meta.value(u"icon_file"_s).toString())
{
    m_longDescription = i18n("Installed AppImage application stored at %1.", m_installedPath);
    setObjectName(m_packageName);
}

void LocalPackageResource::inspectFile()
{
    const QFileInfo fi(m_filePath);
    m_size = static_cast<quint64>(qMax<qint64>(0, fi.size()));
    m_displayName = fi.completeBaseName();
    m_packageName = fi.baseName().toLower().replace(QLatin1Char(' '), QLatin1Char('-'));
    m_version = QStringLiteral("1.0");
    m_author = i18n("Local package");

    if (m_format == DebianDeb) {
        QString deb2arch = QStringLiteral("/usr/lib/wakka/wakka_deb2arch.py");
        if (!QFileInfo::exists(deb2arch)) {
            const QString localPy = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../../helper/wakka_deb2arch.py"));
            if (QFileInfo::exists(localPy)) {
                deb2arch = localPy;
            }
        }
        QProcess proc;
        proc.start(QStringLiteral("/usr/bin/python3"),
                   {deb2arch, QStringLiteral("--inspect"), m_filePath});
        if (proc.waitForFinished(10000) && proc.exitCode() == 0) {
            const QJsonObject obj = QJsonDocument::fromJson(proc.readAllStandardOutput()).object();
            m_packageName = obj.value(u"pkgname"_s).toString(m_packageName);
            m_displayName = obj.value(u"deb_package"_s).toString(m_displayName);
            m_version = obj.value(u"pkgver"_s).toString(m_version);
            m_summary = obj.value(u"pkgdesc"_s).toString();
            m_longDescription = obj.value(u"long_desc"_s).toString(m_summary);
            m_author = obj.value(u"maintainer"_s).toString(m_author);
            m_homepage = obj.value(u"url"_s).toString();
            m_arch = obj.value(u"arch"_s).toString();
            for (const QJsonValue &v : obj.value(u"depends"_s).toArray()) {
                m_depends.append(v.toString());
            }
            for (const QJsonValue &v : obj.value(u"unmapped_depends"_s).toArray()) {
                m_unmappedDepends.append(v.toString());
            }
            const quint64 instSize = static_cast<quint64>(obj.value(u"installed_size_bytes"_s).toDouble());
            if (instSize > 0) {
                m_size = instSize;
            }
        }
        if (m_summary.isEmpty()) {
            m_summary = i18n("Debian package (.deb) converted via Archalien-style engine");
        }
    } else if (m_format == ArchArchive) {
        QProcess proc;
        proc.start(QStringLiteral("/usr/bin/bsdtar"), {QStringLiteral("-xOf"), m_filePath, QStringLiteral(".PKGINFO")});
        if (proc.waitForFinished(5000) && proc.exitCode() == 0) {
            const QString pkginfo = QString::fromUtf8(proc.readAllStandardOutput());
            for (const QString &line : pkginfo.split(QLatin1Char('\n'))) {
                const QString trimmed = line.trimmed();
                if (trimmed.startsWith(u"pkgname = "_s)) {
                    m_packageName = trimmed.mid(10).trimmed();
                    m_displayName = m_packageName;
                } else if (trimmed.startsWith(u"pkgver = "_s)) {
                    m_version = trimmed.mid(9).trimmed();
                } else if (trimmed.startsWith(u"pkgdesc = "_s)) {
                    m_summary = trimmed.mid(10).trimmed();
                } else if (trimmed.startsWith(u"url = "_s)) {
                    m_homepage = trimmed.mid(6).trimmed();
                } else if (trimmed.startsWith(u"packager = "_s)) {
                    m_author = trimmed.mid(11).trimmed();
                } else if (trimmed.startsWith(u"license = "_s)) {
                    m_license = trimmed.mid(10).trimmed();
                } else if (trimmed.startsWith(u"depend = "_s)) {
                    m_depends.append(trimmed.mid(9).trimmed());
                } else if (trimmed.startsWith(u"size = "_s)) {
                    m_size = trimmed.mid(7).trimmed().toULongLong();
                }
            }
        }
        if (m_summary.isEmpty()) {
            m_summary = i18n("Arch Linux local package archive");
        }
        m_longDescription = m_summary;
    } else if (m_format == AppImage) {
        m_summary = i18n("Portable AppImage application");
        m_longDescription = i18n("Installs %1 into ~/.local/share/Applications and creates a KDE application menu launcher.", fi.fileName());
    } else if (m_format == FlatpakFile) {
        m_summary = i18n("Flatpak package or reference (%1)", fi.suffix());
        m_longDescription = i18n("Installs Flatpak application or repository from %1.", fi.fileName());
    }
}

QString LocalPackageResource::packageName() const
{
    return m_packageName;
}

QString LocalPackageResource::name() const
{
    return m_displayName;
}

QString LocalPackageResource::comment()
{
    return m_summary;
}

QVariant LocalPackageResource::icon() const
{
    if (!m_iconFile.isEmpty() && QFileInfo::exists(m_iconFile)) {
        return QIcon(m_iconFile);
    }
    switch (m_format) {
    case DebianDeb:
        return QStringLiteral("application-vnd.debian.binary-package");
    case AppImage:
        return QStringLiteral("application-x-executable");
    case FlatpakFile:
        return QStringLiteral("application-vnd.flatpak");
    case ArchArchive:
    default:
        return QStringLiteral("package-x-generic");
    }
}

bool LocalPackageResource::canExecute() const
{
    return m_isInstalled && m_format == AppImage && QFileInfo::exists(m_installedPath);
}

void LocalPackageResource::invokeApplication() const
{
    if (!m_desktopFile.isEmpty() && QFileInfo::exists(m_desktopFile)) {
        KService::Ptr service(new KService(m_desktopFile));
        auto *job = new KIO::ApplicationLauncherJob(service);
        job->start();
    } else if (!m_installedPath.isEmpty() && QFileInfo::exists(m_installedPath)) {
        QProcess::startDetached(m_installedPath, {});
    }
}

AbstractResource::State LocalPackageResource::state()
{
    return m_isInstalled ? AbstractResource::Installed : AbstractResource::None;
}

bool LocalPackageResource::hasCategory(const QString &category) const
{
    return category == u"All Applications"_s;
}

AbstractResource::Type LocalPackageResource::type() const
{
    return AbstractResource::Application;
}

quint64 LocalPackageResource::size()
{
    return m_size;
}

QJsonArray LocalPackageResource::licenses()
{
    QJsonArray arr;
    if (!m_license.isEmpty()) {
        QJsonObject o;
        o.insert(QStringLiteral("name"), m_license);
        arr.append(o);
    }
    return arr;
}

QString LocalPackageResource::installedVersion() const
{
    return m_isInstalled ? m_version : QString();
}

QString LocalPackageResource::availableVersion() const
{
    return m_version;
}

QString LocalPackageResource::longDescription()
{
    QString out = m_longDescription;
    if (m_format == DebianDeb) {
        out += QStringLiteral("\n\n") + i18n("Format: Debian (.deb) -> Arch Linux (.pkg.tar.zst) via jav-deb2arch");
        if (!m_depends.isEmpty()) {
            out += QStringLiteral("\n") + i18n("Mapped Arch dependencies: %1", m_depends.join(QStringLiteral(", ")));
        }
        if (!m_unmappedDepends.isEmpty()) {
            out += QStringLiteral("\n") + i18n("Optional/unmapped Debian dependencies: %1", m_unmappedDepends.join(QStringLiteral(", ")));
        }
    } else if (!m_depends.isEmpty()) {
        out += QStringLiteral("\n\n") + i18n("Dependencies: %1", m_depends.join(QStringLiteral(", ")));
    }
    return out;
}

QString LocalPackageResource::origin() const
{
    switch (m_format) {
    case DebianDeb:
        return QStringLiteral("Local .deb (Archalien)");
    case AppImage:
        return QStringLiteral("AppImage");
    case FlatpakFile:
        return QStringLiteral("Flatpak");
    case ArchArchive:
    default:
        return QStringLiteral("Local Arch Package");
    }
}

QString LocalPackageResource::displayOrigin() const
{
    return origin();
}

QString LocalPackageResource::section()
{
    return origin();
}

QString LocalPackageResource::author() const
{
    return m_author;
}

QList<PackageState> LocalPackageResource::addonsInformation()
{
    return {};
}

QString LocalPackageResource::sourceIcon() const
{
    return QStringLiteral("package-x-generic");
}

QDate LocalPackageResource::releaseDate() const
{
    return QFileInfo(m_filePath).lastModified().date();
}

QUrl LocalPackageResource::url() const
{
    return QUrl::fromLocalFile(m_filePath);
}

QUrl LocalPackageResource::homepage()
{
    return QUrl(m_homepage);
}

bool LocalPackageResource::isRemovable() const
{
    return m_isInstalled;
}

void LocalPackageResource::fetchChangelog()
{
    Q_EMIT changelogFetched(longDescription());
}

void LocalPackageResource::markInstalled(bool installed, const QString &installedPath, const QString &desktopFile, const QString &iconFile)
{
    m_isInstalled = installed;
    if (!installedPath.isEmpty()) {
        m_installedPath = installedPath;
        m_filePath = installedPath;
    }
    if (!desktopFile.isEmpty()) {
        m_desktopFile = desktopFile;
    }
    if (!iconFile.isEmpty()) {
        m_iconFile = iconFile;
        Q_EMIT iconChanged();
    }
    Q_EMIT stateChanged();
    Q_EMIT versionsChanged();
}

#include "moc_LocalPackageResource.cpp"
