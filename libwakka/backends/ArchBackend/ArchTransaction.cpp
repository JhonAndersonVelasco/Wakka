/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#include "ArchTransaction.h"
#include "ArchBackend.h"
#include "ArchResource.h"
#include "libwakka_backend_arch_debug.h"

#include <KLocalizedString>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace
{
QStringList missingAurBuildDependencies(const QString &output)
{
    static const QRegularExpression heading(QStringLiteral("(?:Missing dependencies|Dependencias que faltan):"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression dependency(QStringLiteral(R"(^\s*(?:->|\*)\s*([A-Za-z0-9@._+-]+)\s*$)"));
    const auto match = heading.match(output);
    if (!match.hasMatch()) {
        return {};
    }

    QStringList packages;
    const QStringList lines = output.mid(match.capturedEnd()).split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (line.trimmed().startsWith(QStringLiteral("==>"))) {
            break;
        }
        const auto packageMatch = dependency.match(line);
        if (packageMatch.hasMatch()) {
            packages.append(packageMatch.captured(1));
        }
    }
    packages.removeDuplicates();
    return packages;
}

QString resolvePtyRunner()
{
    const QString installed = QStringLiteral("/usr/lib/wakka/wakka-pty-runner");
    if (QFile::exists(installed)) {
        return installed;
    }
    const QString localRunner = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../../helper/wakka-pty-runner"));
    return QFile::exists(localRunner) ? localRunner : installed;
}
} // namespace

ArchTransaction::ArchTransaction(ArchResource *app, Transaction::Role role, const AddonList &addons, ArchBackend *backend,
                                 const QString &localArchivePath, const QString &rollbackVersion)
    : Transaction(app, role, addons)
    , m_resource(app)
    , m_backend(backend)
    , m_localArchivePath(localArchivePath)
    , m_rollbackVersion(rollbackVersion)
{
    setCancellable(true);
    setStatus(QueuedStatus);
    QTimer::singleShot(0, this, &ArchTransaction::startOperation);
}

ArchTransaction::~ArchTransaction()
{
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->terminate();
        m_process->waitForFinished(1500);
    }
}

void ArchTransaction::startOperation()
{
    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);

    connect(m_process, &QProcess::readyReadStandardOutput, this, &ArchTransaction::handleReadyRead);
    connect(m_process, &QProcess::finished, this, &ArchTransaction::handleFinished);

    m_yayProgram = QStandardPaths::findExecutable(QStringLiteral("yay"));
    if (m_yayProgram.isEmpty()) {
        setStatus(DoneWithErrorStatus);
        Q_EMIT passiveMessage(i18n("yay is required to manage Arch Linux packages."));
        return;
    }
    m_yayBaseArgs = {QStringLiteral("--sudo"), QStringLiteral("/usr/lib/wakka/wakka-pkexec-pacman"),
                     QStringLiteral("--sudoflags"), QString(), QStringLiteral("--noconfirm")};
    const QString pkg = m_resource->packageName();
    const bool isAur = m_resource->isAur();
    if (role() == RemoveRole) {
        m_retryArgs = m_yayBaseArgs + QStringList{QStringLiteral("-R"), pkg};
    } else if (!m_localArchivePath.isEmpty()) {
        m_retryArgs = m_yayBaseArgs + QStringList{QStringLiteral("-U"), m_localArchivePath};
    } else if (isAur) {
        m_retryArgs = m_yayBaseArgs + QStringList{QStringLiteral("--needed"), QStringLiteral("-S"), pkg};
        for (const QString &addon : addons().addonsToInstall()) {
            m_retryArgs << addon;
        }
    } else if (m_resource->state() == AbstractResource::Upgradeable) {
        m_retryArgs = m_yayBaseArgs + QStringList{QStringLiteral("--needed"), QStringLiteral("-Syu"), pkg};
    } else {
        m_retryArgs = m_yayBaseArgs + QStringList{QStringLiteral("--needed"), QStringLiteral("-S"), pkg};
        for (const QString &addon : addons().addonsToInstall()) {
            m_retryArgs << addon;
        }
    }
    setStatus(DownloadingStatus);
    setProgress(5);
    qCInfo(LIBWAKKA_BACKEND_ARCH_LOG) << "Running ArchTransaction with yay:" << m_retryArgs;
    startYay(m_retryArgs);
}

