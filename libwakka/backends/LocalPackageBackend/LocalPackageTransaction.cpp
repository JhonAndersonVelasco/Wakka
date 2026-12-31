/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#include "LocalPackageTransaction.h"
#include "LocalPackageBackend.h"
#include "LocalPackageResource.h"

#include <KLocalizedString>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace
{
QString resolvePtyRunner()
{
    const QString installed = QStringLiteral("/usr/lib/wakka/wakka-pty-runner");
    if (QFile::exists(installed)) {
        return installed;
    }
    const QString localRunner = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../../helper/wakka-pty-runner"));
    return QFile::exists(localRunner) ? localRunner : installed;
}

QString resolveDeb2ArchScript()
{
    const QString installed = QStringLiteral("/usr/lib/wakka/wakka_deb2arch.py");
    if (QFile::exists(installed)) {
        return installed;
    }
    const QString localPy = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../../helper/wakka_deb2arch.py"));
    return QFile::exists(localPy) ? localPy : installed;
}
} // namespace

LocalPackageTransaction::LocalPackageTransaction(LocalPackageResource *resource, Transaction::Role role, LocalPackageBackend *backend)
    : Transaction(resource, role)
    , m_resource(resource)
    , m_backend(backend)
{
    setCancellable(true);
    setStatus(QueuedStatus);
    QTimer::singleShot(0, this, &LocalPackageTransaction::startOperation);
}

LocalPackageTransaction::~LocalPackageTransaction()
{
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->terminate();
        m_process->waitForFinished(1500);
    }
}

void LocalPackageTransaction::startOperation()
{
    if (role() == RemoveRole) {
        if (m_resource->format() == LocalPackageResource::AppImage) {
            removeAppImage();
            return;
        }
        m_process = new QProcess(this);
        m_process->setProcessChannelMode(QProcess::MergedChannels);
        connect(m_process, &QProcess::readyReadStandardOutput, this, &LocalPackageTransaction::handleOutput);
        connect(m_process, &QProcess::finished, this, &LocalPackageTransaction::handleInstallFinished);
        setStatus(CommittingStatus);
        setProgress(25);
        startYay({QStringLiteral("--sudo"), QStringLiteral("/usr/lib/wakka/wakka-pkexec-pacman"),
                  QStringLiteral("--sudoflags"), QString(), QStringLiteral("--noconfirm"),
                  QStringLiteral("-R"), m_resource->packageName()});
        return;
    }

    switch (m_resource->format()) {
    case LocalPackageResource::DebianDeb: {
        m_tempDir = std::make_unique<QTemporaryDir>(QDir::tempPath() + QStringLiteral("/jav-deb2arch-XXXXXX"));
        if (!m_tempDir->isValid()) {
            setStatus(DoneWithErrorStatus);
            Q_EMIT passiveMessage(i18n("Failed to create temporary conversion directory."));
            return;
        }
        setStatus(DownloadingStatus);
        setProgress(15);
        m_process = new QProcess(this);
        m_process->setProcessChannelMode(QProcess::MergedChannels);
        connect(m_process, &QProcess::readyReadStandardOutput, this, &LocalPackageTransaction::handleOutput);
        connect(m_process, &QProcess::finished, this, &LocalPackageTransaction::handleDebConvertFinished);
        m_process->start(QStringLiteral("/usr/bin/python3"),
                         {resolveDeb2ArchScript(),
                          m_resource->filePath(),
                          QStringLiteral("--output-dir"),
                          m_tempDir->path()});
        break;
    }
    case LocalPackageResource::ArchArchive:
        installArchPkg(m_resource->filePath());
        break;
    case LocalPackageResource::AppImage:
        installAppImage();
        break;
    case LocalPackageResource::FlatpakFile:
        installFlatpak();
        break;
    }
}

void LocalPackageTransaction::handleOutput()
{
    if (!m_process) {
        return;
    }
    m_log += QString::fromUtf8(m_process->readAllStandardOutput());
}

