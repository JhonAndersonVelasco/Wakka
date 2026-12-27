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

QStringList resolveArchHelperCmd()
{
    const QString installed = QStringLiteral("/usr/lib/wakka/wakka-helper");
    if (QFile::exists(installed)) {
        return {installed};
    }
    const QString localPy = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../../helper/wakka_helper.py"));
    if (QFile::exists(localPy)) {
        return {QStringLiteral("/usr/bin/python3"), localPy};
    }
    return {installed};
}
} // namespace

ArchTransaction::ArchTransaction(ArchResource *app, Transaction::Role role, const AddonList &addons, ArchBackend *backend)
    : Transaction(app, role, addons)
    , m_resource(app)
    , m_backend(backend)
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

    QString program;
    QStringList args;

    const QString pkg = m_resource->packageName();
    const bool isAur = m_resource->isAur();

    if (role() == RemoveRole) {
        program = QStringLiteral("/usr/bin/pkexec");
        args = resolveArchHelperCmd() << QStringLiteral("remove") << pkg;
    } else if (isAur) {
        QString aurHelper = QStandardPaths::findExecutable(QStringLiteral("yay"));
        if (aurHelper.isEmpty()) {
            aurHelper = QStandardPaths::findExecutable(QStringLiteral("paru"));
        }
        if (aurHelper.isEmpty()) {
            setStatus(DoneWithErrorStatus);
            Q_EMIT passiveMessage(i18n("No AUR helper (yay or paru) was found on the system."));
            return;
        }
        program = aurHelper;
        args << QStringLiteral("--sudo") << QStringLiteral("/usr/lib/wakka/wakka-pkexec-pacman")
             << QStringLiteral("--sudoflags") << QString()
             << QStringLiteral("--noconfirm")
             << QStringLiteral("-S") << pkg;
        for (const QString &addon : addons().addonsToInstall()) {
            args << addon;
        }
        m_aurHelperProgram = program;
        m_aurHelperArgs = args;
    } else if (m_resource->state() == AbstractResource::Upgradeable) {
        program = QStringLiteral("/usr/bin/pkexec");
        args = resolveArchHelperCmd() << QStringLiteral("upgrade") << pkg;
    } else {
        program = QStringLiteral("/usr/bin/pkexec");
        args = resolveArchHelperCmd() << QStringLiteral("install") << pkg;
        for (const QString &addon : addons().addonsToInstall()) {
            args << addon;
        }
    }

    setStatus(DownloadingStatus);
    setProgress(5);
    qCInfo(LIBWAKKA_BACKEND_ARCH_LOG) << "Running ArchTransaction:" << program << args;
    m_process->start(program, args);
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
            m_process->start(m_aurHelperProgram, m_aurHelperArgs);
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
            m_process->start(QStringLiteral("/usr/bin/pkexec"), resolveArchHelperCmd() << QStringLiteral("install") << dependencies);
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
            m_resource->setInstalledState(true, m_resource->availableVersion());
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
