/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#pragma once

#include <QStandardItemModel>
#include <resources/AbstractSourcesBackend.h>

class ArchBackend;

class ArchSourcesBackend : public AbstractSourcesBackend
{
    Q_OBJECT
public:
    explicit ArchSourcesBackend(ArchBackend *parent);

    QAbstractItemModel *sources() override;
    bool addSource(const QString &id) override;
    bool removeSource(const QString &id) override;
    QString idDescription() override;
    QVariantList actions() const override;
    bool supportsAdding() const override;

    void setRepositories(const QStringList &repos, bool aurEnabled);

private:
    QStandardItemModel *m_sources;
    ArchBackend *const m_backend;
};