void LocalPackageTransaction::handleDebConvertFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    const QString stdoutData = m_process ? QString::fromUtf8(m_process->readAllStandardOutput()) : QString();
    m_log += stdoutData;
    if (m_process) {
        m_process->deleteLater();
        m_process = nullptr;
    }

    if (m_cancelled) {
        setStatus(CancelledStatus);
        return;
    }
    if (exitStatus != QProcess::NormalExit || exitCode != 0) {
        Q_EMIT passiveMessage(i18n("Failed to convert .deb package: %1", m_log.right(500)));
        setStatus(DoneWithErrorStatus);
        return;
    }

    const QJsonObject result = QJsonDocument::fromJson(m_log.toUtf8()).object();
    const QString outPkg = result.value(u"output_package"_s).toString();
    if (outPkg.isEmpty() || !QFile::exists(outPkg)) {
        Q_EMIT passiveMessage(i18n("Conversion produced no Arch package."));
        setStatus(DoneWithErrorStatus);
        return;
    }

    setProgress(55);
    installArchPkg(outPkg);
}

void LocalPackageTransaction::installArchPkg(const QString &pkgPath)
{
    setStatus(CommittingStatus);
    setProgress(60);
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &LocalPackageTransaction::handleOutput);
    connect(m_process, &QProcess::finished, this, &LocalPackageTransaction::handleInstallFinished);
    startYay({QStringLiteral("--sudo"), QStringLiteral("/usr/lib/wakka/wakka-pkexec-pacman"),
              QStringLiteral("--sudoflags"), QString(), QStringLiteral("--noconfirm"),
              QStringLiteral("-U"), pkgPath});
}

void LocalPackageTransaction::startYay(const QStringList &args)
{
    const QString yay = QStandardPaths::findExecutable(QStringLiteral("yay"));
    if (yay.isEmpty()) {
        setStatus(DoneWithErrorStatus);
        Q_EMIT passiveMessage(i18n("yay is required to manage Arch Linux packages."));
        return;
    }
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("TERM"), QStringLiteral("xterm-256color"));
    environment.remove(QStringLiteral("NO_COLOR"));
    m_process->setProcessEnvironment(environment);
    const QString runner = resolvePtyRunner();
    if (QFile::exists(runner)) {
        m_process->start(runner, QStringList{yay} + args);
    } else {
        m_process->start(yay, args);
    }
}

void LocalPackageTransaction::installFlatpak()
{
    const QString flatpakBin = QStandardPaths::findExecutable(QStringLiteral("flatpak"));
    if (flatpakBin.isEmpty()) {
        setStatus(DoneWithErrorStatus);
        Q_EMIT passiveMessage(i18n("Flatpak is not installed on this system. Install the 'flatpak' package first."));
        return;
    }

    setStatus(CommittingStatus);
    setProgress(25);
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &LocalPackageTransaction::handleOutput);
    connect(m_process, &QProcess::finished, this, &LocalPackageTransaction::handleInstallFinished);

    if (m_resource->filePath().endsWith(u".flatpakrepo"_s, Qt::CaseInsensitive)) {
        const QString repoName = QFileInfo(m_resource->filePath()).baseName();
        m_process->start(flatpakBin, {QStringLiteral("remote-add"), QStringLiteral("--user"), QStringLiteral("--if-not-exists"), repoName, m_resource->filePath()});
    } else {
        m_process->start(flatpakBin, {QStringLiteral("install"), QStringLiteral("--user"), QStringLiteral("-y"), QStringLiteral("--noninteractive"), m_resource->filePath()});
    }
}

