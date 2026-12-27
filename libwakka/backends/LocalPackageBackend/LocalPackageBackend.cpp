/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#include "LocalPackageBackend.h"
#include "LocalPackageResource.h"
#include "LocalPackageTransaction.h"

#include <KLocalizedString>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QTimer>
#include <resources/StandardBackendUpdater.h>

using namespace Qt::StringLiterals;

WAKKA_BACKEND_PLUGIN(LocalPackageBackend)

namespace
{
QString appImageRegistryPath()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/wakka");
    QDir().mkpath(dir);
    return dir + QStringLiteral("/appimages.json");
}
} // namespace

LocalPackageBackend::LocalPackageBackend(QObject *parent)
    : AbstractResourcesBackend(parent)
    , m_updater(new StandardBackendUpdater(this))
{
    loadInstalledAppImages();
    QTimer::singleShot(0, this, [this]() {
        Q_EMIT contentsChanged();
    });
}

QString LocalPackageBackend::displayName() const
{
    return i18n("Local Packages (.deb, AppImage, Flatpak, pkg.tar.zst)");
}

AbstractBackendUpdater *LocalPackageBackend::backendUpdater() const
{
    return m_updater;
}

void LocalPackageBackend::loadInstalledAppImages()
{
    QFile f(appImageRegistryPath());
    if (!f.open(QIODevice::ReadOnly)) {
        return;
    }
    const QJsonArray arr = QJsonDocument::fromJson(f.readAll()).array();
    for (const QJsonValue &val : arr) {
        const QJsonObject obj = val.toObject();
        const QString path = obj.value(u"installed_path"_s).toString();
        if (!path.isEmpty() && QFile::exists(path)) {
            auto *res = new LocalPackageResource(obj, this);
            m_resources.insert(path, res);
        }
    }
}

void LocalPackageBackend::saveInstalledAppImages() const
{
    QJsonArray arr;
    for (LocalPackageResource *res : m_resources) {
        if (res->format() == LocalPackageResource::AppImage && res->isInstalled()) {
            QJsonObject obj;
            obj.insert(QStringLiteral("package_name"), res->packageName());
            obj.insert(QStringLiteral("name"), res->name());
            obj.insert(QStringLiteral("version"), res->installedVersion());
            obj.insert(QStringLiteral("summary"), res->comment());
            obj.insert(QStringLiteral("size"), static_cast<double>(res->size()));
            obj.insert(QStringLiteral("installed_path"), res->filePath());
            obj.insert(QStringLiteral("desktop_file"), res->desktopFilePath());
            obj.insert(QStringLiteral("icon_file"), res->iconFilePath());
            arr.append(obj);
        }
    }
    QFile f(appImageRegistryPath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(arr).toJson());
    }
}

void LocalPackageBackend::registerInstalledAppImage(LocalPackageResource *res)
{
    m_resources.insert(res->filePath(), res);
    saveInstalledAppImages();
    Q_EMIT contentsChanged();
}

void LocalPackageBackend::unregisterInstalledAppImage(LocalPackageResource *res)
{
    m_resources.remove(res->filePath());
    saveInstalledAppImages();
    Q_EMIT resourceRemoved(res);
}

LocalPackageResource *LocalPackageBackend::loadLocalFile(const QString &localPath)
{
    const QString lower = localPath.toLower();
    LocalPackageResource::Format fmt;
    if (lower.endsWith(u".deb"_s)) {
        fmt = LocalPackageResource::DebianDeb;
    } else if (lower.endsWith(u".appimage"_s)) {
        fmt = LocalPackageResource::AppImage;
    } else if (lower.endsWith(u".flatpak"_s) || lower.endsWith(u".flatpakref"_s) || lower.endsWith(u".flatpakrepo"_s)) {
        fmt = LocalPackageResource::FlatpakFile;
    } else if (lower.endsWith(u".pkg.tar.zst"_s) || lower.endsWith(u".pkg.tar.xz"_s) || lower.endsWith(u".pkg.tar.gz"_s)) {
        fmt = LocalPackageResource::ArchArchive;
    } else {
        return nullptr;
    }

    if (auto *existing = m_resources.value(localPath)) {
        return existing;
    }
    auto *res = new LocalPackageResource(localPath, fmt, this);
    m_resources.insert(localPath, res);
    return res;
}

ResultsStream *LocalPackageBackend::search(const AbstractResourcesBackend::Filters &filter)
{
    QVector<StreamResult> found;
    if (!filter.resourceUrl.isEmpty() && filter.resourceUrl.isLocalFile()) {
        if (auto *res = loadLocalFile(filter.resourceUrl.toLocalFile())) {
            found.append(StreamResult(res, 100));
        }
        return new ResultsStream(QStringLiteral("LocalPkgFile"), found);
    }

    const QString searchTerm = filter.search.trimmed();
    const bool searchingText = !searchTerm.isEmpty();

    for (LocalPackageResource *res : std::as_const(m_resources)) {
        if (!res->isInstalled() || !filter.shouldFilter(res)) {
            continue;
        }
        if (searchingText && !res->name().contains(searchTerm, Qt::CaseInsensitive)
            && !res->packageName().contains(searchTerm, Qt::CaseInsensitive)
            && !res->comment().contains(searchTerm, Qt::CaseInsensitive)) {
            continue;
        }
        found.append(StreamResult(res, 50));
    }
    return new ResultsStream(QStringLiteral("LocalPkgList"), found);
}

Transaction *LocalPackageBackend::installApplication(AbstractResource *app)
{
    return installApplication(app, AddonList{});
}

Transaction *LocalPackageBackend::installApplication(AbstractResource *app, const AddonList &)
{
    auto *res = qobject_cast<LocalPackageResource *>(app);
    return res ? new LocalPackageTransaction(res, Transaction::InstallRole, this) : nullptr;
}

Transaction *LocalPackageBackend::removeApplication(AbstractResource *app)
{
    auto *res = qobject_cast<LocalPackageResource *>(app);
    return res ? new LocalPackageTransaction(res, Transaction::RemoveRole, this) : nullptr;
}

#include "LocalPackageBackend.moc"
#include "moc_LocalPackageBackend.cpp"
