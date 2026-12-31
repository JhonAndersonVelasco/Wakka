/*
 *   SPDX-FileCopyrightText: 2012 Aleix Pol Gonzalez <aleixpol@blue-systems.com>
 *
 *   SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include "WakkaObject.h"
#include "CachedNetworkAccessManager.h"
#include "WakkaBackendsFactory.h"
#include "WakkaDeclarativePlugin.h"
#include "FeaturedModel.h"
#include "JavMaintenanceManager.h"
#include "JavPreferences.h"
#include "LimitedRowCountProxyModel.h"
#include "OdrsAppsModel.h"
#include "UnityLauncher.h"
#include <Transaction/Transaction.h>
#include <Transaction/TransactionModel.h>

// Qt includes
#include "wakka_debug.h"
#include <QAction>
#include <QClipboard>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingReply>
#include <QDesktopServices>
#include <QFile>
#include <QGuiApplication>
#include <QMenu>
#include <QPainter>
#include <QPointer>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlEngine>
#include <QSessionManager>
#include <QTimer>
#include <QtQuick/QQuickItem>
#include <qqml.h>

// KDE includes
#include <KAboutData>
#include <KAuthorized>
#include <KConfigGroup>
#include <KCrash>
#include <KLocalizedContext>
#include <KLocalizedQmlContext>
#include <KLocalizedString>
#include <KNotification>
#include <KOSRelease>
#include <KSharedConfig>
#include <KStatusNotifierItem>
#include <KUiServerV2JobTracker>
#include <KUriFilter>
#include <KWindowSystem>
#include <kcoreaddons_version.h>
// #include <KSwitchLanguageDialog>

// WakkaCommon includes
#include <Category/Category.h>
#include <Category/CategoryModel.h>
#include <resources/AbstractResource.h>
#include <resources/ResourcesModel.h>
#include <resources/ResourcesProxyModel.h>

#include <QMimeDatabase>
#include <functional>
#include <unistd.h>
#include <utils.h>

#ifdef WITH_FEEDBACK
#include "plasmauserfeedback.h"
#endif
#include "PowerManagementInterface.h"
#include "wakkasettings.h"
#include <resources/ResourcesUpdatesModel.h>

using namespace Qt::StringLiterals;

namespace
{
template<typename Out, typename In>
Out to_unsigned(In in)
{
    static_assert(std::is_signed_v<In>, "In must be signed");
    static_assert(std::is_unsigned_v<Out>, "Out must be unsigned");
    Q_ASSERT(in >= 0);
    auto out = static_cast<Out>(in);
    Q_ASSERT(std::cmp_equal(in, out));
    return out;
}
} // namespace

class CachedNetworkAccessManagerFactory : public QQmlNetworkAccessManagerFactory
{
    virtual QNetworkAccessManager *create(QObject *parent) override
    {
        return new CachedNetworkAccessManager(QStringLiteral("images"), parent);
    }
};

static void scheduleShutdownWithErrorCode()
{
    QTimer::singleShot(0, QCoreApplication::instance(), []() {
        QCoreApplication::instance()->exit(1);
    });
}

WakkaObject::WakkaObject(const QVariantMap &initialProperties)
    : QObject()
    , m_engine(new QQmlApplicationEngine)
    , m_networkAccessManagerFactory(std::make_unique<CachedNetworkAccessManagerFactory>())
    , m_maintenance(new JavMaintenanceManager(this))
    , m_prefs(new JavPreferences(this))
{
    setObjectName(QStringLiteral("WakkaMain"));
    KLocalization::setupLocalizedContext(m_engine.get());
    auto factory = m_engine->networkAccessManagerFactory();
    m_engine->setNetworkAccessManagerFactory(nullptr);
    delete factory;
    m_engine->setNetworkAccessManagerFactory(m_networkAccessManagerFactory.get());


    const auto uriApp = "org.javos.wakka.app";

    qmlRegisterType<UnityLauncher>(uriApp, 1, 0, "UnityLauncher");
    qmlRegisterType<LimitedRowCountProxyModel>(uriApp, 1, 0, "LimitedRowCountProxyModel");
    qmlRegisterType<FeaturedModel>(uriApp, 1, 0, "FeaturedModel");
    qmlRegisterType<OdrsAppsModel>(uriApp, 1, 0, "OdrsAppsModel");
    qmlRegisterType<PowerManagementInterface>(uriApp, 1, 0, "PowerManagementInterface");
#ifdef WITH_FEEDBACK
    qmlRegisterSingletonType<PlasmaUserFeedback>(uriApp, 1, 0, "UserFeedbackSettings", [](QQmlEngine *engine, QJSEngine *) -> QObject * {
        auto r = new PlasmaUserFeedback;
        r->setParent(engine);
        return r;
    });
#endif
    qmlRegisterSingletonType<WakkaSettings>(uriApp, 1, 0, "WakkaSettings", [](QQmlEngine *engine, QJSEngine *) -> QObject * {
        auto r = new WakkaSettings;
        r->setParent(engine);
        connect(r, &WakkaSettings::installedPageSortingChanged, r, &WakkaSettings::save);
        connect(r, &WakkaSettings::appsListPageSortingChanged, r, &WakkaSettings::save);
        connect(r, &WakkaSettings::installedPageCategorizeChanged, r, &WakkaSettings::save);
        return r;
    });
    qmlRegisterAnonymousType<QQuickView>(uriApp, 1);

    qmlRegisterAnonymousType<KAboutData>(uriApp, 1);
    qmlRegisterAnonymousType<KAboutLicense>(uriApp, 1);
    qmlRegisterAnonymousType<KAboutPerson>(uriApp, 1);
    qmlRegisterAnonymousType<WakkaObject>(uriApp, 1);

    auto uri = "org.javos.wakka";
    WakkaDeclarativePlugin *plugin = new WakkaDeclarativePlugin;
    plugin->setParent(this);
    plugin->initializeEngine(m_engine.get(), uri);
    plugin->registerTypes(uri);

    m_engine->rootContext()->setContextProperty(QStringLiteral("app"), this);
    m_engine->rootContext()->setContextProperty(QStringLiteral("maintenance"), m_maintenance);
    m_engine->rootContext()->setContextProperty(QStringLiteral("prefs"), m_prefs);

    QDBusConnection::sessionBus().registerObject(QStringLiteral("/Wakka"), this, QDBusConnection::ExportScriptableSlots);

    const auto wakkaQmlUri = u"org.javos.wakka.qml"_s;

    auto navigation = m_engine->singletonInstance<QObject *>(wakkaQmlUri, u"Navigation"_s);
    if (!navigation) {
        qCWarning(WAKKA_LOG) << "Failed to import Navigation singleton";
        scheduleShutdownWithErrorCode();
        return;
    }

    {
        QQmlComponent component(m_engine.get(), wakkaQmlUri, u"WakkaWindow"_s);
        auto object = component.beginCreate(m_engine->rootContext());
        auto window = qobject_cast<QQuickWindow *>(object);
        if (!object || !window) {
            qCWarning(WAKKA_LOG) << "Failed to create main window:" << component.errorString();
            scheduleShutdownWithErrorCode();
            component.completeCreate();
            if (object) {
                delete object;
            }
            return;
        }
        navigation->setProperty("window", QVariant::fromValue(object));
        component.setInitialProperties(object, initialProperties);
        component.completeCreate();
        initMainWindow(window);
        setupPersistentTray();
        setupNotificationListeners();
    }

    auto action = new OneTimeAction(
        [this]() {
            bool found = WakkaBackendsFactory::hasRequestedBackends();
            bool hasPackageKit = false;
            const auto backends = ResourcesModel::global()->backends();
            for (auto b : backends) {
                found |= b->hasApplications();
                hasPackageKit = hasPackageKit || (b->name() == "packagekit-backend"_L1 && b->isValid());
            }

            const KOSRelease osRelease;
            const QString distroName = osRelease.name();
            const bool isArch = osRelease.id() == u"arch"_s || osRelease.idLike().contains(u"arch"_s);
            if (!found) {
                QString errorText = i18nc("@title %1 is the name", "%1 is not configured for installing apps through Wakka—only app add-ons", distroName);
                QString errorExplanation = xi18nc("@info:usagetip %2 is the name of the operating system",
                                                  "To use Wakka for apps, install your preferred module on the <interface>Settings"
                                                  "</interface> page, under <interface>Missing Backends</interface>."
                                                  "<nl/><nl/>Please <link url='%1'>report this issue to %2.</link>",
                                                  osRelease.bugReportUrl(),
                                                  distroName);
                if (isArch) {
                    errorExplanation = xi18nc("@info:usagetip %1 is the distro name; in this case it always contains 'Arch Linux'",
                                              "To use Wakka for apps, install"
                                              " <link url='https://wiki.archlinux.org/title/Flatpak#Installation'>Flatpak</link>"
                                              " using the <command>pacman</command> package manager.<nl/><nl/>"
                                              " Review <link url='https://archlinux.org/packages/extra/x86_64/wakka/'>%1's packaging for Wakka</link>",
                                              distroName);
                }

                Q_EMIT openErrorPage(errorText, errorExplanation, QString(), QString(), QString());
            } else if (hasPackageKit && isArch) {
                // Only warn if PackageKit is active instead of native ArchBackend
                const bool hasArchBackend = kContains(backends, [](AbstractResourcesBackend *b) {
                    return b->name() == "arch-backend"_L1 && b->isValid();
                });
                if (!hasArchBackend) {
                    const QString errorText = xi18nc("@info:usagetip %1 is the distro name",
                                                     "Support for managing packages from %1 is incomplete; you may experience any number of problems.",
                                                     distroName);
                    m_homePageMessage = std::make_unique<InlineMessage>(InlineMessage::Warning, QString(), errorText);
                    Q_EMIT homeMessageChanged();
                }
            }
        },
        this);

    if (ResourcesModel::global()->backends().isEmpty()) {
        connect(ResourcesModel::global(), &ResourcesModel::backendsChanged, action, &OneTimeAction::trigger);
    } else {
        action->trigger();
    }
}

WakkaObject::~WakkaObject()
{
    m_isDeleting = true;
    m_engine->deleteLater();
}

bool WakkaObject::isRoot()
{
    return ::getuid() == 0;
}

QStringList WakkaObject::modes() const
{
    QStringList ret;
    QObject *obj = mainWindow();
    for (int i = obj->metaObject()->propertyOffset(); i < obj->metaObject()->propertyCount(); i++) {
        QMetaProperty p = obj->metaObject()->property(i);
        QByteArray compName = p.name();
        if (compName.startsWith("top") && compName.endsWith("Comp")) {
            ret += QString::fromLatin1(compName.mid(3, compName.length() - 7));
        }
    }
    return ret;
}

void WakkaObject::openMode(const QString &_mode)
{
    if (!m_mainWindow) {
        qCWarning(WAKKA_LOG) << "could not get the main object";
        return;
    }

    if (!modes().contains(_mode, Qt::CaseInsensitive))
        qCWarning(WAKKA_LOG) << "unknown mode" << _mode << modes();

    QString mode = _mode;
    mode[0] = mode[0].toUpper();

    const QByteArray propertyName = "top" + mode.toLatin1() + "Comp";
    const QVariant modeComp = m_mainWindow->property(propertyName.constData());
    if (!modeComp.isValid()) {
        qCWarning(WAKKA_LOG) << "couldn't open mode" << _mode;
    } else {
        m_mainWindow->setProperty("currentTopLevel", modeComp);
    }
}

void WakkaObject::openMimeType(const QString &mime)
{
    Q_EMIT listMimeInternal(mime);
}

void WakkaObject::showLoadingPage()
{
    if (m_mainWindow) {
        m_mainWindow->setProperty("currentTopLevel", QStringLiteral(WAKKA_BASE_URL "/LoadingPage.qml"));
    }
}

void WakkaObject::openCategory(const QString &category)
{
    showLoadingPage();
    auto action = new OneTimeAction(
        [this, category]() {
            std::shared_ptr<Category> cat = CategoryModel::global()->findCategoryByName(category);
            if (cat) {
                Q_EMIT listCategoryInternal(cat);
            } else {
                openMode(QStringLiteral("Browsing"));
                showError(i18n("Could not find category '%1'", category));
            }
        },
        this);

    if (CategoryModel::global()->rootCategories().isEmpty()) {
        connect(CategoryModel::global(), &CategoryModel::rootCategoriesChanged, action, &OneTimeAction::trigger);
    } else {
        action->trigger();
    }
}

void WakkaObject::startHeadlessUpdate()
{
    openMode(u"update"_s);
    auto applyHeadlessUpdate = std::make_shared<std::function<void(int)>>();
    *applyHeadlessUpdate = [this, applyHeadlessUpdate](int attempt) {
        if (!m_mainWindow) {
            return;
        }
        QQuickItem *updatesPage = m_mainWindow->property("leftPage").value<QQuickItem *>();
        if (updatesPage) {
            updatesPage->setProperty("startHeadlessUpdate", true);
            return;
        }
        if (attempt < 100) {
            QTimer::singleShot(50, this, [applyHeadlessUpdate, attempt] {
                (*applyHeadlessUpdate)(attempt + 1);
            });
        } else {
            qCWarning(WAKKA_LOG) << "Could not find the updates page to start a headless update";
        }
    };
    (*applyHeadlessUpdate)(0);
}

void WakkaObject::openLocalPackage(const QUrl &localfile)
{
    if (!QFile::exists(localfile.toLocalFile())) {
        showError(i18n("Trying to open inexisting file '%1'", localfile.toString()));
        openMode(QStringLiteral("Browsing"));
        return;
    }
    showLoadingPage();
    auto action = new OneTimeAction(
        [this, localfile]() {
            AbstractResourcesBackend::Filters f;
            f.resourceUrl = localfile;
            auto stream = new AggregatedResultsStream({ResourcesModel::global()->search(f)});
            connect(stream, &AggregatedResultsStream::finished, this, [this, localfile](const QVector<StreamResult> &res) {
                if (res.count() == 1) {
                    Q_EMIT openApplicationInternal(res.first().resource);
                } else {
                    QMimeDatabase db;
                    auto mime = db.mimeTypeForUrl(localfile);
                    auto fIsFlatpakBackend = [](AbstractResourcesBackend *backend) {
                        return backend->metaObject()->className() == QByteArray("FlatpakBackend");
                    };
                    if (mime.name().startsWith(QLatin1String("application/vnd.flatpak"))
                        && !kContains(ResourcesModel::global()->backends(), fIsFlatpakBackend)) {
                        openApplication(QUrl(QStringLiteral("appstream://org.javos.wakka.flatpak")));
                        showError(i18n("Cannot interact with flatpak resources without the flatpak backend %1. Please install it first.",
                                       localfile.toDisplayString()));
                    } else {
                        openMode(QStringLiteral("Browsing"));
                        showError(i18n("Could not open %1", localfile.toDisplayString()));
                    }
                }
            });
        },
        this);

    if (ResourcesModel::global()->backends().isEmpty()) {
        connect(ResourcesModel::global(), &ResourcesModel::backendsChanged, action, &OneTimeAction::trigger);
    } else {
        action->trigger();
    }
}

void WakkaObject::openApplication(const QUrl &url)
{
    Q_ASSERT(!url.isEmpty());
    showLoadingPage();
    auto action = new OneTimeAction(
        [this, url]() {
            AbstractResourcesBackend::Filters f;
            f.resourceUrl = url;
            auto stream = new AggregatedResultsStream({ResourcesModel::global()->search(f)});
            connect(stream, &AggregatedResultsStream::finished, this, [this, url](const QVector<StreamResult> &res) {
                if (res.count() >= 1) {
                    QPointer<QTimer> timeout = new QTimer(this);
                    timeout->setSingleShot(true);
                    timeout->setInterval(20000);
                    connect(timeout, &QTimer::timeout, timeout, &QTimer::deleteLater);

                    auto openResourceOrWait = [this, res, timeout] {
                        if (m_isDeleting) {
                            return false;
                        }
                        auto idx = kIndexOf(res, [](auto res) {
                            return res.resource->isInstalled();
                        });
                        if (idx < 0) {
                            bool oneBroken = kContains(res, [](auto res) {
                                return res.resource->state() == AbstractResource::Broken;
                            });
                            if (oneBroken && timeout) {
                                return false;
                            }

                            idx = 0;
                        }
                        Q_EMIT openApplicationInternal(res[idx].resource);
                        return true;
                    };

                    if (!openResourceOrWait()) {
                        auto f = new OneTimeAction(0, openResourceOrWait, this);
                        for (auto r : res) {
                            if (r.resource->state() == AbstractResource::Broken) {
                                connect(r.resource, &AbstractResource::stateChanged, f, &OneTimeAction::trigger);
                            }
                        }
                        timeout->start();
                        connect(timeout, &QTimer::destroyed, f, &OneTimeAction::trigger);
                    } else {
                        delete timeout;
                    }
                } else if (url.scheme() == QLatin1String("snap")) {
                    openApplication(QUrl(QStringLiteral("appstream://org.javos.wakka.snap")));
                    showError(i18n("Please make sure Snap support is installed"));
                } else {
                    const QString errorText = i18n(
                        "The requested application could not be found "
                        "in any available software repositories");
                    const QString errorExplanation = xi18nc("@info %1 is an additional error reference and %3 is the name of the operating system",
                                                            "(No entry for %1)<nl/><nl/>Please <link url='%2'>report this issue to %3.</link>",
                                                            url.toDisplayString(),
                                                            KOSRelease().bugReportUrl(),
                                                            KOSRelease().name());

                    Q_EMIT openErrorPage(errorText, errorExplanation, QString(), QString(), QString());
                }
            });
        },
        this);

    if (ResourcesModel::global()->backends().isEmpty()) {
        connect(ResourcesModel::global(), &ResourcesModel::backendsChanged, action, &OneTimeAction::trigger);
    } else {
        action->trigger();
    }
}

class TransactionsJob : public KJob
{
public:
    void start() override
    {
        // no-op, this is just observing

        setTotalAmount(Items, to_unsigned<qulonglong>(TransactionModel::global()->visibleTransactionCount()));
        setPercent(to_unsigned<unsigned long>(TransactionModel::global()->progress()));
        connect(TransactionModel::global(), &TransactionModel::lastTransactionFinished, this, &TransactionsJob::emitResult);
        connect(TransactionModel::global(), &TransactionModel::transactionAdded, this, &TransactionsJob::onTransactionAdded);
        connect(TransactionModel::global(), &TransactionModel::transactionRemoved, this, &TransactionsJob::onTransactionRemoved);
        connect(TransactionModel::global(), &TransactionModel::progressChanged, this, [this] {
            setPercent(to_unsigned<unsigned long>(TransactionModel::global()->progress()));
        });
        updateDescription();
    }

    void onTransactionAdded(Transaction *newTransaction)
    {
        if (!newTransaction->isVisible()) {
            return;
        }
        const auto oldAmount = totalAmount(Items);
        // Very unlikely to happen but let's be safe. We don't want to overflow.
        Q_ASSERT(oldAmount < std::numeric_limits<qulonglong>::max());
        const auto newAmount = oldAmount + 1;
        setTotalAmount(Items, newAmount);
    }

    void onTransactionRemoved(Transaction *transaction)
    {
        if (!transaction->isVisible()) {
            return;
        }
        const auto oldAmount = totalAmount(Items);
        // In an ideal world we'd not do subtractions on unsigned values as they could underflow. Unfortunately we deal
        // with 64bit unsigned here, so doing a safe subtraction is difficult. Be assertive instead.
        Q_ASSERT(oldAmount > 0);
        // We get called with a single transaction. Subtract exactly one! Do not query the model again to avoid
        // unexpectedly increasing the amount implicitly.
        const auto newAmount = oldAmount - 1;
        setProcessedAmount(Items, newAmount);

        updateDescription();
    }

    void updateDescription()
    {
        if (TransactionModel::global()->rowCount() > 0) {
            auto firstTransaction = TransactionModel::global()->transactions().constFirst();
            Q_EMIT description(this, firstTransaction->name());
        }
    }

    void cancel()
    {
        setError(KJob::KilledJobError /*KIO::ERR_USER_CANCELED*/);
        deleteLater();
    }
};

