/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#pragma once

#include <QPointer>
#include <QProcess>
#include <QStringList>
#include <Transaction/Transaction.h>

class ArchBackend;
class ArchResource;

class ArchTransaction : public Transaction
{
    Q_OBJECT
public:
    ArchTransaction(ArchResource *app, Transaction::Role role, const AddonList &addons, ArchBackend *backend,
                    const QString &localArchivePath = {}, const QString &rollbackVersion = {});
    ~ArchTransaction() override;

    void cancel() override;
    void proceed() override;

private Q_SLOTS:
    void handleReadyRead();
    void handleFinished(int exitCode, QProcess::ExitStatus exitStatus);

private:
    void startOperation();
    void startYay(const QStringList &args);

    ArchResource *const m_resource;
    ArchBackend *const m_backend;
    QPointer<QProcess> m_process;
    QString m_collectedOutput;
    QString m_yayProgram;
    QStringList m_yayBaseArgs;
    QStringList m_retryArgs;
    QString m_localArchivePath;
    QString m_rollbackVersion;
    bool m_installingAurBuildDependencies = false;
    bool m_retriedAurBuildDependencies = false;
    bool m_cancelled = false;
};
