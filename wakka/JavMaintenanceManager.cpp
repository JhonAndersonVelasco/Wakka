/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#include "JavMaintenanceManager.h"

#include <KLocalizedString>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QtConcurrentRun>
#include <cmath>

using namespace Qt::StringLiterals;

namespace
{
qint64 dirSizeAndCount(const QString &path, int &fileCount)
{
    qint64 total = 0;
    QFileInfo rootInfo(path);
    if (!rootInfo.exists()) {
        return 0;
    }
    if (rootInfo.isFile()) {
        ++fileCount;
        return rootInfo.size();
    }
    QDirIterator it(path, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        total += it.fileInfo().size();
        ++fileCount;
    }
    return total;
}

void removeDirContents(const QString &path, qint64 &freedBytes)
{
    QDir dir(path);
    if (!dir.exists()) {
        return;
    }
    const auto entries = dir.entryInfoList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    for (const QFileInfo &fi : entries) {
        if (fi.isDir() && !fi.isSymLink()) {
            int dummy = 0;
            freedBytes += dirSizeAndCount(fi.absoluteFilePath(), dummy);
            QDir(fi.absoluteFilePath()).removeRecursively();
        } else {
            freedBytes += fi.size();
            QFile::remove(fi.absoluteFilePath());
        }
    }
}

QStringList findBrowserCacheDirs(const QString &pattern)
{
    QStringList dirs;
    const QString home = QDir::homePath();
    if (pattern == u"firefox"_s) {
        QDir ffDir(home + QStringLiteral("/.cache/mozilla/firefox"));
        for (const QFileInfo &fi : ffDir.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QString c2 = fi.absoluteFilePath() + QStringLiteral("/cache2");
            if (QDir(c2).exists()) {
                dirs.append(c2);
            }
        }
    } else if (pattern == u"chromium"_s) {
        const QStringList candidates = {
            home + QStringLiteral("/.cache/chromium"),
            home + QStringLiteral("/.cache/google-chrome"),
            home + QStringLiteral("/.cache/BraveSoftware"),
            home + QStringLiteral("/.cache/vivaldi"),
        };
        for (const QString &c : candidates) {
            if (QDir(c).exists()) {
                dirs.append(c);
            }
        }
    }
    return dirs;
}
} // namespace

JavMaintenanceManager::JavMaintenanceManager(QObject *parent)
    : QObject(parent)
{
    initCleanerCatalog();
    refreshMalwareDbStatus();
    refreshQuarantine();
    loadSchedules();
    refreshScheduleStatus();
    refreshPacmanRepositories();
}

JavMaintenanceManager::~JavMaintenanceManager()
{
    if (m_malwareProc && m_malwareProc->state() != QProcess::NotRunning) {
        m_malwareProc->terminate();
        m_malwareProc->waitForFinished(1000);
    }
    if (m_systemConfigProc && m_systemConfigProc->state() != QProcess::NotRunning) {
        m_systemConfigProc->terminate();
        m_systemConfigProc->waitForFinished(1000);
    }
}

QString JavMaintenanceManager::formatBytes(qint64 bytes) const
{
    if (bytes < 1024) {
        return i18n("%1 B", bytes);
    }
    const double kb = bytes / 1024.0;
    if (kb < 1024.0) {
        return i18n("%1 KiB", QString::number(kb, 'f', 1));
    }
    const double mb = kb / 1024.0;
    if (mb < 1024.0) {
        return i18n("%1 MiB", QString::number(mb, 'f', 1));
    }
    const double gb = mb / 1024.0;
    return i18n("%1 GiB", QString::number(gb, 'f', 2));
}

void JavMaintenanceManager::initCleanerCatalog()
{
    auto makeItem = [](const QString &id, const QString &cat, const QString &name, const QString &desc, bool enabled, bool needsRoot) {
        QVariantMap m;
        m.insert(QStringLiteral("id"), id);
        m.insert(QStringLiteral("category"), cat);
        m.insert(QStringLiteral("name"), name);
        m.insert(QStringLiteral("description"), desc);
        m.insert(QStringLiteral("enabled"), enabled);
        m.insert(QStringLiteral("needsRoot"), needsRoot);
        m.insert(QStringLiteral("bytes"), 0);
        m.insert(QStringLiteral("fileCount"), 0);
        return m;
    };

    m_cleanerItems = {
        makeItem(QStringLiteral("trash"), i18n("Usuario"), i18n("Papelera de reciclaje"), i18n("Archivos eliminados en ~/.local/share/Trash"), true, false),
        makeItem(QStringLiteral("thumbnails"), i18n("Usuario"), i18n("Caché de miniaturas"), i18n("Miniaturas de imágenes y vídeos generadas por KDE"), true, false),
        makeItem(QStringLiteral("kde_cache"), i18n("Usuario"), i18n("Caché de KDE / Plasma"), i18n("Cachés temporales de iconos, QML y shaders de Plasma"), true, false),
        makeItem(QStringLiteral("install_cache"), i18n("Instalaciones"), i18n("Caché de instalaciones"), i18n("Archivos de compilación de yay y paquetes de Pacman, según la retención configurada"), true, true),
        makeItem(QStringLiteral("browser_cache"), i18n("Navegadores"), i18n("Caché de navegadores"), i18n("Caché temporal de Firefox, Chromium, Chrome, Brave, Vivaldi y otros navegadores"), true, false),
        makeItem(QStringLiteral("journal"), i18n("Sistema"), i18n("Registros de Systemd (Journal)"), i18n("Reduce los logs del sistema a un máximo de 50 MiB"), true, true),
        makeItem(QStringLiteral("var_tmp"), i18n("Sistema"), i18n("Archivos temporales (/var/tmp)"), i18n("Archivos temporales del sistema con más de 24 horas"), true, true),
        makeItem(QStringLiteral("coredump"), i18n("Sistema"), i18n("Volcados de errores (Coredumps)"), i18n("Registros de fallos en /var/lib/systemd/coredump"), true, true),
        makeItem(QStringLiteral("orphans"), i18n("Sistema"), i18n("Paquetes huérfanos"), i18n("Dependencias instaladas que ya no requiere ningún paquete"), true, true),
    };
    Q_EMIT cleanerItemsChanged();
}

void JavMaintenanceManager::setCleanerItemEnabled(const QString &id, bool enabled)
{
    for (int i = 0; i < m_cleanerItems.size(); ++i) {
        QVariantMap item = m_cleanerItems[i].toMap();
        if (item.value(u"id"_s).toString() == id) {
            item.insert(QStringLiteral("enabled"), enabled);
            m_cleanerItems[i] = item;
            recalculateCleanerTotals();
            Q_EMIT cleanerItemsChanged();
            return;
        }
    }
}

