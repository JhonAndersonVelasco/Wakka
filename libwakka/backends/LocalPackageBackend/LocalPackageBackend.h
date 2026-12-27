/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#pragma once

#include <QHash>
#include <resources/AbstractResourcesBackend.h>

class LocalPackageResource;
class StandardBackendUpdater;

class LocalPackageBackend : public AbstractResourcesBackend
{
    Q_OBJECT
public:
    explicit LocalPackageBackend(QObject *parent = nullptr);

    bool isValid() const override
    {
        return true;
    }
    ResultsStream *search(const AbstractResourcesBackend::Filters &search) override;
    AbstractReviewsBackend *reviewsBackend() const override
    {
        return nullptr;
    }
    AbstractBackendUpdater *backendUpdater() const override;
    int updatesCount() const override
    {
        return 0;
    }
    QString displayName() const override;
    bool hasApplications() const override
    {
        return false;
    }
    int fetchingUpdatesProgress() const override
    {
        return 100;
    }

    Transaction *installApplication(AbstractResource *app) override;
    Transaction *installApplication(AbstractResource *app, const AddonList &addons) override;
    Transaction *removeApplication(AbstractResource *app) override;
    void checkForUpdates() override
    {
    }

    void registerInstalledAppImage(LocalPackageResource *res);
    void unregisterInstalledAppImage(LocalPackageResource *res);

private:
    void loadInstalledAppImages();
    void saveInstalledAppImages() const;
    LocalPackageResource *loadLocalFile(const QString &localPath);

    StandardBackendUpdater *m_updater = nullptr;
    QHash<QString, LocalPackageResource *> m_resources;
};