void WakkaObject::setupPersistentTray()
{
    if (m_sni) {
        return;
    }

    m_sni.reset(new KStatusNotifierItem);
    m_sni->setCategory(KStatusNotifierItem::ApplicationStatus);
    m_sni->setStatus(KStatusNotifierItem::Active);
    const QIcon trayIcon = QIcon::fromTheme(QStringLiteral("wakka"), QIcon(QStringLiteral(":/qt/qml/org/javos/wakka/wakka.png")));
    m_sni->setIconByPixmap(trayIcon);
    m_sni->setTitle(i18n("Wakka"));
    m_sni->setToolTip(trayIcon, i18n("Wakka"), i18n("Administrador de paquetes, actualizaciones y seguridad para JavOS"));
    m_sni->setStandardActionsEnabled(false);

    auto *menu = new QMenu;
    connect(m_sni.get(), &QObject::destroyed, menu, &QObject::deleteLater);

    m_toggleVisibilityAction = menu->addAction(trayIcon, m_prefs->t(QStringLiteral("tray.hide")), this, &WakkaObject::toggleWindowVisibility);
    updateTrayMenuState();

    m_bgUpdateAction = menu->addAction(QIcon::fromTheme(QStringLiteral("system-software-update")),
                                       m_prefs->t(QStringLiteral("tray.bg_update")),
                                       this,
                                       [this]() {
                                           startHeadlessUpdate();
                                       });

    m_syncCacheAction = menu->addAction(QIcon::fromTheme(QStringLiteral("view-refresh")),
                                        m_prefs->t(QStringLiteral("tray.sync_cache")),
                                        this,
                                        []() {
                                            ResourcesModel::global()->checkForUpdates();
                                        });

    menu->addSeparator();

    m_cleanerTrayAction = menu->addAction(QIcon::fromTheme(QStringLiteral("edit-clear-all")), m_prefs->t(QStringLiteral("tray.cleaner")), this, [this]() {
        restore();
        openMode(QStringLiteral("Cleaner"));
    });
    m_malwareTrayAction = menu->addAction(QIcon::fromTheme(QStringLiteral("security-high")), m_prefs->t(QStringLiteral("tray.malware")), this, [this]() {
        restore();
        openMode(QStringLiteral("Malware"));
    });
    m_schedulerTrayAction = menu->addAction(QIcon::fromTheme(QStringLiteral("chronometer")), m_prefs->t(QStringLiteral("tray.scheduler")), this, [this]() {
        restore();
        openMode(QStringLiteral("Scheduler"));
    });

    menu->addSeparator();

    m_quitTrayAction = menu->addAction(QIcon::fromTheme(QStringLiteral("application-exit")), m_prefs->t(QStringLiteral("tray.quit")), this, &WakkaObject::quitCompletely);

    m_sni->setContextMenu(menu);
    connect(m_sni.get(), &KStatusNotifierItem::activateRequested, this, &WakkaObject::toggleWindowVisibility);
    if (m_mainWindow) {
        connect(m_mainWindow.get(), &QWindow::visibleChanged, this, &WakkaObject::updateTrayMenuState);
    }
    connect(m_prefs, &JavPreferences::languageChanged, this, [this]() {
        updateTrayMenuState();
        if (m_bgUpdateAction) {
            m_bgUpdateAction->setText(m_prefs->t(QStringLiteral("tray.bg_update")));
        }
        if (m_syncCacheAction) {
            m_syncCacheAction->setText(m_prefs->t(QStringLiteral("tray.sync_cache")));
        }
        if (m_cleanerTrayAction) {
            m_cleanerTrayAction->setText(m_prefs->t(QStringLiteral("tray.cleaner")));
        }
        if (m_malwareTrayAction) {
            m_malwareTrayAction->setText(m_prefs->t(QStringLiteral("tray.malware")));
        }
        if (m_schedulerTrayAction) {
            m_schedulerTrayAction->setText(m_prefs->t(QStringLiteral("tray.scheduler")));
        }
        if (m_quitTrayAction) {
            m_quitTrayAction->setText(m_prefs->t(QStringLiteral("tray.quit")));
        }
    });
}