void JavMaintenanceManager::recalculateCleanerTotals()
{
    qint64 userTotal = 0;
    qint64 adminTotal = 0;
    for (const QVariant &v : std::as_const(m_cleanerItems)) {
        const QVariantMap m = v.toMap();
        if (m.value(u"enabled"_s).toBool()) {
            const qint64 b = m.value(u"bytes"_s).toLongLong();
            if (m.contains(u"userBytes"_s) || m.contains(u"adminBytes"_s)) {
                userTotal += m.value(u"userBytes"_s).toLongLong();
                adminTotal += m.value(u"adminBytes"_s).toLongLong();
            } else if (m.value(u"needsRoot"_s).toBool()) {
                adminTotal += b;
            } else {
                userTotal += b;
            }
        }
    }
    m_cleanerUserBytes = userTotal;
    m_cleanerAdminBytes = adminTotal;
}

QStringList JavMaintenanceManager::resolveHelperCommand(bool backgroundMode)
{
    const QString installedBg = QStringLiteral("/usr/lib/wakka/wakka-helper-bg");
    const QString installedMain = QStringLiteral("/usr/lib/wakka/wakka-helper");
    if (backgroundMode && QFile::exists(installedBg)) {
        return {installedBg};
    }
    if (!backgroundMode && QFile::exists(installedMain)) {
        return {installedMain};
    }
    const QString localPy = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../../helper/wakka_helper.py"));
    if (QFile::exists(localPy)) {
        return {QStringLiteral("/usr/bin/python3"), localPy};
    }
    return {backgroundMode ? installedBg : installedMain};
}

void JavMaintenanceManager::analyzeCleanup(int previousVersionsToKeep)
{
    if (m_cleanerBusy) {
        return;
    }
    m_cleanerBusy = true;
    m_cleanerStatusText = i18n("Analizando almacenamiento (usuario y administrador)…");
    Q_EMIT cleanerBusyChanged();
    Q_EMIT cleanerStatusTextChanged();

    const QVariantList snapshot = m_cleanerItems;
    const QStringList bgHelperCmd = resolveHelperCommand(true);
    const int keepTotal = qBound(1, previousVersionsToKeep + 1, 4);
    auto *watcher = new QFutureWatcher<QVariantList>(this);
    connect(watcher, &QFutureWatcher<QVariantList>::finished, this, [this, watcher]() {
        m_cleanerItems = watcher->result();
        watcher->deleteLater();
        recalculateCleanerTotals();
        m_cleanerBusy = false;
        m_cleanerStatusText = i18n("Usuario: %1  •  Admin: %2  •  Total: %3",
                                   formatBytes(m_cleanerUserBytes),
                                   formatBytes(m_cleanerAdminBytes),
                                   formatBytes(cleanerTotalReclaimableBytes()));
        Q_EMIT cleanerItemsChanged();
        Q_EMIT cleanerBusyChanged();
        Q_EMIT cleanerStatusTextChanged();
    });

    watcher->setFuture(QtConcurrent::run([snapshot, bgHelperCmd, keepTotal]() -> QVariantList {
        const QString home = QDir::homePath();

        // Only query root helper during analysis when the passwordless Polkit rule is installed
        QJsonObject adminReport;
        if (QFile::exists(QStringLiteral("/usr/lib/wakka/wakka-helper-bg"))
            && QFile::exists(QStringLiteral("/usr/share/polkit-1/rules.d/50-wakka.rules"))) {
            QStringList args = bgHelperCmd;
            args << QStringLiteral("analyze-system") << QStringLiteral("--keep") << QString::number(keepTotal);
            QProcess hp;
            hp.start(QStringLiteral("/usr/bin/pkexec"), args);
            if (hp.waitForFinished(20000) && hp.exitCode() == 0) {
                adminReport = QJsonDocument::fromJson(hp.readAllStandardOutput()).object();
            }
        }

        QVariantList updated;
        for (const QVariant &v : snapshot) {
            QVariantMap m = v.toMap();
            const QString id = m.value(u"id"_s).toString();
            qint64 bytes = 0;
            int files = 0;

            if (id == u"trash"_s) {
                bytes = dirSizeAndCount(home + QStringLiteral("/.local/share/Trash"), files);
            } else if (id == u"thumbnails"_s) {
                bytes = dirSizeAndCount(home + QStringLiteral("/.cache/thumbnails"), files);
            } else if (id == u"kde_cache"_s) {
                QDir cacheDir(home + QStringLiteral("/.cache"));
                for (const QFileInfo &fi : cacheDir.entryInfoList(QStringList{QStringLiteral("plasma*"), QStringLiteral("kio*"), QStringLiteral("ksycoca*"), QStringLiteral("qtshadercache*")}, QDir::AllEntries)) {
                    bytes += dirSizeAndCount(fi.absoluteFilePath(), files);
                }
            } else if (id == u"browser_cache"_s) {
                for (const QString &browser : {QStringLiteral("firefox"), QStringLiteral("chromium")}) {
                    for (const QString &d : findBrowserCacheDirs(browser)) {
                        bytes += dirSizeAndCount(d, files);
                    }
                }
            } else if (id == u"install_cache"_s) {
                qint64 userBytes = 0;
                int userFiles = 0;
                userBytes += dirSizeAndCount(home + QStringLiteral("/.cache/yay"), userFiles);
                userBytes += dirSizeAndCount(home + QStringLiteral("/.cache/paru"), userFiles);

                qint64 adminBytes = 0;
                int adminFiles = 0;
                if (adminReport.contains(QStringLiteral("paccache"))) {
                    const QJsonObject entry = adminReport.value(QStringLiteral("paccache")).toObject();
                    adminBytes = static_cast<qint64>(entry.value(u"bytes"_s).toDouble());
                    adminFiles = entry.value(u"fileCount"_s).toInt();
                } else {
                    QProcess p;
                    p.start(QStringLiteral("/usr/bin/paccache"), {QStringLiteral("-d"), QStringLiteral("-k"), QString::number(keepTotal)});
                    if (p.waitForFinished(5000)) {
                        const QString out = QString::fromUtf8(p.readAllStandardOutput());
                        static const QRegularExpression re(QStringLiteral(R"((\d+)\s+candidate packages.*disk space saved:\s*([\d.]+)\s*(\w+))"), QRegularExpression::CaseInsensitiveOption);
                        const auto match = re.match(out);
                        if (match.hasMatch()) {
                            adminFiles = match.captured(1).toInt();
                            const double val = match.captured(2).toDouble();
                            const QString unit = match.captured(3).toLower();
                            if (unit.startsWith(u"g"_s)) adminBytes = static_cast<qint64>(val * 1024 * 1024 * 1024);
                            else if (unit.startsWith(u"m"_s)) adminBytes = static_cast<qint64>(val * 1024 * 1024);
                            else if (unit.startsWith(u"k"_s)) adminBytes = static_cast<qint64>(val * 1024);
                        }
                    }
                }
                m.insert(QStringLiteral("userBytes"), userBytes);
                m.insert(QStringLiteral("adminBytes"), adminBytes);
                bytes = userBytes + adminBytes;
                files = userFiles + adminFiles;
            } else if (adminReport.contains(id)) {
                const QJsonObject entry = adminReport.value(id).toObject();
                bytes = static_cast<qint64>(entry.value(u"bytes"_s).toDouble());
                files = entry.value(u"fileCount"_s).toInt();
            } else if (id == u"var_tmp"_s) {
                bytes = dirSizeAndCount(QStringLiteral("/var/tmp"), files);
            } else if (id == u"coredump"_s) {
                bytes = dirSizeAndCount(QStringLiteral("/var/lib/systemd/coredump"), files);
            } else if (id == u"orphans"_s) {
                QProcess p;
                p.start(QStringLiteral("/usr/bin/pacman"), {QStringLiteral("-Qdtq")});
                if (p.waitForFinished(4000)) {
                    files = QString::fromUtf8(p.readAllStandardOutput()).split(QLatin1Char('\n'), Qt::SkipEmptyParts).size();
                }
            } else if (id == u"journal"_s) {
                QProcess p;
                p.start(QStringLiteral("/usr/bin/journalctl"), {QStringLiteral("--disk-usage")});
                if (p.waitForFinished(4000)) {
                    const QString out = QString::fromUtf8(p.readAllStandardOutput());
                    static const QRegularExpression jre(QStringLiteral(R"(([\d.]+)([GMK]))"));
                    const auto jm = jre.match(out);
                    if (jm.hasMatch()) {
                        const double v2 = jm.captured(1).toDouble();
                        const QString u = jm.captured(2);
                        const qint64 cur = u == u"G"_s ? qint64(v2 * 1024 * 1024 * 1024) : (u == u"M"_s ? qint64(v2 * 1024 * 1024) : qint64(v2 * 1024));
                        bytes = qMax<qint64>(0, cur - 50LL * 1024 * 1024);
                    }
                }
            }

            m.insert(QStringLiteral("bytes"), bytes);
            m.insert(QStringLiteral("fileCount"), files);
            updated.append(m);
        }
        return updated;
    }));
}

