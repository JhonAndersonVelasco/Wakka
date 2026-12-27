/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#include "ArchUpdater.h"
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

using namespace Qt::StringLiterals;

namespace
{
QString formatUpgradeError(int exitCode, const QString &outputLog)
{
    if (exitCode == 126 || exitCode == 127) {
        return i18n("Authentication cancelled or denied.");
    }
    QString trimmed = outputLog.trimmed();
    constexpr int maxLen = 1500;
    if (trimmed.size() > maxLen) {
        trimmed = trimmed.right(maxLen);
        const int firstNewline = trimmed.indexOf(QLatin1Char('\n'));
        if (firstNewline >= 0 && firstNewline + 1 < trimmed.size()) {
            trimmed = trimmed.mid(firstNewline + 1);
        }
    }
    return trimmed;
}
} // namespace

ArchUpdater::ArchUpdater(ArchBackend *parent)
    : AbstractBackendUpdater(parent)
    , m_backend(parent)
{
    m_outputFlushTimer.setSingleShot(true);
    m_outputFlushTimer.setInterval(250);
    connect(&m_outputFlushTimer, &QTimer::timeout, this, &ArchUpdater::flushPartialOutput);
}

ArchUpdater::~ArchUpdater()
{
    m_outputFlushTimer.stop();
    m_isProgressing = false;
    m_waitingForProceed = false;
    if (m_process) {
        // QObject destruction can wait for a child QProcess to exit. Prevent
        // its finished signal from re-entering the updater while its backend
        // and resource model are being destroyed.
        disconnect(m_process, nullptr, this, nullptr);
    }
    if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->terminate();
        if (!m_process->waitForFinished(1500)) {
            m_process->kill();
            m_process->waitForFinished(1500);
        }
    }
}

void ArchUpdater::prepare()
{
    refreshUpgradeableList();
    m_toUpgrade = m_allUpgradeable;
}

void ArchUpdater::refreshUpgradeableList()
{
    m_allUpgradeable.clear();
    const auto all = m_backend->allResources();
    for (ArchResource *res : all) {
        if (res->state() == AbstractResource::Upgradeable) {
            m_allUpgradeable.insert(res);
        }
    }
    if (m_toUpgrade.isEmpty()) {
        m_toUpgrade = m_allUpgradeable;
    } else {
        m_toUpgrade.intersect(m_allUpgradeable);
    }
}

bool ArchUpdater::hasUpdates() const
{
    return !m_allUpgradeable.isEmpty();
}

qreal ArchUpdater::progress() const
{
    return m_progress;
}

void ArchUpdater::removeResources(const QList<AbstractResource *> &apps)
{
    for (AbstractResource *app : apps) {
        m_toUpgrade.remove(app);
    }
}

void ArchUpdater::addResources(const QList<AbstractResource *> &apps)
{
    for (AbstractResource *app : apps) {
        if (m_allUpgradeable.contains(app)) {
            m_toUpgrade.insert(app);
        }
    }
}

QList<AbstractResource *> ArchUpdater::toUpdate() const
{
    return m_toUpgrade.values();
}

QDateTime ArchUpdater::lastUpdate() const
{
    return m_lastUpdate;
}

bool ArchUpdater::isCancelable() const
{
    return m_isProgressing;
}

bool ArchUpdater::isProgressing() const
{
    return m_isProgressing;
}

bool ArchUpdater::isMarked(AbstractResource *res) const
{
    return m_toUpgrade.contains(res);
}

double ArchUpdater::updateSize() const
{
    double total = 0;
    for (AbstractResource *res : m_toUpgrade) {
        total += static_cast<double>(res->size());
    }
    return total;
}

quint64 ArchUpdater::downloadSpeed() const
{
    return 0;
}

bool ArchUpdater::isFetchingUpdates() const
{
    return m_isFetching;
}

void ArchUpdater::setFetchingUpdates(bool fetching)
{
    if (m_isFetching != fetching) {
        m_isFetching = fetching;
        Q_EMIT fetchingChanged();
    }
}

void ArchUpdater::start()
{
    if (m_isProgressing || m_toUpgrade.isEmpty()) {
        return;
    }

    m_cancelled = false;
    m_waitingForProceed = false;
    m_outputLog.clear();
    m_lineBuffer.clear();
    m_hasRepoUpdates = false;
    m_hasAurUpdates = false;

    for (AbstractResource *res : std::as_const(m_toUpgrade)) {
        auto *archRes = qobject_cast<ArchResource *>(res);
        if (archRes && archRes->isAur()) {
            m_hasAurUpdates = true;
        } else {
            m_hasRepoUpdates = true;
        }
    }

    m_isProgressing = true;
    m_progress = 5.0;
    setErrorMessage(QString());
    Q_EMIT progressingChanged(true);
    Q_EMIT cancelableChanged(true);
    Q_EMIT progressChanged(m_progress);
    Q_EMIT statusMessageChanged(i18n("Updating Arch Linux system packages…"));

    if (m_hasRepoUpdates) {
        m_process = new QProcess(this);
        m_process->setProcessChannelMode(QProcess::MergedChannels);
        connect(m_process, &QProcess::readyReadStandardOutput, this, &ArchUpdater::onProcessOutput);
        connect(m_process, &QProcess::finished, this, &ArchUpdater::onRepoUpgradeFinished);
        QString upgradeWrapper = QStringLiteral("/usr/lib/wakka/wakka-helper-upgrade");
        QStringList args;
        if (QFile::exists(upgradeWrapper)) {
            args << upgradeWrapper;
        } else {
            const QString localPy = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../../helper/wakka_helper.py"));
            if (QFile::exists(localPy)) {
                args << QStringLiteral("/usr/bin/python3") << localPy << QStringLiteral("upgrade");
            } else {
                args << upgradeWrapper;
            }
        }
        args << QStringLiteral("--interactive");
        m_process->start(QStringLiteral("/usr/bin/pkexec"), args);
    } else if (m_hasAurUpdates) {
        startAurUpgradePhase();
    } else {
        finishAll(true);
    }
}