void WakkaObject::updateTrayMenuState()
{
    if (!m_toggleVisibilityAction || !m_mainWindow) {
        return;
    }
    m_toggleVisibilityAction->setText(m_mainWindow->isVisible() ? m_prefs->t(QStringLiteral("tray.hide")) : m_prefs->t(QStringLiteral("tray.show")));
}

void WakkaObject::toggleWindowVisibility()
{
    if (!m_mainWindow) {
        return;
    }
    if (m_mainWindow->isVisible()) {
        m_mainWindow->hide();
    } else {
        restore();
    }
    updateTrayMenuState();
}

void WakkaObject::quitCompletely()
{
    m_forceQuit = true;
    m_sni.reset();
    QCoreApplication::setQuitLockEnabled(true);
    QTimer::singleShot(20, qGuiApp, &QCoreApplication::quit);
}

void WakkaObject::sendDesktopNotification(const QString &eventId, const QString &title, const QString &body, bool isError)
{
    auto *notif = new KNotification(eventId, KNotification::CloseOnTimeout, this);
    notif->setComponentName(QStringLiteral("wakka"));
    notif->setTitle(title);
    notif->setText(body);
    notif->setIconName(isError ? QStringLiteral("dialog-error") : QStringLiteral("wakka"));
    if (isError) {
        notif->setUrgency(KNotification::HighUrgency);
    }
    auto *openAction = notif->addAction(i18n("Abrir Wakka"));
    connect(openAction, &KNotificationAction::activated, this, &WakkaObject::restore);
    notif->sendEvent();
}

