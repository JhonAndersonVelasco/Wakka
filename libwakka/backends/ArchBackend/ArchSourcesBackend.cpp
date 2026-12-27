/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#include "ArchSourcesBackend.h"
#include "ArchBackend.h"
#include <KLocalizedString>

ArchSourcesBackend::ArchSourcesBackend(ArchBackend *parent)
    : AbstractSourcesBackend(parent)
    , m_sources(new QStandardItemModel(this))
    , m_backend(parent)
{
}

QAbstractItemModel *ArchSourcesBackend::sources()
{
    return m_sources;
}

bool ArchSourcesBackend::addSource(const QString &)
{
    return false;
}

bool ArchSourcesBackend::removeSource(const QString &)
{
    return false;
}

QString ArchSourcesBackend::idDescription()
{
    return i18n("Arch Linux Repositories & AUR");
}

QVariantList ArchSourcesBackend::actions() const
{
    return {};
}

bool ArchSourcesBackend::supportsAdding() const
{
    return false;
}

void ArchSourcesBackend::setRepositories(const QStringList &repos, bool aurEnabled)
{
    m_sources->clear();
    for (const QString &repo : repos) {
        auto *item = new QStandardItem(repo);
        item->setData(repo, IdRole);
        item->setData(i18n("Official Repository [%1]", repo), DisambiguatedIdRole);
        item->setCheckable(false);
        item->setCheckState(Qt::Checked);
        m_sources->appendRow(item);
    }
    if (aurEnabled) {
        auto *aurItem = new QStandardItem(QStringLiteral("AUR"));
        aurItem->setData(QStringLiteral("AUR"), IdRole);
        aurItem->setData(i18n("Arch User Repository (AUR via yay/RPC)"), DisambiguatedIdRole);
        aurItem->setCheckable(false);
        aurItem->setCheckState(Qt::Checked);
        m_sources->appendRow(aurItem);
    }
}

#include "moc_ArchSourcesBackend.cpp"
