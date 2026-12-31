/*
 *   SPDX-FileCopyrightText: 2012 Aleix Pol Gonzalez <aleixpol@blue-systems.com>
 *
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#include "ResourcesUpdatesModel.h"
#include "AbstractBackendUpdater.h"
#include "AbstractResource.h"
#include "ResourcesModel.h"
#include "libwakka_debug.h"
#include "utils.h"
#include <Transaction/Transaction.h>
#include <Transaction/TransactionModel.h>

#include <KConfigGroup>
#include <KConfigWatcher>
#include <KFormat>
#include <KLocalizedString>
#include <KSharedConfig>
#include <QRegularExpression>

using namespace Qt::StringLiterals;

namespace
{
QString ansi256Color(int index)
{
    if (index < 16) {
        static const QStringList baseColors{
            QStringLiteral("#2e3436"), QStringLiteral("#cc0000"), QStringLiteral("#4e9a06"), QStringLiteral("#c4a000"),
            QStringLiteral("#3465a4"), QStringLiteral("#75507b"), QStringLiteral("#06989a"), QStringLiteral("#d3d7cf"),
            QStringLiteral("#555753"), QStringLiteral("#ef2929"), QStringLiteral("#8ae234"), QStringLiteral("#fce94f"),
            QStringLiteral("#729fcf"), QStringLiteral("#ad7fa8"), QStringLiteral("#34e2e2"), QStringLiteral("#eeeeec")
        };
        return baseColors.value(index);
    }
    if (index < 232) {
        const int cube = index - 16;
        const auto channel = [](int value) { return value == 0 ? 0 : 55 + value * 40; };
        const auto hexChannel = [&channel](int value) { return QString::number(channel(value), 16).rightJustified(2, QLatin1Char('0')); };
        return QStringLiteral("#%1%2%3")
            .arg(hexChannel(cube / 36), hexChannel((cube / 6) % 6), hexChannel(cube % 6));
    }
    const int gray = 8 + (index - 232) * 10;
    return QStringLiteral("#%1%1%1").arg(gray, 2, 16, QLatin1Char('0'));
}

QString ansiToHtml(const QString &text)
{
    static const QRegularExpression sgr(QStringLiteral("\\x1B\\[([0-9;]*)m"));

    QString html;
    QString color;
    QString background;
    bool bold = false;
    bool spanOpen = false;
    qsizetype copiedUntil = 0;
    auto appendStyle = [&] {
        if (color.isEmpty() && !bold) {
            return;
        }
        QStringList styles;
        if (!color.isEmpty()) {
            styles.append(QStringLiteral("color:%1").arg(color));
        }
        if (!background.isEmpty()) {
            styles.append(QStringLiteral("background-color:%1").arg(background));
        }
        if (bold) {
            styles.append(QStringLiteral("font-weight:bold"));
        }
        html += QStringLiteral("<span style=\"%1\">").arg(styles.join(u';'));
        spanOpen = true;
    };

    auto match = sgr.globalMatch(text);
    while (match.hasNext()) {
        const auto m = match.next();
        html += text.mid(copiedUntil, m.capturedStart() - copiedUntil).toHtmlEscaped();
        if (spanOpen) {
            html += QStringLiteral("</span>");
            spanOpen = false;
        }
        const QStringList parts = m.captured(1).split(u';', Qt::SkipEmptyParts);
        for (qsizetype i = 0; i < parts.size(); ++i) {
            bool ok = false;
            const int code = parts.at(i).toInt(&ok);
            if (!ok || code == 0) {
                color.clear();
                background.clear();
                bold = false;
            } else if (code == 1) {
                bold = true;
            } else if (code == 22) {
                bold = false;
            } else if (code == 39) {
                color.clear();
            } else if (code == 49) {
                background.clear();
            } else if (code >= 30 && code <= 37) {
                color = ansi256Color(code - 30);
            } else if (code >= 90 && code <= 97) {
                color = ansi256Color(code - 90 + 8);
            } else if ((code == 38 || code == 48) && i + 2 < parts.size() && parts.at(i + 1) == QStringLiteral("5")) {
                bool indexOk = false;
                const int index = parts.at(i + 2).toInt(&indexOk);
                if (indexOk && index >= 0 && index <= 255) {
                    (code == 38 ? color : background) = ansi256Color(index);
                }
                i += 2;
            }
        }
        appendStyle();
        copiedUntil = m.capturedEnd();
    }
    html += text.mid(copiedUntil).toHtmlEscaped();
    if (spanOpen) {
        html += QStringLiteral("</span>");
    }
    return html;
}
}

class UpdateTransaction : public Transaction
{
    Q_OBJECT
public:
    UpdateTransaction(ResourcesUpdatesModel * /*parent*/, const QVector<AbstractBackendUpdater *> &updaters)
        : Transaction(nullptr, Transaction::InstallRole, {}, false /*not visible*/)
        , m_allUpdaters(updaters)
    {
        bool cancelable = false;
        for (auto updater : std::as_const(m_allUpdaters)) {
            connect(updater, &AbstractBackendUpdater::progressingChanged, this, &UpdateTransaction::slotProgressingChanged);
            connect(updater, &AbstractBackendUpdater::downloadSpeedChanged, this, &UpdateTransaction::slotDownloadSpeedChanged);
            connect(updater, &AbstractBackendUpdater::progressChanged, this, &UpdateTransaction::slotUpdateProgress);
            connect(updater, &AbstractBackendUpdater::proceedRequest, this, &UpdateTransaction::processProceedRequest);
            connect(updater, &AbstractBackendUpdater::distroErrorMessage, this, &UpdateTransaction::distroErrorMessage);
            connect(updater, &AbstractBackendUpdater::cancelableChanged, this, [this](bool) {
                setCancellable(kContains(m_allUpdaters, [](AbstractBackendUpdater *updater) {
                    return updater->isCancelable() && updater->isProgressing();
                }));
            });
            cancelable |= updater->isCancelable();
        }
        setCancellable(cancelable);
    }

    void processProceedRequest(const QString &title, const QString &message)
    {
        m_updatersWaitingForFeedback += qobject_cast<AbstractBackendUpdater *>(sender());
        Q_EMIT proceedRequest(title, message);
    }

    void cancel() override
    {
        const QVector<AbstractBackendUpdater *> toCancel = m_updatersWaitingForFeedback.isEmpty() ? m_allUpdaters : m_updatersWaitingForFeedback;

        for (auto updater : toCancel) {
            updater->cancel();
        }
    }

    void proceed() override
    {
        m_updatersWaitingForFeedback.takeFirst()->proceed();
    }

    bool isProgressing() const
    {
        bool progressing = false;
        for (AbstractBackendUpdater *upd : std::as_const(m_allUpdaters)) {
            progressing |= upd->isProgressing();
        }
        return progressing;
    }

    QString errorMessage() const
    {
        QStringList errors;
        for (AbstractBackendUpdater *updater : std::as_const(m_allUpdaters)) {
            const QString error = updater->errorMessage();
            if (!error.isEmpty() && !errors.contains(error)) {
                errors.append(error);
            }
        }
        return errors.join(u'\n');
    }

    void slotProgressingChanged()
    {
        if (status() > SetupStatus && status() < DoneStatus && !isProgressing()) {
            const QString error = errorMessage();
            if (!error.isEmpty()) {
                // Emit the details before changing status so observers capturing
                // passiveMessage already have them when DoneWithErrorStatus arrives.
                Q_EMIT passiveMessage(error);
                setStatus(Transaction::DoneWithErrorStatus);
            } else {
                setStatus(Transaction::DoneStatus);
            }
            Q_EMIT finished();
            deleteLater();
        }
    }

    void slotUpdateProgress()
    {
        qreal total = 0;
        for (AbstractBackendUpdater *updater : std::as_const(m_allUpdaters)) {
            total += updater->progress();
        }
        setProgress(total / m_allUpdaters.count());
    }

    void slotDownloadSpeedChanged()
    {
        quint64 total = 0;
        for (AbstractBackendUpdater *updater : std::as_const(m_allUpdaters)) {
            total += updater->downloadSpeed();
        }
        setDownloadSpeed(total);
    }

    QVariant icon() const override
    {
        return QStringLiteral("update-low");
    }
    QString name() const override
    {
        return i18n("Updates");
    }