void WakkaObject::NotifyEvent(const QString &urgency, const QString &title, const QString &body)
{
    const bool isErr = (urgency == u"critical"_s || urgency == u"error"_s);
    const QString eventId = isErr ? QStringLiteral("OperationError") : QStringLiteral("OperationSuccess");
    sendDesktopNotification(eventId, title, body, isErr);
}

void WakkaObject::RefreshUpdates()
{
    ResourcesModel::global()->checkForUpdates();
    if (m_maintenance) {
        m_maintenance->refreshScheduleStatus();
    }
}

void WakkaObject::setupNotificationListeners()
{
    auto *resources = ResourcesModel::global();
    connect(resources, &ResourcesModel::updatesCountChanged, this, [this](int count) {
        updateTrayUpdatesStatus(count);
        if (ResourcesModel::global()->fetchingUpdatesProgress() >= 100) {
            updateUpdateNotification(count);
        }
    });
    connect(resources, &ResourcesModel::fetchingUpdatesProgressChanged, this, [this](int progress) {
        // Only notify once the fetch has finished, so tray, notification and
        // window all converge on the final count from every backend.
        if (progress >= 100) {
            updateUpdateNotification(ResourcesModel::global()->updatesCount());
        }
    });
    updateTrayUpdatesStatus(resources->updatesCount());
    if (resources->fetchingUpdatesProgress() >= 100) {
        updateUpdateNotification(resources->updatesCount());
    }
    m_updateReminderTimer = new QTimer(this);
    m_updateReminderTimer->setInterval(3 * 60 * 60 * 1000);
    connect(m_updateReminderTimer, &QTimer::timeout, this, &WakkaObject::remindAboutPendingUpdates);
    m_updateReminderTimer->start();

    connect(TransactionModel::global(), &TransactionModel::transactionAdded, this, [this](Transaction *trans) {
        if (!trans) {
            return;
        }
        auto lastErr = std::make_shared<QString>();
        connect(trans, &Transaction::passiveMessage, this, [lastErr](const QString &msg) {
            *lastErr = msg;
        });
        connect(trans, &Transaction::statusChanged, this, [this, trans, lastErr](Transaction::Status status) {
            if (status == Transaction::DoneStatus) {
                if (!trans->isVisible()) {
                    sendDesktopNotification(QStringLiteral("OperationSuccess"),
                                            i18n("Actualización completada"),
                                            i18n("Las actualizaciones seleccionadas se instalaron correctamente."),
                                            false);
                    return;
                }
                QString verb;
                switch (trans->role()) {
                case Transaction::InstallRole:
                    verb = i18n("Instalación completada: %1", trans->name());
                    break;
                case Transaction::RemoveRole:
                    verb = i18n("Desinstalación completada: %1", trans->name());
                    break;
                case Transaction::ChangeAddonsRole:
                    verb = i18n("Actualización de complementos completada: %1", trans->name());
                    break;
                }
                sendDesktopNotification(QStringLiteral("OperationSuccess"), i18n("Operación completada"), verb, false);
            } else if (status == Transaction::DoneWithErrorStatus) {
                if (!trans->isVisible()) {
                    const QString msg = lastErr->isEmpty() ? i18n("No se pudieron instalar las actualizaciones.") : *lastErr;
                    sendDesktopNotification(QStringLiteral("OperationError"), i18n("Error en actualización"), msg, true);
                    return;
                }
                const QString msg = lastErr->isEmpty() ? i18n("Error al procesar %1.", trans->name()) : *lastErr;
                sendDesktopNotification(QStringLiteral("OperationError"), i18n("Error en operación"), msg, true);
            }
        });
    });

    connect(m_maintenance, &JavMaintenanceManager::operationCompleted, this, [this](const QString &title, const QString &message) {
        sendDesktopNotification(QStringLiteral("OperationSuccess"), title, message, false);
    });
    connect(m_maintenance, &JavMaintenanceManager::operationError, this, [this](const QString &title, const QString &message) {
        sendDesktopNotification(QStringLiteral("OperationError"), title, message, true);
    });
    connect(m_maintenance, &JavMaintenanceManager::updatesCacheSynced, this, [](int, bool) {
        ResourcesModel::global()->checkForUpdates();
    });
}