void ArchTransaction::startYay(const QStringList &args)
{
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("TERM"), QStringLiteral("xterm-256color"));
    environment.remove(QStringLiteral("NO_COLOR"));
    m_process->setProcessEnvironment(environment);
    const QString runner = resolvePtyRunner();
    if (QFile::exists(runner)) {
        m_process->start(runner, QStringList{m_yayProgram} + args);
    } else {
        m_process->start(m_yayProgram, args);
    }
}

void ArchTransaction::handleReadyRead()
{
    if (!m_process) {
        return;
    }
    const QString chunk = QString::fromUtf8(m_process->readAllStandardOutput());
    m_collectedOutput += chunk;

    const QStringList lines = chunk.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    static const QRegularExpression pctRe(QStringLiteral(R"((\d{1,3})%)"));
    for (const QString &line : lines) {
        if (line.contains(u"installing"_s, Qt::CaseInsensitive) || line.contains(u"upgrading"_s, Qt::CaseInsensitive)
            || line.contains(u"removing"_s, Qt::CaseInsensitive) || line.contains(u"resolving dependencies"_s, Qt::CaseInsensitive)) {
            setStatus(CommittingStatus);
        }
        const auto match = pctRe.match(line);
        if (match.hasMatch()) {
            const int pct = qBound(5, match.captured(1).toInt(), 98);
            setProgress(pct);
        }
    }
}

void ArchTransaction::handleFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (m_installingAurBuildDependencies) {
        m_installingAurBuildDependencies = false;
        if (exitStatus == QProcess::NormalExit && exitCode == 0 && !m_cancelled) {
            m_collectedOutput.clear();
            startYay(m_retryArgs);
            return;
        }
        // Fall through to the normal error path with the dependency install output.
    } else if (!m_retriedAurBuildDependencies && role() != RemoveRole && m_resource->isAur()
               && exitStatus == QProcess::NormalExit && exitCode != 0) {
        const QStringList dependencies = missingAurBuildDependencies(m_collectedOutput);
        if (!dependencies.isEmpty()) {
            m_retriedAurBuildDependencies = true;
            m_installingAurBuildDependencies = true;
            m_collectedOutput.clear();
            Q_EMIT passiveMessage(i18n("Installing missing build dependencies: %1", dependencies.join(QStringLiteral(", "))));
            startYay(m_yayBaseArgs + QStringList{QStringLiteral("--needed"), QStringLiteral("-S")} + dependencies);
            return;
        }
    }

    setCancellable(false);
    if (m_cancelled) {
        setStatus(CancelledStatus);
        return;
    }

    if (exitStatus == QProcess::NormalExit && exitCode == 0) {
        setProgress(100);
        if (role() == RemoveRole) {
            m_resource->setInstalledState(false, QString());
        } else {
            const QString installedVersion = m_rollbackVersion.isEmpty() ? m_resource->availableVersion() : m_rollbackVersion;
            m_resource->setInstalledState(true, installedVersion);
        }
        m_backend->refreshInstalledPackage(m_resource->packageName());
        setStatus(DoneStatus);
    } else {
        QString errMsg = m_collectedOutput.trimmed();
        if (errMsg.size() > 800) {
            errMsg = errMsg.right(800);
        }
        if (exitCode == 126 || exitCode == 127) {
            errMsg = i18n("Authentication was cancelled or denied.");
        } else if (errMsg.isEmpty()) {
            errMsg = i18n("Operation failed for package %1 (exit code %2).", m_resource->packageName(), exitCode);
        }
        Q_EMIT passiveMessage(errMsg);
        setStatus(DoneWithErrorStatus);
    }
}

void ArchTransaction::cancel()
{
    m_cancelled = true;
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->terminate();
    }
    setStatus(CancelledStatus);
}

void ArchTransaction::proceed()
{
}

#include "moc_ArchTransaction.cpp"