void JavMaintenanceManager::runCleanup(int previousVersionsToKeep)
{
    if (m_cleanerBusy) {
        return;
    }
    m_cleanerBusy = true;
    m_cleanerStatusText = i18n("Ejecutando limpieza profunda…");
    Q_EMIT cleanerBusyChanged();
    Q_EMIT cleanerStatusTextChanged();

    struct CleanResult {
        qint64 userFreed = 0;
        qint64 adminFreed = 0;
        QJsonObject postAnalysis;
        QString error;
    };

    const QVariantList snapshot = m_cleanerItems;
    const QStringList mainHelperCmd = resolveHelperCommand(false);
    const int keepTotal = qBound(1, previousVersionsToKeep + 1, 4);
    auto *watcher = new QFutureWatcher<CleanResult>(this);
    connect(watcher, &QFutureWatcher<CleanResult>::finished, this, [this, watcher]() {
        const CleanResult res = watcher->result();
        watcher->deleteLater();
        m_cleanerBusy = false;
        Q_EMIT cleanerBusyChanged();
        if (res.error.isEmpty()) {
            // Update user items locally and admin items from single-pass postAnalysis without any extra pkexec prompt
            const QString home = QDir::homePath();
            for (int i = 0; i < m_cleanerItems.size(); ++i) {
                QVariantMap m = m_cleanerItems[i].toMap();
                const QString id = m.value(u"id"_s).toString();
                if (id == u"install_cache"_s) {
                    qint64 adminBytes = 0;
                    int adminFiles = 0;
                    if (res.postAnalysis.contains(QStringLiteral("paccache"))) {
                        const QJsonObject entry = res.postAnalysis.value(QStringLiteral("paccache")).toObject();
                        adminBytes = static_cast<qint64>(entry.value(u"bytes"_s).toDouble());
                        adminFiles = entry.value(u"fileCount"_s).toInt();
                    }
                    m.insert(QStringLiteral("userBytes"), 0);
                    m.insert(QStringLiteral("adminBytes"), adminBytes);
                    m.insert(QStringLiteral("bytes"), adminBytes);
                    m.insert(QStringLiteral("fileCount"), adminFiles);
                } else if (res.postAnalysis.contains(id)) {
                    const QJsonObject entry = res.postAnalysis.value(id).toObject();
                    m.insert(QStringLiteral("bytes"), static_cast<qint64>(entry.value(u"bytes"_s).toDouble()));
                    m.insert(QStringLiteral("fileCount"), entry.value(u"fileCount"_s).toInt());
                } else if (!m.value(u"needsRoot"_s).toBool()) {
                    qint64 bytes = 0;
                    int files = 0;
                    if (id == u"trash"_s) {
                        bytes = dirSizeAndCount(home + QStringLiteral("/.local/share/Trash"), files);
                    } else if (id == u"thumbnails"_s) {
                        bytes = dirSizeAndCount(home + QStringLiteral("/.cache/thumbnails"), files);
                    } else if (id == u"kde_cache"_s) {
                        QDir cacheDir(home + QStringLiteral("/.cache"));
                        for (const QFileInfo &fi : cacheDir.entryInfoList(QStringList{QStringLiteral("plasma*"), QStringLiteral("kio*"), QStringLiteral("ksycoca*"), QStringLiteral("qtshadercache*")}, QDir::AllEntries)) {
                            bytes += dirSizeAndCount(fi.absoluteFilePath(), files);
                        }
                    } else if (id == u"browser_cache"_s) {
                        for (const QString &browser : {QStringLiteral("firefox"), QStringLiteral("chromium")}) {
                            for (const QString &d : findBrowserCacheDirs(browser)) {
                                bytes += dirSizeAndCount(d, files);
                            }
                        }
                    }
                    m.insert(QStringLiteral("bytes"), bytes);
                    m.insert(QStringLiteral("fileCount"), files);
                }
                m_cleanerItems[i] = m;
            }
            recalculateCleanerTotals();
            Q_EMIT cleanerItemsChanged();

            m_cleanerStatusText = i18n("Limpieza completada — Usuario: %1 • Admin: %2 • Total: %3",
                                       formatBytes(res.userFreed),
                                       formatBytes(res.adminFreed),
                                       formatBytes(res.userFreed + res.adminFreed));
            Q_EMIT cleanerStatusTextChanged();
            Q_EMIT operationCompleted(i18n("Limpieza completada"), m_cleanerStatusText);
        } else {
            m_cleanerStatusText = i18n("Error durante la limpieza: %1", res.error);
            Q_EMIT cleanerStatusTextChanged();
            Q_EMIT operationError(i18n("Error en limpieza"), res.error);
        }
    });

    watcher->setFuture(QtConcurrent::run([snapshot, mainHelperCmd, keepTotal]() -> CleanResult {
        const QString home = QDir::homePath();
        CleanResult out;
        QStringList systemTargets;

        for (const QVariant &v : snapshot) {
            const QVariantMap m = v.toMap();
            if (!m.value(u"enabled"_s).toBool()) {
                continue;
            }
            const QString id = m.value(u"id"_s).toString();
            if (id == u"install_cache"_s) {
                removeDirContents(home + QStringLiteral("/.cache/yay"), out.userFreed);
                removeDirContents(home + QStringLiteral("/.cache/paru"), out.userFreed);
                systemTargets.append(QStringLiteral("paccache"));
                continue;
            }
            if (m.value(u"needsRoot"_s).toBool()) {
                systemTargets.append(id);
                continue;
            }

            if (id == u"trash"_s) {
                removeDirContents(home + QStringLiteral("/.local/share/Trash/files"), out.userFreed);
                removeDirContents(home + QStringLiteral("/.local/share/Trash/info"), out.userFreed);
            } else if (id == u"thumbnails"_s) {
                removeDirContents(home + QStringLiteral("/.cache/thumbnails"), out.userFreed);
            } else if (id == u"kde_cache"_s) {
                QDir cacheDir(home + QStringLiteral("/.cache"));
                for (const QFileInfo &fi : cacheDir.entryInfoList(QStringList{QStringLiteral("plasma*"), QStringLiteral("kio*"), QStringLiteral("ksycoca*"), QStringLiteral("qtshadercache*")}, QDir::AllEntries)) {
                    if (fi.isDir()) {
                        int d = 0;
                        out.userFreed += dirSizeAndCount(fi.absoluteFilePath(), d);
                        QDir(fi.absoluteFilePath()).removeRecursively();
                    } else {
                        out.userFreed += fi.size();
                        QFile::remove(fi.absoluteFilePath());
                    }
                }
            } else if (id == u"browser_cache"_s) {
                for (const QString &browser : {QStringLiteral("firefox"), QStringLiteral("chromium")}) {
                    for (const QString &d : findBrowserCacheDirs(browser)) {
                        removeDirContents(d, out.userFreed);
                    }
                }
            }
        }

        if (!systemTargets.isEmpty()) {
            QStringList args = mainHelperCmd;
            args << QStringLiteral("system-clean") << QStringLiteral("--post-analyze")
                 << QStringLiteral("--keep") << QString::number(keepTotal) << QStringLiteral("--targets");
            args.append(systemTargets);
            QProcess p;
            p.setProcessChannelMode(QProcess::MergedChannels);
            p.start(QStringLiteral("/usr/bin/pkexec"), args);
            p.waitForFinished(-1);
            const QString output = QString::fromUtf8(p.readAllStandardOutput());
            if (p.exitCode() != 0) {
                out.error = (p.exitCode() == 126 || p.exitCode() == 127)
                    ? i18n("Autenticación cancelada o denegada (código %1).", p.exitCode())
                    : output.right(400);
                return out;
            }
            for (const QString &line : output.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                if (line.trimmed().startsWith(QLatin1Char('{'))) {
                    const QJsonObject obj = QJsonDocument::fromJson(line.trimmed().toUtf8()).object();
                    if (obj.contains(u"freed_bytes"_s)) {
                        out.adminFreed = static_cast<qint64>(obj.value(u"freed_bytes"_s).toDouble());
                    }
                    if (obj.contains(u"post_analysis"_s)) {
                        out.postAnalysis = obj.value(u"post_analysis"_s).toObject();
                    }
                }
            }
        }

        return out;
    }));
}