void WakkaObject::updateUpdateNotification(int count)
{
    count = qMax(0, count);
    if (count == 0) {
        m_lastNotifiedUpdates = 0;
        closeUpdateNotification();
        return;
    }
    if (count == m_lastNotifiedUpdates) {
        // Already notified for this exact count; the reminder timer handles repeats.
        return;
    }
    m_lastNotifiedUpdates = count;
    showUpdateNotification(i18n("Actualizaciones disponibles en JavOS"),
                           i18np("Hay %1 paquete listo para actualizar.", "Hay %1 paquetes listos para actualizar.", count));
}

void WakkaObject::closeUpdateNotification()
{
    if (m_updateNotification) {
        m_updateNotification->close();
        m_updateNotification = nullptr;
    }
}

void WakkaObject::showUpdateNotification(const QString &title, const QString &text)
{
    closeUpdateNotification();
    auto *notif = new KNotification(QStringLiteral("Update"), KNotification::CloseOnTimeout, this);
    notif->setComponentName(QStringLiteral("wakka"));
    notif->setTitle(title);
    notif->setText(text);
    notif->setIconName(QStringLiteral("system-software-update"));
    auto *openAction = notif->addDefaultAction(i18n("Abrir Wakka"));
    connect(openAction, &KNotificationAction::activated, this, &WakkaObject::restore);
    auto *installAction = notif->addAction(i18n("Actualizar en segundo plano"));
    connect(installAction, &KNotificationAction::activated, this, &WakkaObject::startHeadlessUpdate);
    m_updateNotification = notif;
    notif->sendEvent();
}