void ArchUpdater::onProcessOutput()
{
    if (!m_process) {
        return;
    }
    m_lineBuffer += QString::fromUtf8(m_process->readAllStandardOutput());
    m_lineBuffer.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    m_lineBuffer.replace(QRegularExpression(QStringLiteral("\\x1B\\[[0-?]*[ -/]*[@-~]")), QString());
    m_lineBuffer.replace(QRegularExpression(QStringLiteral("\\x1B\\][^\\x07]*(?:\\x07|\\x1B\\\\)")), QString());
    int nlIdx = -1;
    while ((nlIdx = m_lineBuffer.indexOf(QLatin1Char('\n'))) >= 0) {
        const QString line = m_lineBuffer.left(nlIdx);
        m_lineBuffer.remove(0, nlIdx + 1);
        processOutputLine(line);
    }
    if (!m_lineBuffer.isEmpty()) {
        m_outputFlushTimer.start();
    }
}

void ArchUpdater::flushPartialOutput()
{
    if (m_lineBuffer.isEmpty()) {
        return;
    }
    const QString line = m_lineBuffer;
    m_lineBuffer.clear();
    processOutputLine(line);
}

void ArchUpdater::processOutputLine(const QString &rawLine)
{
    static const QRegularExpression pctRe(QStringLiteral(R"((\d{1,3})%)"));
    const QString trimmed = rawLine.trimmed();
    if (trimmed.isEmpty()) {
        return;
    }

    if (trimmed.startsWith(u"JAV_PROMPT:"_s)) {
        const QString prompt = trimmed.mid(11).trimmed();
        m_outputLog += prompt + QLatin1Char('\n');
        m_waitingForProceed = true;
        Q_EMIT statusDetailChanged(prompt);
        Q_EMIT proceedRequest(
            i18n("Confirmación requerida"),
            QStringLiteral("%1<br/><br/><i>%2</i>")
                .arg(prompt.toHtmlEscaped(),
                     i18n("Pulsa «Continuar» para aceptar (Sí) o «Cancelar» para rechazar y detener la actualización.")));
        return;
    }

    m_outputLog += trimmed + QLatin1Char('\n');
    Q_EMIT statusDetailChanged(trimmed);
    Q_EMIT statusMessageChanged(trimmed);
    const auto m = pctRe.match(trimmed);
    if (m.hasMatch()) {
        const qreal raw = m.captured(1).toDouble();
        m_progress = qBound(5.0, m_hasAurUpdates ? (raw * 0.6) : (raw * 0.95), 95.0);
        Q_EMIT progressChanged(m_progress);
    }
}

void ArchUpdater::onRepoUpgradeFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    m_outputFlushTimer.stop();
    flushPartialOutput();
    m_waitingForProceed = false;
    m_process->deleteLater();
    m_process = nullptr;

    if (m_cancelled) {
        finishAll(false, i18n("Update cancelled."));
        return;
    }

    if (exitStatus != QProcess::NormalExit || exitCode != 0) {
        finishAll(false, formatUpgradeError(exitCode, m_outputLog));
        return;
    }

    if (m_hasAurUpdates) {
        startAurUpgradePhase();
    } else {
        finishAll(true);
    }
}