void JavMaintenanceManager::refreshMalwareDbStatus()
{
    QDir dbDir(QStringLiteral("/var/lib/clamav"));
    const QFileInfoList files = dbDir.entryInfoList(QStringList{QStringLiteral("*.cvd"), QStringLiteral("*.cld")}, QDir::Files);
    if (files.isEmpty()) {
        m_malwareDbStatus = i18n("Base de firmas ClamAV sin descargar (ejecuta Actualizar firmas)");
    } else {
        QDateTime newest;
        for (const QFileInfo &fi : files) {
            if (!newest.isValid() || fi.lastModified() > newest) {
                newest = fi.lastModified();
            }
        }
        m_malwareDbStatus = i18n("Firmas ClamAV activas (%1 archivos, última actualización: %2)",
                                 files.size(),
                                 newest.toString(QStringLiteral("dd/MM/yyyy HH:mm")));
    }
    Q_EMIT malwareDbStatusChanged();
}

void JavMaintenanceManager::updateMalwareDatabase()
{
    if (m_malwareBusy) {
        return;
    }
    m_malwareBusy = true;
    m_malwareProgress = 15;
    m_malwareStatusText = i18n("Actualizando base de firmas ClamAV (freshclam)…");
    Q_EMIT malwareBusyChanged();
    Q_EMIT malwareProgressChanged();
    Q_EMIT malwareStatusTextChanged();

    m_malwareProc = new QProcess(this);
    m_malwareProc->setProcessChannelMode(QProcess::MergedChannels);
    connect(m_malwareProc, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus status) {
        const QString out = m_malwareProc ? QString::fromUtf8(m_malwareProc->readAllStandardOutput()) : QString();
        if (m_malwareProc) {
            m_malwareProc->deleteLater();
            m_malwareProc = nullptr;
        }
        m_malwareBusy = false;
        m_malwareProgress = 100;
        refreshMalwareDbStatus();
        m_malwareLog = out;
        Q_EMIT malwareBusyChanged();
        Q_EMIT malwareProgressChanged();
        Q_EMIT malwareLogChanged();

        if (status == QProcess::NormalExit && exitCode == 0) {
            m_malwareStatusText = i18n("Base de firmas ClamAV actualizada correctamente.");
            Q_EMIT malwareStatusTextChanged();
            Q_EMIT operationCompleted(i18n("Firmas actualizadas"), m_malwareStatusText);
        } else {
            m_malwareStatusText = i18n("Error actualizando firmas ClamAV.");
            Q_EMIT malwareStatusTextChanged();
            Q_EMIT operationError(i18n("Error en freshclam"), out.right(400));
        }
    });
    QStringList args = resolveHelperCommand(true);
    args << QStringLiteral("clamav-update");
    m_malwareProc->start(QStringLiteral("/usr/bin/pkexec"), args);
}