void WakkaObject::updateTrayUpdatesStatus(int count)
{
    m_currentUpdateCount = qMax(0, count);
    if (!m_sni) {
        return;
    }

    QIcon icon = QIcon::fromTheme(QStringLiteral("wakka"), QIcon(QStringLiteral(":/qt/qml/org/javos/wakka/wakka.png")));
    if (m_currentUpdateCount > 0) {
        QPixmap pixmap = icon.pixmap(QSize(32, 32));
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRect badge(17, 17, 14, 14);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(QStringLiteral("#e53935")));
        painter.drawEllipse(badge);
        painter.setPen(Qt::white);
        QFont font = painter.font();
        font.setBold(true);
        font.setPixelSize(m_currentUpdateCount > 9 ? 8 : 10);
        painter.setFont(font);
        painter.drawText(badge, Qt::AlignCenter, m_currentUpdateCount > 9 ? QStringLiteral("9+") : QString::number(m_currentUpdateCount));
        painter.end();
        icon = QIcon(pixmap);
    }
    m_sni->setIconByPixmap(icon);
    m_sni->setToolTip(icon, i18n("Wakka"), m_currentUpdateCount > 0
                          ? i18np("%1 actualización pendiente de instalar", "%1 actualizaciones pendientes de instalar", m_currentUpdateCount)
                          : i18n("Sistema actualizado"));
}