void ArchUpdater::startAurUpgradePhase()
{
    m_lineBuffer.clear();
    m_waitingForProceed = false;
    QStringList aurPackages;
    for (AbstractResource *resource : std::as_const(m_toUpgrade)) {
        const auto *archResource = qobject_cast<ArchResource *>(resource);
        if (archResource && archResource->isAur()) {
            aurPackages.append(archResource->packageName());
        }
    }
    aurPackages.removeDuplicates();
    if (aurPackages.isEmpty()) {
        finishAll(true);
        return;
    }

    QString aurHelper = QStandardPaths::findExecutable(QStringLiteral("yay"));
    if (aurHelper.isEmpty()) {
        aurHelper = QStandardPaths::findExecutable(QStringLiteral("paru"));
    }
    if (aurHelper.isEmpty()) {
        finishAll(false, i18n("No AUR helper (yay or paru) found for AUR updates."));
        return;
    }

    Q_EMIT statusMessageChanged(i18n("Updating AUR packages…"));
    m_progress = m_hasRepoUpdates ? 65.0 : 10.0;
    Q_EMIT progressChanged(m_progress);

    m_process = new QProcess(this);
    m_process->setProcessChannelMode(QProcess::MergedChannels);
    QProcessEnvironment buildEnvironment = QProcessEnvironment::systemEnvironment();
    // AUR packages may compile large Rust crates. Keep some parallelism while
    // avoiding Cargo's default of using every logical CPU, which exhausted RAM.
    buildEnvironment.insert(QStringLiteral("CARGO_BUILD_JOBS"), QStringLiteral("2"));
    buildEnvironment.insert(QStringLiteral("CARGO_INCREMENTAL"), QStringLiteral("0"));
    buildEnvironment.insert(QStringLiteral("MAKEFLAGS"), QStringLiteral("-j2"));
    m_process->setProcessEnvironment(buildEnvironment);
    connect(m_process, &QProcess::readyReadStandardOutput, this, &ArchUpdater::onProcessOutput);
    connect(m_process, &QProcess::finished, this, &ArchUpdater::onAurUpgradeFinished);
    connect(m_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || !m_process) {
            return;
        }
        const QString errorString = m_process->errorString();
        m_process->deleteLater();
        m_process = nullptr;
        finishAll(false, i18n("Could not start the AUR helper: %1", errorString));
    });
    QStringList aurArgs{QStringLiteral("--sudo"),
                        QStringLiteral("/usr/lib/wakka/wakka-pkexec-pacman"),
                        QStringLiteral("--answerupgrade"),
                        QStringLiteral("None"),
                        QStringLiteral("--answerclean"),
                        QStringLiteral("None"),
                        QStringLiteral("--answerdiff"),
                        QStringLiteral("None"),
                        QStringLiteral("--answeredit"),
                        QStringLiteral("None"),
                        QStringLiteral("--noconfirm"),
                        QStringLiteral("--needed"),
                        QStringLiteral("-S")};
    aurArgs += aurPackages;
    QString ptyRunner = QStringLiteral("/usr/lib/wakka/wakka-pty-runner");
    if (!QFile::exists(ptyRunner)) {
        const QString localRunner = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../../helper/wakka-pty-runner"));
        if (QFile::exists(localRunner)) {
            ptyRunner = localRunner;
        }
    }
    if (QFile::exists(ptyRunner)) {
        QStringList runnerArgs{aurHelper};
        runnerArgs += aurArgs;
        m_process->start(ptyRunner, runnerArgs);
    } else {
        m_process->start(aurHelper, aurArgs);
    }
}

void ArchUpdater::onAurUpgradeFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    m_outputFlushTimer.stop();
    flushPartialOutput();
    m_waitingForProceed = false;
    m_process->deleteLater();
    m_process = nullptr;

    if (m_cancelled) {
        finishAll(false, i18n("Update cancelled."));
        return;
    }

    if (exitStatus != QProcess::NormalExit || exitCode != 0) {
        finishAll(false, formatUpgradeError(exitCode, m_outputLog));
        return;
    }
    finishAll(true);
}

void ArchUpdater::finishAll(bool success, const QString &error)
{
    m_outputFlushTimer.stop();
    m_isProgressing = false;
    m_waitingForProceed = false;
    m_lineBuffer.clear();
    Q_EMIT cancelableChanged(false);

    if (success) {
        m_lastUpdate = QDateTime::currentDateTimeUtc();
        m_progress = 100.0;
        Q_EMIT progressChanged(100.0);
        for (AbstractResource *res : std::as_const(m_toUpgrade)) {
            if (auto *archRes = qobject_cast<ArchResource *>(res)) {
                archRes->setInstalledState(true, archRes->availableVersion());
                Q_EMIT resourceProgressed(res, 100.0, Done);
            }
        }
        m_backend->refreshUpdateCount();
        m_toUpgrade.clear();
        m_allUpgradeable.clear();
    } else {
        setErrorMessage(error);
        Q_EMIT distroErrorMessage(error);
        Q_EMIT m_backend->passiveMessage(QStringLiteral("JAV_NOTIFY_ERROR:") + error);
    }

    // Notify the page only after the updater's list reflects the completed
    // transaction. Otherwise it can prepare a stale list while the database
    // reload starts in the background.
    Q_EMIT progressingChanged(false);

    if (success) {
        m_backend->reloadDatabase();
    }
}

void ArchUpdater::proceed()
{
    if (m_waitingForProceed && m_process && m_process->state() == QProcess::Running) {
        m_waitingForProceed = false;
        m_process->write("y\n");
    }
}

void ArchUpdater::cancel()
{
    m_cancelled = true;
    if (m_waitingForProceed && m_process && m_process->state() == QProcess::Running) {
        m_waitingForProceed = false;
        m_process->write("n\n");
        m_process->closeWriteChannel();
    } else if (m_process && m_process->state() != QProcess::NotRunning) {
        m_process->terminate();
    }
}

#include "moc_ArchUpdater.cpp"