void JavMaintenanceManager::startMalwareScan(const QString &mode, const QString &customPath)
{
    if (m_malwareBusy) {
        return;
    }
    m_malwareBusy = true;
    m_malwareProgress = 5;
    m_scannedFilesCount = 0;
    m_malwareThreats.clear();
    m_malwareLog.clear();
    m_malwareStatusText = i18n("Ejecutando análisis heurístico Linux (JavGuard)…");
    Q_EMIT malwareBusyChanged();
    Q_EMIT malwareProgressChanged();
    Q_EMIT malwareThreatsChanged();
    Q_EMIT malwareLogChanged();
    Q_EMIT malwareStatusTextChanged();

    runHeuristicScan(mode);

    QStringList targets;
    if (mode == u"custom"_s && !customPath.isEmpty()) {
        targets << customPath;
    } else if (mode == u"full"_s) {
        targets << QStringLiteral("/");
    } else {
        targets << QDir::homePath() << QStringLiteral("/tmp") << QStringLiteral("/var/tmp") << QStringLiteral("/dev/shm");
    }

    runClamScan(targets);
}

void JavMaintenanceManager::runHeuristicScan(const QString &mode)
{
    Q_UNUSED(mode);
    auto addThreat = [this](const QString &path, const QString &threatName, const QString &engine) {
        QVariantMap t;
        t.insert(QStringLiteral("path"), path);
        t.insert(QStringLiteral("threat"), threatName);
        t.insert(QStringLiteral("engine"), engine);
        m_malwareThreats.append(t);
    };

    // 1. Check /etc/ld.so.preload
    QFile preload(QStringLiteral("/etc/ld.so.preload"));
    if (preload.exists() && preload.size() > 0) {
        addThreat(QStringLiteral("/etc/ld.so.preload"), i18n("Suspicious LD_PRELOAD library injection"), QStringLiteral("JavGuard Heuristic"));
    }

    // 2. Check suspicious executables in /tmp, /var/tmp, /dev/shm
    const QStringList volatileDirs = {QStringLiteral("/tmp"), QStringLiteral("/var/tmp"), QStringLiteral("/dev/shm")};
    for (const QString &dir : volatileDirs) {
        QDirIterator it(dir, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
        int checked = 0;
        while (it.hasNext() && checked < 500) {
            it.next();
            ++checked;
            const QFileInfo fi = it.fileInfo();
            if (fi.isExecutable()) {
                QFile f(fi.absoluteFilePath());
                if (f.open(QIODevice::ReadOnly)) {
                    const QByteArray head = f.read(4);
                    if (head == "\x7f""ELF") {
                        addThreat(fi.absoluteFilePath(), i18n("Executable ELF binary in volatile temp directory"), QStringLiteral("JavGuard Heuristic"));
                    }
                }
            }
        }
    }

    // 3. Check user systemd units & autostart entries for obfuscated/remote execution
    const QStringList persistDirs = {
        QDir::homePath() + QStringLiteral("/.config/systemd/user"),
        QDir::homePath() + QStringLiteral("/.config/autostart"),
    };
    static const QRegularExpression suspRe(QStringLiteral(R"((curl\s+.*\|\s*(sh|bash)|wget\s+.*\|\s*(sh|bash)|base64\s+-d|/dev/tcp/|nc\s+-e))"));
    for (const QString &pDir : persistDirs) {
        QDirIterator it(pDir, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            QFile f(it.filePath());
            if (f.open(QIODevice::ReadOnly | QIODevice::Text)) {
                const QString content = QString::fromUtf8(f.read(8192));
                if (suspRe.match(content).hasMatch()) {
                    addThreat(it.filePath(), i18n("Suspicious persistence command pattern"), QStringLiteral("JavGuard Heuristic"));
                }
            }
        }
    }

    Q_EMIT malwareThreatsChanged();
}

void JavMaintenanceManager::runClamScan(const QStringList &paths)
{
    const QString clamscan = QStandardPaths::findExecutable(QStringLiteral("clamscan"));
    if (clamscan.isEmpty()) {
        m_malwareBusy = false;
        m_malwareProgress = 100;
        m_malwareStatusText = i18n("Análisis heurístico completado (clamscan no encontrado).");
        Q_EMIT malwareBusyChanged();
        Q_EMIT malwareProgressChanged();
        Q_EMIT malwareStatusTextChanged();
        return;
    }

    m_malwareStatusText = i18n("Iniciando análisis con ClamAV…");
    m_malwareProgress = 10;
    m_malwareLineBuffer.clear();
    Q_EMIT malwareStatusTextChanged();
    Q_EMIT malwareProgressChanged();

    m_malwareProc = new QProcess(this);
    m_malwareProc->setProcessChannelMode(QProcess::MergedChannels);

    connect(m_malwareProc, &QProcess::readyReadStandardOutput, this, [this]() {
        if (!m_malwareProc) {
            return;
        }
        m_malwareLineBuffer += QString::fromUtf8(m_malwareProc->readAllStandardOutput());
        int newlineIdx = -1;
        bool logDirty = false;
        while ((newlineIdx = m_malwareLineBuffer.indexOf(QLatin1Char('\n'))) != -1) {
            const QString line = m_malwareLineBuffer.left(newlineIdx).trimmed();
            m_malwareLineBuffer.remove(0, newlineIdx + 1);
            if (line.isEmpty()) {
                continue;
            }
            if (line.endsWith(u"FOUND"_s)) {
                const QString file = line.section(QLatin1Char(':'), 0, -2).trimmed();
                const QString threat = line.section(QLatin1Char(':'), -1).remove(u"FOUND"_s).trimmed();
                QVariantMap t;
                t.insert(QStringLiteral("path"), file);
                t.insert(QStringLiteral("threat"), threat);
                t.insert(QStringLiteral("engine"), QStringLiteral("ClamAV"));
                m_malwareThreats.append(t);
                Q_EMIT malwareThreatsChanged();
                m_malwareLog += line + QLatin1Char('\n');
                logDirty = true;
            } else if (line.endsWith(u": OK"_s) || line.endsWith(u": Empty file"_s) || line.endsWith(u": Symbolic link"_s)) {
                ++m_scannedFilesCount;
                const int newPct = 10 + static_cast<int>(85.0 * (1.0 - std::exp(-static_cast<double>(m_scannedFilesCount) / 3500.0)));
                if (newPct != m_malwareProgress) {
                    m_malwareProgress = qBound(10, newPct, 95);
                    Q_EMIT malwareProgressChanged();
                }
                if (m_scannedFilesCount == 1 || (m_scannedFilesCount % 25) == 0) {
                    const QString fileOnly = QFileInfo(line.section(QLatin1Char(':'), 0, -2).trimmed()).fileName();
                    m_malwareStatusText = i18n("Analizando (%1 archivos): %2", m_scannedFilesCount, fileOnly);
                    Q_EMIT malwareStatusTextChanged();
                }
            } else {
                m_malwareLog += line + QLatin1Char('\n');
                logDirty = true;
            }
        }
        if (logDirty) {
            Q_EMIT malwareLogChanged();
        }
    });

    connect(m_malwareProc, &QProcess::finished, this, [this](int exitCode, QProcess::ExitStatus status) {
        if (m_malwareProc) {
            m_malwareProc->deleteLater();
            m_malwareProc = nullptr;
        }
        m_malwareBusy = false;
        m_malwareProgress = 100;
        Q_EMIT malwareBusyChanged();
        Q_EMIT malwareProgressChanged();
        Q_EMIT malwareLogChanged();

        const int threatCount = m_malwareThreats.size();
        if (status == QProcess::NormalExit && (exitCode == 0 || exitCode == 1)) {
            if (threatCount > 0) {
                m_malwareStatusText = i18n("¡Análisis finalizado (%1 archivos): %2 amenaza(s) detectada(s)!", m_scannedFilesCount, threatCount);
                Q_EMIT malwareStatusTextChanged();
                Q_EMIT operationError(i18n("¡Malware detectado!"), m_malwareStatusText);
            } else {
                m_malwareStatusText = i18n("Análisis finalizado sin amenazas (%1 archivos analizados).", m_scannedFilesCount);
                Q_EMIT malwareStatusTextChanged();
                Q_EMIT operationCompleted(i18n("Análisis de seguridad completado"), m_malwareStatusText);
            }
        } else {
            m_malwareStatusText = i18n("Análisis detenido o finalizado con advertencias (código %1).", exitCode);
            Q_EMIT malwareStatusTextChanged();
            if (exitCode == 2) {
                Q_EMIT operationError(i18n("Error en análisis de malware"), m_malwareLog.right(400));
            }
        }
    });

    const QString stdbuf = QStandardPaths::findExecutable(QStringLiteral("stdbuf"));
    QStringList args;
    if (!stdbuf.isEmpty()) {
        args << QStringLiteral("-oL") << clamscan;
    }
    args << QStringLiteral("-r")
         << QStringLiteral("--detect-pua=yes")
         << QStringLiteral("--exclude-dir=^/(proc|sys|dev|run|mnt|media)");
    args.append(paths);
    m_malwareProc->start(stdbuf.isEmpty() ? clamscan : stdbuf, args);
}

void JavMaintenanceManager::cancelMalwareScan()
{
    if (m_malwareProc && m_malwareProc->state() != QProcess::NotRunning) {
        m_malwareProc->terminate();
    }
}

void JavMaintenanceManager::quarantineThreat(int index)
{
    if (index < 0 || index >= m_malwareThreats.size()) {
        return;
    }
    const QVariantMap item = m_malwareThreats.at(index).toMap();
    const QString path = item.value(u"path"_s).toString();
    const QString threat = item.value(u"threat"_s).toString();

    QProcess proc;
    proc.setProcessChannelMode(QProcess::MergedChannels);
    QStringList args = resolveHelperCommand(false);
    args << QStringLiteral("quarantine") << path << QStringLiteral("--threat") << threat;
    proc.start(QStringLiteral("/usr/bin/pkexec"), args);
    proc.waitForFinished(15000);
    if (proc.exitCode() == 0) {
        m_malwareThreats.removeAt(index);
        Q_EMIT malwareThreatsChanged();
        refreshQuarantine();
        Q_EMIT operationCompleted(i18n("Archivo en cuarentena"), i18n("%1 movido a cuarentena segura.", path));
    } else {
        Q_EMIT operationError(i18n("Error al poner en cuarentena"), QString::fromUtf8(proc.readAllStandardOutput()));
    }
}

void JavMaintenanceManager::deleteThreatFile(int index)
{
    if (index < 0 || index >= m_malwareThreats.size()) {
        return;
    }
    const QString path = m_malwareThreats.at(index).toMap().value(u"path"_s).toString();
    if (QFile::remove(path)) {
        m_malwareThreats.removeAt(index);
        Q_EMIT malwareThreatsChanged();
        Q_EMIT operationCompleted(i18n("Amenaza eliminada"), i18n("Se eliminó %1.", path));
    } else {
        Q_EMIT operationError(i18n("Error al eliminar"), i18n("No se pudo eliminar %1 (intenta enviarlo a cuarentena con privilegios).", path));
    }
}

void JavMaintenanceManager::refreshQuarantine()
{
    m_quarantineItems.clear();
    QDir qDir(QStringLiteral("/var/lib/wakka/quarantine"));
    for (const QFileInfo &fi : qDir.entryInfoList(QStringList{QStringLiteral("*.json")}, QDir::Files)) {
        QFile f(fi.absoluteFilePath());
        if (f.open(QIODevice::ReadOnly)) {
            m_quarantineItems.append(QJsonDocument::fromJson(f.readAll()).object().toVariantMap());
        }
    }
    Q_EMIT quarantineItemsChanged();
}

void JavMaintenanceManager::restoreQuarantineItem(const QString &id)
{
    QProcess proc;
    QStringList args = resolveHelperCommand(false);
    args << QStringLiteral("quarantine-restore") << id;
    proc.start(QStringLiteral("/usr/bin/pkexec"), args);
    proc.waitForFinished(15000);
    if (proc.exitCode() == 0) {
        refreshQuarantine();
        Q_EMIT operationCompleted(i18n("Archivo restaurado"), i18n("Elemento restaurado desde cuarentena."));
    } else {
        Q_EMIT operationError(i18n("Error al restaurar"), QString::fromUtf8(proc.readAllStandardError()));
    }
}

void JavMaintenanceManager::deleteQuarantineItem(const QString &id)
{
    QProcess proc;
    QStringList args = resolveHelperCommand(false);
    args << QStringLiteral("quarantine-delete") << id;
    proc.start(QStringLiteral("/usr/bin/pkexec"), args);
    proc.waitForFinished(15000);
    if (proc.exitCode() == 0) {
        refreshQuarantine();
        Q_EMIT operationCompleted(i18n("Cuarentena limpia"), i18n("Elemento eliminado permanentemente."));
    } else {
        Q_EMIT operationError(i18n("Error al eliminar"), QString::fromUtf8(proc.readAllStandardError()));
    }
}

void JavMaintenanceManager::loadSchedules()
{
    const QString cfgPath = QDir::homePath() + QStringLiteral("/.config/wakka/schedules.json");
    QFile f(cfgPath);
    if (f.open(QIODevice::ReadOnly)) {
        m_scheduleConfig = QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
    }
    if (!m_scheduleConfig.contains(u"updates"_s)) {
        QVariantMap u;
        u.insert(QStringLiteral("enabled"), true);
        u.insert(QStringLiteral("frequency"), QStringLiteral("daily"));
        u.insert(QStringLiteral("download_to_cache"), true);
        m_scheduleConfig.insert(QStringLiteral("updates"), u);
    }
    if (!m_scheduleConfig.contains(u"cleaner"_s)) {
        QVariantMap c;
        c.insert(QStringLiteral("enabled"), false);
        c.insert(QStringLiteral("frequency"), QStringLiteral("weekly"));
        c.insert(QStringLiteral("profile"), QStringLiteral("safe"));
        m_scheduleConfig.insert(QStringLiteral("cleaner"), c);
    }
    if (!m_scheduleConfig.contains(u"malware"_s)) {
        QVariantMap m;
        m.insert(QStringLiteral("enabled"), false);
        m.insert(QStringLiteral("frequency"), QStringLiteral("weekly"));
        m.insert(QStringLiteral("mode"), QStringLiteral("quick"));
        m.insert(QStringLiteral("auto_freshclam"), true);
        m_scheduleConfig.insert(QStringLiteral("malware"), m);
    }
    Q_EMIT scheduleConfigChanged();
}

QString JavMaintenanceManager::systemdOnCalendarFor(const QString &frequency)
{
    if (frequency == u"hourly"_s) {
        return QStringLiteral("hourly");
    }
    if (frequency == u"daily"_s) {
        return QStringLiteral("daily");
    }
    if (frequency == u"weekly"_s) {
        return QStringLiteral("weekly");
    }
    if (frequency == u"monthly"_s) {
        return QStringLiteral("monthly");
    }
    return QString();
}

void JavMaintenanceManager::writeSystemdUnit(const QString &task, bool enabled, const QString &frequency)
{
    const QString userSystemd = QDir::homePath() + QStringLiteral("/.config/systemd/user");
    QDir().mkpath(userSystemd);

    const QString svcName = QStringLiteral("wakka-") + task + QStringLiteral(".service");
    const QString timerName = QStringLiteral("wakka-") + task + QStringLiteral(".timer");

    QFile svcFile(userSystemd + QLatin1Char('/') + svcName);
    if (svcFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream out(&svcFile);
        out << "[Unit]\n"
            << "Description=Wakka scheduled task (" << task << ")\n\n"
            << "[Service]\n"
            << "Type=oneshot\n"
            << "ExecStart=/usr/bin/python3 /usr/lib/wakka/wakka_scheduled_runner.py " << task << "\n";
    }

    QFile timerFile(userSystemd + QLatin1Char('/') + timerName);
    if (timerFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream out(&timerFile);
        out << "[Unit]\n"
            << "Description=Wakka timer (" << task << ")\n\n"
            << "[Timer]\n";
        if (frequency == u"login"_s) {
            out << "OnStartupSec=45s\n";
        } else {
            const QString cal = systemdOnCalendarFor(frequency);
            out << "OnCalendar=" << (cal.isEmpty() ? QStringLiteral("daily") : cal) << "\n"
                << "Persistent=true\n";
        }
        out << "\n[Install]\n"
            << "WantedBy=timers.target\n";
    }

    QProcess::execute(QStringLiteral("/usr/bin/systemctl"), {QStringLiteral("--user"), QStringLiteral("daemon-reload")});
    if (enabled) {
        QProcess::execute(QStringLiteral("/usr/bin/systemctl"), {QStringLiteral("--user"), QStringLiteral("enable"), QStringLiteral("--now"), timerName});
    } else {
        QProcess::execute(QStringLiteral("/usr/bin/systemctl"), {QStringLiteral("--user"), QStringLiteral("disable"), QStringLiteral("--now"), timerName});
    }
}

void JavMaintenanceManager::saveSchedulesAndApplySystemd()
{
    const QString cfgDir = QDir::homePath() + QStringLiteral("/.config/wakka");
    QDir().mkpath(cfgDir);
    QFile f(cfgDir + QStringLiteral("/schedules.json"));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject::fromVariantMap(m_scheduleConfig)).toJson());
    }

    for (const QString &task : {QStringLiteral("updates"), QStringLiteral("cleaner"), QStringLiteral("malware")}) {
        const QVariantMap t = m_scheduleConfig.value(task).toMap();
        writeSystemdUnit(task, t.value(u"enabled"_s).toBool(), t.value(u"frequency"_s, QStringLiteral("daily")).toString());
    }
}

