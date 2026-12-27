/*
 *   SPDX-FileCopyrightText: 2017 Aleix Pol Gonzalez <aleixpol@kde.org>
 *
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#pragma once

#include <AppStreamQt/component.h>
#include <AppStreamQt/icon.h>
#include <AppStreamQt/image.h>
#include <AppStreamQt/pool.h>
#include <QColor>
#include <QIcon>
#include <QList>
#include <QUrl>
#include <resources/AbstractResource.h>

#include "AppStreamConcurrentPool.h"
#include "wakkacommon_export.h"

namespace AppStreamUtils
{
WAKKACOMMON_EXPORT AppStream::Image imageOfKind(const QList<AppStream::Image> &images, AppStream::Image::Kind kind);

WAKKACOMMON_EXPORT QString changelogToHtml(const AppStream::Component &appdata);

WAKKACOMMON_EXPORT Screenshots fetchScreenshots(const AppStream::Component &appdata);

WAKKACOMMON_EXPORT QJsonArray licenses(const AppStream::Component &appdata);

WAKKACOMMON_EXPORT QJsonArray licenses(const QString &spdxExpression);

WAKKACOMMON_EXPORT QJsonObject license(const QString &spdxId);

WAKKACOMMON_EXPORT QStringList appstreamIds(const QUrl &appstreamUrl);

WAKKACOMMON_EXPORT QString contentRatingDescription(const AppStream::Component &appdata);
WAKKACOMMON_EXPORT uint contentRatingMinimumAge(const AppStream::Component &appdata);

WAKKACOMMON_EXPORT QFuture<AppStream::ComponentBox>
componentsByCategoriesTask(AppStream::ConcurrentPool *pool, const std::shared_ptr<Category> &cat, AppStream::Bundle::Kind kind);

WAKKACOMMON_EXPORT bool kIconLoaderHasIcon(const QString &name);

WAKKACOMMON_EXPORT QIcon iconForComponent(const AppStream::Component &component, const QString &iconPath = {});
}
