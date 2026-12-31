/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#pragma once

#include <QDateTime>
#include <QPointer>
#include <QProcess>
#include <QSet>
#include <QTimer>
#include <resources/AbstractBackendUpdater.h>

class ArchBackend;

class ArchUpdater : public AbstractBackendUpdater
{
    Q_OBJECT
public:
    explicit ArchUpdater(ArchBackend *parent);
    ~ArchUpdater() override;

    void prepare() override;
    bool hasUpdates() const override;
    qreal progress() const override;
    void removeResources(const QList<AbstractResource *> &apps) override;
    void addResources(const QList<AbstractResource *> &apps) override;
    QList<AbstractResource *> toUpdate() const override;
    QDateTime lastUpdate() const override;
    bool isCancelable() const override;
    bool isProgressing() const override;
    bool isMarked(AbstractResource *res) const override;
    double updateSize() const override;
    quint64 downloadSpeed() const override;
    bool isFetchingUpdates() const override;

    void setFetchingUpdates(bool fetching);
    void refreshUpgradeableList();

public Q_SLOTS:
    void start() override;
    void cancel() override;
    void proceed() override;

private Q_SLOTS:
    void onRepoUpgradeFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onAurUpgradeFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onProcessOutput();
    void flushPartialOutput();

private:
    void startAurUpgradePhase();
    void finishAll(bool success, const QString &error = {});
    void processOutputLine(const QString &line, bool replaceLastLine = false);

    ArchBackend *const m_backend;
    QSet<AbstractResource *> m_toUpgrade;
    QSet<AbstractResource *> m_allUpgradeable;
    QPointer<QProcess> m_process;
    QDateTime m_lastUpdate;
    QString m_outputLog;
    QString m_lineBuffer;
    QTimer m_outputFlushTimer;
    qreal m_progress = 0.0;
    bool m_isProgressing = false;
    bool m_isFetching = false;
    bool m_cancelled = false;
    bool m_waitingForProceed = false;
    bool m_hasRepoUpdates = false;
    bool m_hasAurUpdates = false;
    bool m_inDownloadProgress = false;
    bool m_lastWasDownloadProgressLine = false;
    bool m_replaceNextOutputLine = false;
};