void JavMaintenanceManager::updateSchedule(const QString &task, bool enabled, const QString &frequency, const QVariantMap &extra)
{
    QVariantMap t = m_scheduleConfig.value(task).toMap();
    t.insert(QStringLiteral("enabled"), enabled);
    t.insert(QStringLiteral("frequency"), frequency);
    for (auto it = extra.cbegin(); it != extra.cend(); ++it) {
        t.insert(it.key(), it.value());
    }
    m_scheduleConfig.insert(task, t);
    saveSchedulesAndApplySystemd();
    Q_EMIT scheduleConfigChanged();
    Q_EMIT operationCompleted(i18n("Programación guardada"), i18n("Tarea '%1' actualizada (%2).", task, enabled ? frequency : i18n("desactivada")));
}

void JavMaintenanceManager::runScheduledTaskNow(const QString &task)
{
    auto *proc = new QProcess(this);
    connect(proc, &QProcess::finished, this, [this, proc, task](int exitCode, QProcess::ExitStatus) {
        proc->deleteLater();
        // The runner itself writes the status file and notifies through Wakka
        // (or notify-send when Wakka is not running), so only refresh the
        // displayed status here to avoid duplicate notifications.
        if (exitCode != 0) {
            qWarning() << "Scheduled task" << task << "finished with exit code" << exitCode;
        }
        refreshScheduleStatus();
    });
    QString runnerPath = QStringLiteral("/usr/lib/wakka/wakka_scheduled_runner.py");
    if (!QFile::exists(runnerPath)) {
        const QString localRunner = QDir::cleanPath(QCoreApplication::applicationDirPath() + QStringLiteral("/../../helper/wakka_scheduled_runner.py"));
        if (QFile::exists(localRunner)) {
            runnerPath = localRunner;
        }
    }
    proc->start(QStringLiteral("/usr/bin/python3"), {runnerPath, task});
}