Q_SIGNALS:
    void finished();

private:
    QVector<AbstractBackendUpdater *> m_updatersWaitingForFeedback;
    const QVector<AbstractBackendUpdater *> m_allUpdaters;
};

ResourcesUpdatesModel::ResourcesUpdatesModel(QObject *parent)
    : QStandardItemModel(parent)
    , m_lastIsProgressing(false)
    , m_transaction(nullptr)
{
    connect(ResourcesModel::global(), &ResourcesModel::backendsChanged, this, &ResourcesUpdatesModel::init);

    init();
}

void ResourcesUpdatesModel::init()
{
    const QVector<AbstractResourcesBackend *> backends = ResourcesModel::global()->backends();
    m_lastIsProgressing = false;
    for (AbstractResourcesBackend *b : backends) {
        AbstractBackendUpdater *updater = b->backendUpdater();
        if (updater && !m_updaters.contains(updater)) {
            connect(updater, &AbstractBackendUpdater::statusMessageChanged, this, &ResourcesUpdatesModel::message);
            connect(updater, &AbstractBackendUpdater::statusDetailChanged, this, &ResourcesUpdatesModel::message);
            connect(updater, &AbstractBackendUpdater::statusOutputChanged, this, &ResourcesUpdatesModel::updateOutputMessage);
            connect(updater, &AbstractBackendUpdater::progressChanged, this, [this](qreal progress) {
                const QString progressLine = i18n("Progress: %1%", qBound(0, qRound(progress), 100));
                if (m_lastMessage != progressLine) {
                    m_lastMessage = progressLine;
                    Q_EMIT lastMessageChanged();
                }
            });
            connect(updater, &AbstractBackendUpdater::progressingChanged, this, [this, updater](bool progressing) {
                if (progressing && updater->isProgressing()) {
                    m_transactionOutput.clear();
                    Q_EMIT transactionOutputChanged();
                    m_lastMessage.clear();
                    Q_EMIT lastMessageChanged();
                }
            });
            connect(updater, &AbstractBackendUpdater::downloadSpeedChanged, this, &ResourcesUpdatesModel::downloadSpeedChanged);
            connect(updater, &AbstractBackendUpdater::resourceProgressed, this, &ResourcesUpdatesModel::resourceProgressed);
            connect(updater, &AbstractBackendUpdater::passiveMessage, this, &ResourcesUpdatesModel::passiveMessage);
            connect(updater, &AbstractBackendUpdater::needsRebootChanged, this, &ResourcesUpdatesModel::needsRebootChanged);
            connect(updater, &AbstractBackendUpdater::destroyed, this, &ResourcesUpdatesModel::updaterDestroyed);
            connect(updater, &AbstractBackendUpdater::errorMessageChanged, this, &ResourcesUpdatesModel::errorMessagesChanged);
            connect(updater, &AbstractBackendUpdater::fetchingChanged, this, &ResourcesUpdatesModel::refreshFetching);
            m_updaters += updater;

            m_lastIsProgressing |= updater->isProgressing();
        }
    }
    refreshFetching();

    // To enable from command line use:
    // kwriteconfig6 --file wakkarc --group Software --key UseOfflineUpdates true
    auto sharedConfig = KSharedConfig::openConfig();
    KConfigGroup group(sharedConfig, u"Software"_s);
    m_offlineUpdates = group.readEntry<bool>("UseOfflineUpdates", false);

    KConfigWatcher::Ptr watcher = KConfigWatcher::create(sharedConfig);
    connect(watcher.data(), &KConfigWatcher::configChanged, this, [this](const KConfigGroup &group, const QByteArrayList &names) {
        // Ensure it is for the right file
        if (!names.contains("UseOfflineUpdates") || group.name() != QLatin1String("Software")) {
            return;
        }

        const bool offlineUpdates = group.readEntry<bool>("UseOfflineUpdates", false);
        if (m_offlineUpdates == offlineUpdates) {
            return;
        }
        m_offlineUpdates = offlineUpdates;
        Q_EMIT useUnattendedUpdatesChanged();
    });

    auto tm = TransactionModel::global();
    const auto transactions = tm->transactions();
    for (auto t : transactions) {
        auto updateTransaction = qobject_cast<UpdateTransaction *>(t);
        if (updateTransaction) {
            setTransaction(updateTransaction);
        }
    }

    Q_EMIT errorMessagesChanged();
}