void LocalPackageTransaction::installAppImage()
{
    setStatus(CommittingStatus);
    setProgress(30);

    const QFileInfo srcInfo(m_resource->filePath());
    const QString appsDir = QDir::homePath() + QStringLiteral("/.local/share/Applications");
    const QString desktopDir = QDir::homePath() + QStringLiteral("/.local/share/applications");
    const QString iconsDir = QDir::homePath() + QStringLiteral("/.local/share/icons/hicolor/256x256/apps");
    QDir().mkpath(appsDir);
    QDir().mkpath(desktopDir);
    QDir().mkpath(iconsDir);

    const QString targetAppImage = appsDir + QLatin1Char('/') + srcInfo.fileName();
    if (srcInfo.absoluteFilePath() != targetAppImage) {
        QFile::remove(targetAppImage);
        if (!QFile::copy(srcInfo.absoluteFilePath(), targetAppImage)) {
            setStatus(DoneWithErrorStatus);
            Q_EMIT passiveMessage(i18n("Could not copy AppImage to %1", targetAppImage));
            return;
        }
    }
    QFile::setPermissions(targetAppImage, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner | QFileDevice::ReadGroup | QFileDevice::ExeGroup);

    // Attempt to extract icon (.DirIcon) from AppImage
    QString iconPath;
    QTemporaryDir extractTmp;
    if (extractTmp.isValid()) {
        QProcess extractProc;
        extractProc.setWorkingDirectory(extractTmp.path());
        extractProc.start(targetAppImage, {QStringLiteral("--appimage-extract"), QStringLiteral(".DirIcon")});
        if (extractProc.waitForFinished(8000)) {
            const QString extractedIcon = extractTmp.path() + QStringLiteral("/squashfs-root/.DirIcon");
            if (QFile::exists(extractedIcon)) {
                iconPath = iconsDir + QLatin1Char('/') + m_resource->packageName() + QStringLiteral(".png");
                QFile::remove(iconPath);
                QFile::copy(extractedIcon, iconPath);
            }
        }
    }

    const QString desktopPath = desktopDir + QStringLiteral("/jav-appimage-") + m_resource->packageName() + QStringLiteral(".desktop");
    QFile desktopFile(desktopPath);
    if (desktopFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream out(&desktopFile);
        out << "[Desktop Entry]\n"
            << "Type=Application\n"
            << "Name=" << m_resource->name() << "\n"
            << "Exec=\"" << targetAppImage << "\" %U\n"
            << "Icon=" << (iconPath.isEmpty() ? QStringLiteral("application-x-executable") : iconPath) << "\n"
            << "Terminal=false\n"
            << "Categories=Utility;\n"
            << "X-Jav-AppImage=true\n";
    }

    m_resource->markInstalled(true, targetAppImage, desktopPath, iconPath);
    m_backend->registerInstalledAppImage(m_resource);
    setProgress(100);
    setCancellable(false);
    setStatus(DoneStatus);
}

void LocalPackageTransaction::removeAppImage()
{
    setStatus(CommittingStatus);
    setProgress(50);
    QFile::remove(m_resource->filePath());
    if (!m_resource->desktopFilePath().isEmpty()) {
        QFile::remove(m_resource->desktopFilePath());
    }
    if (!m_resource->iconFilePath().isEmpty()) {
        QFile::remove(m_resource->iconFilePath());
    }
    m_backend->unregisterInstalledAppImage(m_resource);
    m_resource->markInstalled(false);
    setProgress(100);
    setCancellable(false);
    setStatus(DoneStatus);
}

void LocalPackageTransaction::handleInstallFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    const QString tail = QString::fromUtf8(m_process ? m_process->readAllStandardOutput() : QByteArray());
    m_log += tail;
    if (m_process) {
        m_process->deleteLater();
        m_process = nullptr;
    }
    setCancellable(false);

    if (m_cancelled) {
        setStatus(CancelledStatus);
        return;
    }

    if (exitStatus == QProcess::NormalExit && exitCode == 0) {
        setProgress(100);
        m_resource->markInstalled(role() != RemoveRole);
        setStatus(DoneStatus);
    } else {
        QString err = m_log.trimmed();
        if (err.size() > 700) {
            err = err.right(700);
        }
        if (exitCode == 126 || exitCode == 127) {
            err = i18n("Authentication cancelled or denied.");
        } else if (err.isEmpty()) {
            err = i18n("Local package operation failed (exit code %1).", exitCode);
        }
        Q_EMIT passiveMessage(err);
        setStatus(DoneWithErrorStatus);
    }
}

void LocalPackageTransaction::cancel()
{
    m_cancelled = true;
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->terminate();
    }
    setStatus(CancelledStatus);
}

#include "moc_LocalPackageTransaction.cpp"