void WakkaObject::remindAboutPendingUpdates()
{
    if (m_currentUpdateCount > 0) {
        m_lastNotifiedUpdates = m_currentUpdateCount;
        showUpdateNotification(i18n("Actualizaciones pendientes"),
                               i18np("Hay %1 actualización pendiente de instalar.", "Hay %1 actualizaciones pendientes de instalar.", m_currentUpdateCount));
    }
}

bool WakkaObject::quitWhenIdle()
{
    if (m_forceQuit && !isBusy()) {
        reconsiderQuit();
        return true;
    }

    if (m_mainWindow) {
        m_mainWindow->hide();
        updateTrayMenuState();
    }
    return false;
}

void WakkaObject::restore()
{
    if (m_mainWindow) {
        m_mainWindow->show();
        m_mainWindow->raise();
        KWindowSystem::activateWindow(m_mainWindow.get());
        updateTrayMenuState();
    }
}

bool WakkaObject::isBusy() const
{
    return TransactionModel::global()->rowCount() > 0;
}

void WakkaObject::reconsiderQuit()
{
    if (!m_forceQuit || isBusy()) {
        return;
    }

    m_sni.reset();
    QCoreApplication::setQuitLockEnabled(true);
    // Let the job UI to finalise properly
    QTimer::singleShot(20, qGuiApp, &QCoreApplication::quit);
}

void WakkaObject::initMainWindow(QQuickWindow *mainWindow)
{
    Q_ASSERT(mainWindow);

    m_mainWindow = std::unique_ptr<QQuickWindow>(mainWindow);

    connect(m_mainWindow.get(), &QQuickView::sceneGraphError, this, [](QQuickWindow::SceneGraphError /*error*/, const QString &message) {
        KCrash::setErrorMessage(message);
        qFatal("%s", qPrintable(message));
    });

    m_mainWindow->installEventFilter(this);

    connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, this, [this]() {
        m_mainWindow.reset();
    });

    connect(qGuiApp, &QGuiApplication::commitDataRequest, this, [this](QSessionManager & /*sessionManager*/) {
        m_forceQuit = true;
    });
}

bool WakkaObject::eventFilter(QObject *object, QEvent *event)
{
    if (object != m_mainWindow.get()) {
        return false;
    }

    if (event->type() == QEvent::Close && !m_forceQuit) {
        event->ignore();
        m_mainWindow->hide();
        updateTrayMenuState();
        return true;
    }
    return false;
}

QString WakkaObject::iconName(const QIcon &icon)
{
    return icon.name();
}

void WakkaObject::switchApplicationLanguage()
{
    // auto langDialog = new KSwitchLanguageDialog(nullptr);
    // connect(langDialog, SIGNAL(finished(int)), this, SLOT(dialogFinished()));
    // langDialog->show();
}

class WakkaTestExecutor : public QObject
{
public:
    WakkaTestExecutor(QQuickWindow *mainWindow, QQmlEngine *engine, const QUrl &url)
        : QObject(engine)
    {
        connect(engine, &QQmlEngine::quit, this, &WakkaTestExecutor::finish, Qt::QueuedConnection);

        QQmlComponent *component = new QQmlComponent(engine, url, engine);
        m_testObject = component->create(engine->rootContext());

        if (!m_testObject) {
            qCWarning(WAKKA_LOG) << "error loading test" << url << m_testObject << component->errors();
            Q_ASSERT(false);
        }

        m_testObject->setProperty("appRoot", QVariant::fromValue(mainWindow));
        connect(engine, &QQmlEngine::warnings, this, &WakkaTestExecutor::processWarnings);
    }

    void processWarnings(const QList<QQmlError> &warnings)
    {
        for (const QQmlError &warning : warnings) {
            if (warning.url().path().endsWith(QLatin1String("WakkaTest.qml"))) {
                qCWarning(WAKKA_LOG) << "Test failed!" << warnings;
                qGuiApp->exit(1);
            }
        }
        m_warnings << warnings;
    }