void ResourcesUpdatesModel::updaterDestroyed(QObject *obj)
{
    for (auto it = m_updaters.begin(); it != m_updaters.end();) {
        if (*it == obj)
            it = m_updaters.erase(it);
        else
            ++it;
    }
}

void ResourcesUpdatesModel::message(const QString &msg)
{
    updateOutputMessage(msg, false);
}

void ResourcesUpdatesModel::updateOutputMessage(const QString &msg, bool replaceLastLine)
{
    if (msg.isEmpty())
        return;

    if (m_lastMessage != msg) {
        m_lastMessage = msg;
        Q_EMIT lastMessageChanged();
    }
    const QString htmlMessage = ansiToHtml(msg);
    if (replaceLastLine) {
        const qsizetype lineStart = m_transactionOutput.lastIndexOf(QStringLiteral("<br/>\n"));
        if (lineStart >= 0) {
            m_transactionOutput.truncate(lineStart + 6);
        } else {
            m_transactionOutput.clear();
        }
        m_transactionOutput += htmlMessage;
    } else {
        if (!m_transactionOutput.isEmpty() && !m_transactionOutput.endsWith(QStringLiteral("<br/>\n"))) {
            m_transactionOutput += QStringLiteral("<br/>\n");
        }
        m_transactionOutput += htmlMessage + QStringLiteral("<br/>\n");
    }
    constexpr qsizetype maxOutputLength = 100 * 1024;
    if (m_transactionOutput.size() > maxOutputLength) {
        m_transactionOutput.remove(0, m_transactionOutput.size() - maxOutputLength);
    }
    Q_EMIT transactionOutputChanged();
    if (replaceLastLine && rowCount() > 0) {
        item(rowCount() - 1)->setText(msg);
    } else {
        appendRow(new QStandardItem(msg));
    }
}