void JavMaintenanceManager::syncCacheBackgroundNow()
{
    auto *proc = new QProcess(this);
    proc->setProcessChannelMode(QProcess::MergedChannels);
    connect(proc, &QProcess::finished, this, [this, proc](int exitCode, QProcess::ExitStatus status) {
        const QString out = QString::fromUtf8(proc->readAllStandardOutput());
        proc->deleteLater();
        if (status == QProcess::NormalExit && exitCode == 0) {
            int count = 0;
            for (const QString &line : out.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
                if (line.contains(u"->"_s)) {
                    ++count;
                }
            }
            Q_EMIT updatesCacheSynced(count, true);
            // The canonical update notification comes from ResourcesModel
            // after checkForUpdates() finishes, so tray, notification and
            // window all show the same count. Only errors are reported here.
        } else {
            Q_EMIT operationError(i18n("Error al sincronizar caché"), out.right(400));
        }
    });
    QStringList args = resolveHelperCommand(true);
    args << QStringLiteral("sync-cache");
    proc->start(QStringLiteral("/usr/bin/pkexec"), args);
}

void JavMaintenanceManager::refreshScheduleStatus()
{
    const QString path = QDir::homePath() + QStringLiteral("/.local/share/wakka/scheduler_status.json");
    QFile f(path);
    if (f.open(QIODevice::ReadOnly)) {
        m_scheduleStatus = QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
        Q_EMIT scheduleStatusChanged();
    }
}

