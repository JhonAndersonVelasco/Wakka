/*
 *   SPDX-FileCopyrightText: 2012 Aleix Pol Gonzalez <aleixpol@blue-systems.com>
 *
 *   SPDX-License-Identifier: LGPL-2.0-or-later
 */

#pragma once

#include <QPointer>
#include <QUrl>

#include "Category/Category.h"
#include <QQuickView>

class AbstractResource;
class Category;
class KStatusNotifierItem;
class QAction;
class QMenu;
class QWindow;
class QTimer;
class QQmlApplicationEngine;
class CachedNetworkAccessManagerFactory;
class TransactionsJob;
class InlineMessage;
class JavMaintenanceManager;
class KNotification;
class JavPreferences;

#define WAKKA_BASE_URL "qrc:/qt/qml/org/javos/wakka/qml"

class WakkaObject : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.javos.wakka")
    Q_PROPERTY(bool isRoot READ isRoot CONSTANT)
    Q_PROPERTY(QQuickWindow *mainWindow READ mainWindow CONSTANT)
    Q_PROPERTY(InlineMessage *homePageMessage READ homePageMessage NOTIFY homeMessageChanged)
    Q_PROPERTY(int sidebarWidth READ sidebarWidth WRITE setSidebarWidth NOTIFY sidebarWidthChanged)

public:
    explicit WakkaObject(const QVariantMap &initialProperties);
    ~WakkaObject() override;

    QStringList modes() const;

    bool eventFilter(QObject *object, QEvent *event) override;

    Q_SCRIPTABLE static QString iconName(const QIcon &icon);

    void loadTest(const QUrl &url);

    static bool isRoot();
    QQuickWindow *mainWindow() const;
    void showError(const QString &msg);
    Q_INVOKABLE void copyTextToClipboard(const QString &text);
    Q_INVOKABLE QUrl searchUrl(const QString &searchText);
    Q_INVOKABLE QString mimeTypeComment(const QString &mimeTypeName);

    QString describeSources() const;
    Q_SCRIPTABLE void restore();
    [[nodiscard]] InlineMessage *homePageMessage() const;

    int sidebarWidth() const;
    void setSidebarWidth(int width);

    Q_SCRIPTABLE bool quitWhenIdle();

public Q_SLOTS:
    void toggleWindowVisibility();
    void quitCompletely();
    void openApplication(const QUrl &app);
    void openMimeType(const QString &mime);
    void openCategory(const QString &category);
    void openMode(const QString &mode);
    void openLocalPackage(const QUrl &localfile);
    void startHeadlessUpdate();
    Q_SCRIPTABLE void NotifyEvent(const QString &urgency, const QString &title, const QString &body);
    Q_SCRIPTABLE void RefreshUpdates();

    void promptReboot();
    void rebootNow();
    void shutdownNow();
    void reconsiderQuit();

private Q_SLOTS:
    void switchApplicationLanguage();

Q_SIGNALS:
    void openSearch(const QString &search);
    void openApplicationInternal(AbstractResource *app);
    void listMimeInternal(const QString &mime);
    void listCategoryInternal(const std::shared_ptr<Category> &cat);

    void unableToFind(const QString &resid);
    void
    openErrorPage(const QString &errorMessage, const QString &errorExplanation, const QString &buttonText, const QString &buttonIcon, const QString &buttonURL);
    void homeMessageChanged();
    void sidebarWidthChanged(int width);

private:
    bool isBusy() const;
    void showLoadingPage();
    void initMainWindow(QQuickWindow *mainWindow);
    void setupPersistentTray();
    void updateTrayMenuState();
    void updateTrayUpdatesStatus(int count);
    void updateUpdateNotification(int count);
    void closeUpdateNotification();
    void showUpdateNotification(const QString &title, const QString &text);
    void remindAboutPendingUpdates();
    void setupNotificationListeners();
    void sendDesktopNotification(const QString &eventId, const QString &title, const QString &body, bool isError = false);
    QQmlApplicationEngine *engine() const
    {
        return m_engine.get();
    }

    std::unique_ptr<QQmlApplicationEngine, QScopedPointerDeleteLater> m_engine;
    std::unique_ptr<QQuickWindow> m_mainWindow;
    std::unique_ptr<CachedNetworkAccessManagerFactory> m_networkAccessManagerFactory;
    std::unique_ptr<KStatusNotifierItem, QScopedPointerDeleteLater> m_sni;
    std::unique_ptr<InlineMessage> m_homePageMessage;
    JavMaintenanceManager *m_maintenance = nullptr;
    JavPreferences *m_prefs = nullptr;
    QAction *m_toggleVisibilityAction = nullptr;
    QAction *m_bgUpdateAction = nullptr;
    QAction *m_syncCacheAction = nullptr;
    QAction *m_cleanerTrayAction = nullptr;
    QAction *m_malwareTrayAction = nullptr;
    QAction *m_schedulerTrayAction = nullptr;
    QAction *m_quitTrayAction = nullptr;
    QTimer *m_updateReminderTimer = nullptr;
    QPointer<KNotification> m_updateNotification;
    int m_currentUpdateCount = 0;
    int m_lastNotifiedUpdates = -1;
    bool m_forceQuit = false;
    bool m_isDeleting = false;
};