QString ResourcesUpdatesModel::lastMessage() const
{
    return m_lastMessage;
}

QString ResourcesUpdatesModel::transactionOutput() const
{
    return m_transactionOutput;
}

void ResourcesUpdatesModel::prepare()
{
    if (isProgressing()) {
        qCWarning(LIBWAKKA_LOG) << "trying to set up a running instance";
        return;
    }

    for (AbstractBackendUpdater *upd : std::as_const(m_updaters)) {
        upd->setOfflineUpdates(m_offlineUpdates);
        upd->prepare();
    }
}

void ResourcesUpdatesModel::updateAll()
{
    if (!m_updaters.isEmpty()) {
        delete m_transaction;

        const auto updaters = kFilter<QVector<AbstractBackendUpdater *>>(m_updaters, [](AbstractBackendUpdater *u) {
            return u->hasUpdates();
        });
        if (updaters.isEmpty()) {
            qCWarning(LIBWAKKA_LOG) << "Nothing to update";
            return;
        }

        auto transaction = new UpdateTransaction(this, updaters);
        transaction->setStatus(Transaction::SetupStatus);
        setTransaction(transaction);
        TransactionModel::global()->addTransaction(m_transaction);
        for (AbstractBackendUpdater *upd : updaters) {
            QMetaObject::invokeMethod(upd, &AbstractBackendUpdater::start, Qt::QueuedConnection);
        }

        QMetaObject::invokeMethod(
            this,
            [this]() {
                m_transaction->setStatus(Transaction::CommittingStatus);
                m_transaction->slotProgressingChanged();
            },
            Qt::QueuedConnection);
    } else {
        qCWarning(LIBWAKKA_LOG) << "No updaters!";
    }
}

bool ResourcesUpdatesModel::isProgressing() const
{
    return m_transaction && m_transaction->status() < Transaction::DoneStatus;
}

QList<AbstractResource *> ResourcesUpdatesModel::toUpdate() const
{
    QList<AbstractResource *> ret;
    for (AbstractBackendUpdater *upd : std::as_const(m_updaters)) {
        ret += upd->toUpdate();
    }
    return ret;
}