bool JavMaintenanceManager::reflectorAvailable() const
{
    return QFile::exists(QStringLiteral("/usr/bin/reflector"));
}

void JavMaintenanceManager::refreshPacmanRepositories()
{
    m_managedPacmanRepositories.clear();
    QFile config(QStringLiteral("/etc/pacman.conf"));
    if (config.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QString contents = QString::fromUtf8(config.readAll());
        const QRegularExpression blockRe(QStringLiteral("^# BEGIN Wakka managed repository: ([A-Za-z0-9_-]+)\\s*$\\n(.*?)^# END Wakka managed repository: \\1\\s*$"),
                                         QRegularExpression::MultilineOption | QRegularExpression::DotMatchesEverythingOption);
        auto it = blockRe.globalMatch(contents);
        while (it.hasNext()) {
            const auto match = it.next();
            QVariantMap repo;
            repo.insert(QStringLiteral("name"), match.captured(1));
            repo.insert(QStringLiteral("details"), match.captured(2).trimmed());
            m_managedPacmanRepositories.append(repo);
        }
    }
    Q_EMIT managedPacmanRepositoriesChanged();
}

void JavMaintenanceManager::addPacmanRepository(const QString &name, const QString &sourceType, const QString &sourceValue)
{
    if (sourceType != u"include"_s && sourceType != u"server"_s) {
        Q_EMIT operationError(i18n("Repositorio no válido"), i18n("Selecciona una URL de servidor o un archivo Include."));
        return;
    }
    const QString directive = sourceType == u"include"_s ? QStringLiteral("--include") : QStringLiteral("--server");
    startSystemConfigCommand({QStringLiteral("repo-add"), name, directive, sourceValue},
                             i18n("Repositorio [%1] agregado. Reinicia Wakka para cargarlo.", name));
}

void JavMaintenanceManager::removePacmanRepository(const QString &name)
{
    startSystemConfigCommand({QStringLiteral("repo-remove"), name},
                             i18n("Repositorio [%1] eliminado. Reinicia Wakka para recargar las fuentes.", name));
}

void JavMaintenanceManager::runReflector(int latest, const QString &country, const QString &sort)
{
    const QStringList allowedSorts = {QStringLiteral("rate"), QStringLiteral("age"), QStringLiteral("score")};
    if (!allowedSorts.contains(sort)) {
        Q_EMIT operationError(i18n("Opción de Reflector no válida"), i18n("Selecciona un criterio de orden válido."));
        return;
    }
    startSystemConfigCommand({QStringLiteral("run-reflector"),
                              QStringLiteral("--latest"),
                              QString::number(qBound(1, latest, 200)),
                              QStringLiteral("--country"),
                              country,
                              QStringLiteral("--sort"),
                              sort},
                             i18n("Reflector actualizó /etc/pacman.d/mirrorlist."));
}

void JavMaintenanceManager::startSystemConfigCommand(const QStringList &helperArgs, const QString &successMessage)
{
    if (m_systemConfigBusy) {
        return;
    }
    m_systemConfigBusy = true;
    m_systemConfigStatus = i18n("Esperando autorización…");
    m_systemConfigOutput.clear();
    Q_EMIT systemConfigBusyChanged();
    Q_EMIT systemConfigStatusChanged();

    auto *proc = new QProcess(this);
    m_systemConfigProc = proc;
    proc->setProcessChannelMode(QProcess::MergedChannels);
    connect(proc, &QProcess::readyReadStandardOutput, this, [this, proc]() {
        const QString chunk = QString::fromUtf8(proc->readAllStandardOutput());
        m_systemConfigOutput += chunk;
        const QStringList lines = chunk.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
        if (!lines.isEmpty()) {
            m_systemConfigStatus = lines.constLast().trimmed();
            Q_EMIT systemConfigStatusChanged();
        }
    });
    connect(proc, &QProcess::errorOccurred, this, [this, proc](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || !m_systemConfigBusy) {
            return;
        }
        m_systemConfigBusy = false;
        m_systemConfigStatus = i18n("No se pudo iniciar pkexec.");
        proc->deleteLater();
        m_systemConfigProc = nullptr;
        Q_EMIT systemConfigBusyChanged();
        Q_EMIT systemConfigStatusChanged();
        Q_EMIT operationError(i18n("No se pudo iniciar la operación privilegiada"), m_systemConfigStatus);
    });
    connect(proc, &QProcess::finished, this, [this, proc, helperArgs, successMessage](int exitCode, QProcess::ExitStatus exitStatus) {
        m_systemConfigOutput += QString::fromUtf8(proc->readAllStandardOutput());
        proc->deleteLater();
        m_systemConfigProc = nullptr;
        m_systemConfigBusy = false;
        Q_EMIT systemConfigBusyChanged();

        if (exitStatus == QProcess::NormalExit && exitCode == 0) {
            m_systemConfigStatus = successMessage;
            if (!helperArgs.isEmpty() && (helperArgs.first() == u"repo-add"_s || helperArgs.first() == u"repo-remove"_s)) {
                refreshPacmanRepositories();
            }
            Q_EMIT operationCompleted(i18n("Configuración de software actualizada"), successMessage);
        } else {
            const QString details = m_systemConfigOutput.trimmed();
            m_systemConfigStatus = details.isEmpty() ? i18n("La operación fue cancelada o falló.") : details.right(500);
            Q_EMIT operationError(i18n("No se pudo actualizar la configuración del sistema"), m_systemConfigStatus);
        }
        Q_EMIT systemConfigStatusChanged();
    });

    QStringList args = resolveHelperCommand(false);
    args.append(helperArgs);
    proc->start(QStringLiteral("/usr/bin/pkexec"), args);
}

#include "moc_JavMaintenanceManager.cpp"
