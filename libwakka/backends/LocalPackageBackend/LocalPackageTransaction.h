/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#pragma once

#include <QPointer>
#include <QProcess>
#include <QTemporaryDir>
#include <Transaction/Transaction.h>

class LocalPackageBackend;
class LocalPackageResource;

class LocalPackageTransaction : public Transaction
{
    Q_OBJECT
public:
    LocalPackageTransaction(LocalPackageResource *resource, Transaction::Role role, LocalPackageBackend *backend);
    ~LocalPackageTransaction() override;

    void cancel() override;

private Q_SLOTS:
    void handleOutput();
    void handleDebConvertFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void handleInstallFinished(int exitCode, QProcess::ExitStatus exitStatus);

private:
    void startOperation();
    void installAppImage();
    void removeAppImage();
    void installArchPkg(const QString &pkgPath);
    void startYay(const QStringList &args);
    void installFlatpak();

    LocalPackageResource *const m_resource;
    LocalPackageBackend *const m_backend;
    QPointer<QProcess> m_process;
    std::unique_ptr<QTemporaryDir> m_tempDir;
    QString m_log;
    bool m_cancelled = false;
};
