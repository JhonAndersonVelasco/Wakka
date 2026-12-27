/*
 *   SPDX-FileCopyrightText: 2020 Aleix Pol Gonzalez <aleixpol@kde.org>
 *
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#pragma once

#include <KQuickManagedConfigModule>

#include <KSharedConfig>
#include <wakkasettings.h>
#include <updatessettings.h>

class UpdatesData;
class WakkaData;

class Updates : public KQuickManagedConfigModule
{
    Q_OBJECT
    Q_PROPERTY(UpdatesSettings *updatesSettings READ updatesSettings CONSTANT)
    Q_PROPERTY(WakkaSettings *wakkaSettings READ wakkaSettings CONSTANT)
    Q_PROPERTY(bool mandatoryRebootAfterUpdate READ mandatoryRebootAfterUpdate CONSTANT)

public:
    explicit Updates(QObject *parent, const KPluginMetaData &data);

    UpdatesSettings *updatesSettings() const;
    WakkaSettings *wakkaSettings() const;

    /* Returns true if we're running on a system that needs rebooting after updating.
     * It is used to hide the setting asking the user when to apply the updates
     * because it's mandatory at times.*/
    bool mandatoryRebootAfterUpdate() const;

private:
    UpdatesData *const m_data;
    WakkaData *const m_wakkaData;
};