void ResourcesUpdatesModel::addResources(const QList<AbstractResource *> &resources)
{
    QHash<AbstractResourcesBackend *, QList<AbstractResource *>> sortedResources;
    for (AbstractResource *res : resources) {
        sortedResources[res->backend()] += res;
    }

    for (auto it = sortedResources.constBegin(), itEnd = sortedResources.constEnd(); it != itEnd; ++it) {
        it.key()->backendUpdater()->addResources(*it);
    }
}

void ResourcesUpdatesModel::removeResources(const QList<AbstractResource *> &resources)
{
    QHash<AbstractResourcesBackend *, QList<AbstractResource *>> sortedResources;
    for (AbstractResource *res : resources) {
        sortedResources[res->backend()] += res;
    }

    for (auto it = sortedResources.constBegin(), itEnd = sortedResources.constEnd(); it != itEnd; ++it) {
        it.key()->backendUpdater()->removeResources(*it);
    }
}

QDateTime ResourcesUpdatesModel::lastUpdate() const
{
    QDateTime ret;
    for (AbstractBackendUpdater *upd : std::as_const(m_updaters)) {
        QDateTime current = upd->lastUpdate();
        if (!ret.isValid() || (current.isValid() && current > ret)) {
            ret = current;
        }
    }
    return ret;
}

double ResourcesUpdatesModel::updateSize() const
{
    double ret = 0.;
    for (AbstractBackendUpdater *upd : m_updaters) {
        ret += std::max(0., upd->updateSize());
    }
    return ret;
}

qint64 ResourcesUpdatesModel::secsToLastUpdate() const
{
    return lastUpdate().secsTo(QDateTime::currentDateTime());
}

void ResourcesUpdatesModel::setTransaction(UpdateTransaction *transaction)
{
    if (m_transaction == transaction) {
        return;
    }

    if (m_transaction) {
        disconnect(m_transaction, &UpdateTransaction::finished, this, &ResourcesUpdatesModel::finished);
        disconnect(m_transaction, &UpdateTransaction::finished, this, &ResourcesUpdatesModel::progressingChanged);
    }
    m_transaction = transaction;
    connect(transaction, &UpdateTransaction::finished, this, &ResourcesUpdatesModel::finished);
    connect(transaction, &UpdateTransaction::finished, this, &ResourcesUpdatesModel::progressingChanged);

    Q_EMIT progressingChanged();
}

Transaction *ResourcesUpdatesModel::transaction() const
{
    return m_transaction.data();
}

bool ResourcesUpdatesModel::needsReboot() const
{
    for (auto upd : m_updaters) {
        if (upd->needsReboot())
            return true;
    }
    return false;
}

void ResourcesUpdatesModel::refreshFetching()
{
    // A backend may still be refreshing a different source while another
    // backend already has a usable update list. Do not keep the whole updates
    // page blocked in that case; users can review and install the known items.
    bool hasUpdates = false;
    bool fetching = false;
    for (auto updater : std::as_const(m_updaters)) {
        hasUpdates |= updater->hasUpdates();
        if (updater->isFetchingUpdates()) {
            fetching = true;
        }
    }
    fetching &= !hasUpdates;
    if (fetching == m_fetching) {
        return;
    }
    m_fetching = fetching;
    Q_EMIT fetchingChanged();
}

bool ResourcesUpdatesModel::isFetching() const
{
    return m_fetching;
}

bool ResourcesUpdatesModel::readyToReboot() const
{
    return kContains(m_updaters, [](AbstractBackendUpdater *updater) {
        return !updater->needsReboot() || updater->isReadyToReboot();
    });
}

bool ResourcesUpdatesModel::useUnattendedUpdates() const
{
    return m_offlineUpdates;
}

QStringList ResourcesUpdatesModel::errorMessages() const
{
    QStringList ret;
    for (auto updater : m_updaters) {
        const auto error = updater->errorMessage();
        if (!error.isEmpty()) {
            ret << error;
        }
    }
    ret.removeDuplicates();
    return ret;
}

#include "ResourcesUpdatesModel.moc"
#include "moc_ResourcesUpdatesModel.cpp"