    void finish()
    {
        if (m_warnings.isEmpty())
            qCDebug(WAKKA_LOG) << "cool no warnings!";
        else
            qCDebug(WAKKA_LOG) << "test finished successfully despite" << m_warnings;
        qGuiApp->exit(m_warnings.count());
    }

private:
    QObject *m_testObject;
    QList<QQmlError> m_warnings;
};

void WakkaObject::loadTest(const QUrl &url)
{
    new WakkaTestExecutor(m_mainWindow.get(), engine(), url);
}

QQuickWindow *WakkaObject::mainWindow() const
{
    return m_mainWindow.get();
}

void WakkaObject::showError(const QString &msg)
{
    QTimer::singleShot(100, this, [msg]() {
        Q_EMIT ResourcesModel::global()->passiveMessage(msg);
    });
}

void WakkaObject::copyTextToClipboard(const QString &text)
{
    QClipboard *clipboard = QGuiApplication::clipboard();
    clipboard->setText(text);
}

QUrl WakkaObject::searchUrl(const QString &searchText)
{
    KUriFilterData filterData(searchText);
    if (KUriFilter::self()->filterSearchUri(filterData, KUriFilter::NormalTextFilter)) {
        return filterData.uri();
    }
    return {};
}

QString WakkaObject::mimeTypeComment(const QString &mimeTypeName)
{
    QMimeDatabase db;
    QMimeType mimeType = db.mimeTypeForName(mimeTypeName);
    if (mimeType.isValid()) {
        return mimeType.comment();
    }
    return mimeTypeName;
}

Q_GLOBAL_STATIC_WITH_ARGS(const bool, s_weAreOnPlasma, (qgetenv("XDG_CURRENT_DESKTOP") == "KDE"))

void WakkaObject::promptReboot()
{
    if (!s_weAreOnPlasma) {
        qCWarning(WAKKA_LOG) << "Cannot prompt for reboot outside of Plasma";
    }
    auto method = QDBusMessage::createMethodCall(QStringLiteral("org.kde.LogoutPrompt"),
                                                 QStringLiteral("/LogoutPrompt"),
                                                 QStringLiteral("org.kde.LogoutPrompt"),
                                                 QStringLiteral("promptReboot"));
    QDBusConnection::sessionBus().asyncCall(method);
}

void WakkaObject::rebootNow()
{
    const auto backends = ResourcesModel::global()->backends();
    for (auto backend : backends) {
        backend->aboutTo(AbstractResourcesBackend::Reboot);
    }

    QDBusMessage method;
    if (*s_weAreOnPlasma) {
        method = QDBusMessage::createMethodCall(QStringLiteral("org.kde.Shutdown"),
                                                QStringLiteral("/Shutdown"),
                                                QStringLiteral("org.kde.Shutdown"),
                                                QStringLiteral("logoutAndReboot"));
    } else {
        method = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"),
                                                QStringLiteral("/org/freedesktop/login1"),
                                                QStringLiteral("org.freedesktop.login1.Manager"),
                                                QStringLiteral("Reboot"));
        method.setArguments({true /*interactive*/});
    }
    QDBusConnection::sessionBus().asyncCall(method);
}

void WakkaObject::shutdownNow()
{
    bool shouldRebootFirst = false;
    const auto backends = ResourcesModel::global()->backends();
    for (auto backend : backends) {
        if (backend->needsRebootForPowerOffAction()) {
            shouldRebootFirst = true;
            break;
        }
    }

    for (auto backend : backends) {
        backend->aboutTo(AbstractResourcesBackend::PowerOff);
    }

    QDBusMessage method;
    if (*s_weAreOnPlasma) {
        method = QDBusMessage::createMethodCall(QStringLiteral("org.kde.Shutdown"),
                                                QStringLiteral("/Shutdown"),
                                                QStringLiteral("org.kde.Shutdown"),
                                                shouldRebootFirst ? QStringLiteral("logoutAndReboot") : QStringLiteral("logoutAndShutdown"));
    } else {
        method = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"),
                                                QStringLiteral("/org/freedesktop/login1"),
                                                QStringLiteral("org.freedesktop.login1.Manager"),
                                                shouldRebootFirst ? QStringLiteral("Reboot") : QStringLiteral("PowerOff"));
        method.setArguments({true /*interactive*/});
    }
    QDBusConnection::sessionBus().asyncCall(method);
}

QString WakkaObject::describeSources() const
{
    return mainWindow()->property("describeSources").toString();
}

InlineMessage *WakkaObject::homePageMessage() const
{
    return m_homePageMessage.get();
}

int WakkaObject::sidebarWidth() const
{
    KConfigGroup grp(KSharedConfig::openStateConfig(), u"MainWindow"_s);
    return grp.readEntry(u"sidebarWidth"_s, -1);
}

void WakkaObject::setSidebarWidth(int width)
{
    if (width == sidebarWidth()) {
        return;
    }
    KConfigGroup grp(KSharedConfig::openStateConfig(), u"MainWindow"_s);
    grp.writeEntry(u"sidebarWidth"_s, width);
    Q_EMIT sidebarWidthChanged(width);
}

#include "WakkaObject.moc"
#include "moc_WakkaObject.cpp"
