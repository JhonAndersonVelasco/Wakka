pragma ComponentBehavior: Bound

import QtQml.Models
import QtQuick
import QtNetwork
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.javos.wakka as Wakka
import org.javos.wakka.app as WakkaApp
import org.kde.kirigami as Kirigami
import org.kde.config as KConfig

Kirigami.ApplicationWindow {
    id: window

    property string currentTopLevel

    readonly property string topBrowsingComp: "BrowsingPage.qml"
    readonly property string topInstalledComp: "InstalledPage.qml"
    readonly property string topSearchComp: "SearchPage.qml"
    readonly property string topUpdateComp: "UpdatesPage.qml"
    readonly property string topLocalPkgComp: "LocalPackagePage.qml"
    readonly property string topCleanerComp: "CleanerPage.qml"
    readonly property string topMalwareComp: "MalwarePage.qml"
    readonly property string topSchedulerComp: "SchedulerPage.qml"
    readonly property string topSourcesComp: "SourcesPage.qml"
    readonly property string topAboutComp: "AboutPage.qml"

    objectName: "WakkaMainWindow"
    title: leftPage?.title ?? ""

    width: Kirigami.Units.gridUnit * 54
    height: Kirigami.Units.gridUnit * 39

    visible: true

    minimumWidth: Kirigami.Units.gridUnit * 52
    minimumHeight: Kirigami.Units.gridUnit * 35

    pageStack.globalToolBar.style: Kirigami.ApplicationHeaderStyle.ToolBar
    pageStack.globalToolBar.showNavigationButtons: pageStack.currentIndex === 0 ? Kirigami.ApplicationHeaderStyle.None : Kirigami.ApplicationHeaderStyle.ShowBackButton
    pageStack.columnView.columnResizeMode: Kirigami.ColumnView.SingleColumn
    
    readonly property Item leftPage: window.pageStack.depth > 0 ? window.pageStack.get(0) : null

    Loader {
        sourceComponent: KConfig.WindowStateSaver {
            configGroupName: "MainWindow"
        }
        active: window.visible
    }

    Component.onCompleted: {
        if (app.isRoot) {
            messagesSheet.addMessage(i18n("Running as <em>root</em> is discouraged and unnecessary."));
        }

        if (NetworkInformation.reachability !== NetworkInformation.Reachability.Online) {
            connectionDialog.open();
        }
    }

    // This property is queried from C++, do not remove it
    readonly property string describeSources: feedbackLoader.item?.describeDataSources ?? ""
    Loader {
        id: feedbackLoader
        active: typeof WakkaApp.UserFeedbackSettings !== "undefined"
        source: "Feedback.qml"
    }

    Kirigami.PagePool {
        id: globalPool
    }

    TopLevelPageData {
        id: featuredAction
        icon.name: "go-home"
        text: prefs.t("nav.home", prefs.rev, i18n("&Home"))
        component: topBrowsingComp
        objectName: "wakka"
    }

    TopLevelPageData {
        id: searchAction
        visible: enabled
        enabled: !window.wideScreen
        icon.name: "search"
        text: prefs.t("nav.search", prefs.rev, i18n("&Search"))
        component: topSearchComp
        objectName: "search"
        shortcut: StandardKey.Find
    }
    TopLevelPageData {
        id: installedAction
        icon.name: "view-list-details"
        text: prefs.t("nav.installed", prefs.rev, i18n("&Installed"))
        component: topInstalledComp
        objectName: "installed"
    }
    TopLevelPageData {
        id: updateAction

        icon.name: Wakka.ResourcesModel.updatesCount <= 0
            ? "update-none"
            : (Wakka.ResourcesModel.hasSecurityUpdates ? "update-high" : "update-low")

        text: Wakka.ResourcesModel.fetchingUpdatesProgress !== 100
            ? prefs.t("nav.updates_fetching", prefs.rev, i18n("&Updates (Fetching…)"))
            : prefs.t("nav.updates", prefs.rev, i18n("&Updates"))

        component: topUpdateComp
        objectName: "update"
    }
    TopLevelPageData {
        id: localPkgAction
        icon.name: "package-x-generic"
        text: prefs.t("nav.localpkg", prefs.rev, i18n("Paquetes Locales"))
        component: topLocalPkgComp
        objectName: "localpkg"
    }
    TopLevelPageData {
        id: cleanerAction
        icon.name: "edit-clear-all"
        text: prefs.t("nav.cleaner", prefs.rev, i18n("Limpieza Profunda"))
        component: topCleanerComp
        objectName: "cleaner"
    }
    TopLevelPageData {
        id: malwareAction
        icon.name: "security-high"
        text: prefs.t("nav.malware", prefs.rev, i18n("Seguridad / Malware"))
        component: topMalwareComp
        objectName: "malware"
    }
    TopLevelPageData {
        id: schedulerAction
        icon.name: "chronometer"
        text: prefs.t("nav.scheduler", prefs.rev, i18n("Programador"))
        component: topSchedulerComp
        objectName: "scheduler"
    }
    TopLevelPageData {
        id: aboutAction
        icon.name: "help-feedback"
        text: prefs.t("nav.about", prefs.rev, i18n("&About"))
        component: topAboutComp
        objectName: "about"
        shortcut: StandardKey.HelpContents
    }
    TopLevelPageData {
        id: sourcesAction
        icon.name: "configure"
        text: prefs.t("nav.settings", prefs.rev, i18n("S&ettings"))
        component: topSourcesComp
        objectName: "sources"
        shortcut: StandardKey.Preferences
    }

    Shortcut {
        id: refreshKey
        autoRepeat: false
        sequences: [StandardKey.Refresh]
        onActivated: refreshAction.trigger()
    }
    Kirigami.Action {
        id: refreshAction
        readonly property Wakka.WakkaAction action: Wakka.ResourcesModel.updateAction
        text: action.text
        icon.name: "view-refresh"
        onTriggered: action.trigger()
        enabled: action.enabled
        // Don't need to show this action on mobile since you can pull down
        // on the view to refresh, which is the common and expected behavior
        // on that platform - but is not possible on desktop
        visible: !Kirigami.Settings.isMobile
        tooltip: action.toolTip
        shortcut: refreshKey.nativeText
    }

    Connections {
        target: app

        function onOpenApplicationInternal(app) {
            Navigation.clearStack()
            Navigation.openApplication(app)
        }

        function onListMimeInternal(mime)  {
            currentTopLevel = topBrowsingComp;
            Navigation.openApplicationMime(mime)
        }

        function onListCategoryInternal(cat)  {
            currentTopLevel = topBrowsingComp;
            Navigation.openCategory(cat)
        }

        function onOpenSearch(search) {
            Navigation.clearStack()
            Navigation.openApplicationList({ search })
        }

        function onOpenErrorPage(errorMessage, errorExplanation, buttonText, buttonIcon, buttonUrl) {
            Navigation.clearStack()
            console.warn(`Error: ${errorMessage}\n${errorExplanation}\nPlease visit ${buttonUrl}`)
            window.pageStack.push(errorPageComponent, { title: i18n("Error"), errorMessage, errorExplanation, buttonText, buttonIcon, buttonUrl })
        }

        function onUnableToFind(resid) {
            messagesSheet.addMessage(i18n("Unable to find resource: %1", resid));
            Navigation.openHome()
        }
    }

    Connections {
        target: Wakka.ResourcesModel

        function onSwitchToUpdates() {
            window.currentTopLevel = topUpdateComp
        }
        function onPassiveMessage(message) {
            if (message.startsWith("JAV_NOTIFY_SUCCESS:") || message.startsWith("JAV_NOTIFY_ERROR:")) {
                return;
            }
            messagesSheet.addMessage(message);
        }
    }


    footer: footerLoader.item

    Loader {
        id: footerLoader
        active: !window.wideScreen
        sourceComponent: Kirigami.NavigationTabBar {
            actions: [
                featuredAction,
                searchAction,
                installedAction,
                updateAction,
            ]
            Component.onCompleted: {
                // Exclusivity is already handled by the actions. This prevents BUG:448460
                tabGroup.exclusive = false
            }
        }
    }

    Component {
        id: errorPageComponent
        Kirigami.Page {
            id: page
            property string errorMessage: ""
            property string errorExplanation: ""
            property string buttonText: ""
            property string buttonIcon: ""
            property string buttonUrl: ""
            readonly property bool isHome: true

            Kirigami.PlaceholderMessage {
                anchors.centerIn: parent
                width: parent.width - (Kirigami.Units.gridUnit * 2)
                visible: page.errorMessage !== ""
                type: Kirigami.PlaceholderMessage.Type.Actionable // All error messages must be actionable
                icon.name: "emblem-warning"
                text: page.errorMessage
                explanation: page.errorExplanation
                helpfulAction: Kirigami.Action {
                    icon.name: page.buttonIcon
                    text: page.buttonText
                    enabled: page.buttonText.length > 0 && page.buttonUrl.length > 0
                    onTriggered: {
                        Qt.openUrlExternally(page.buttonUrl)
                    }
                }
                onLinkActivated: link => Qt.openUrlExternally(link)
            }
        }
    }

    Component {
        id: proceedDialog
        Kirigami.OverlaySheet {
            id: sheet
            parent: window.QQC2.Overlay.overlay
            showCloseButton: false
            implicitWidth: Kirigami.Units.gridUnit * 30
            implicitHeight: Math.min(parent.height - Kirigami.Units.gridUnit * 6,
                                     dialogContent.implicitHeight + Kirigami.Units.gridUnit * 8)
            property QtObject transaction
            property alias description: descriptionLabel.text
            property bool acted: false

            // No need to add our own ScrollView since OverlaySheet includes
            // one automatically.
            // But we do need to put the label into a Layout of some sort so we
            // can limit the width of the sheet.
            ColumnLayout {
                id: dialogContent
                QQC2.Label {
                    id: descriptionLabel

                    Layout.fillWidth: true
                    Layout.maximumWidth: Kirigami.Units.gridUnit * 20

                    textFormat: Text.StyledText
                    wrapMode: Text.WordWrap
                }
            }

            footer: RowLayout {

                Item { Layout.fillWidth : true }

                QQC2.Button {
                    text: i18n("Proceed")
                    icon.name: "dialog-ok"
                    onClicked: {
                        transaction.proceed()
                        sheet.acted = true
                        sheet.close()
                    }
                    Keys.onEnterPressed: clicked()
                    Keys.onReturnPressed: clicked()
                }

                QQC2.Button {
                    Layout.alignment: Qt.AlignRight
                    text: i18n("Cancel")
                    icon.name: "dialog-cancel"
                    onClicked: {
                        transaction.cancel()
                        sheet.acted = true
                        sheet.close()
                    }
                    Keys.onEscapePressed: clicked()
                }
            }

            onVisibleChanged: if(!visible) {
                sheet.destroy(1000)
                if (!sheet.acted) {
                    transaction.cancel()
                }
            }
        }
    }

    Component {
        id: distroErrorMessageDialog
        Kirigami.OverlaySheet {
            id: sheet
            property alias message: messageLabel.text

            // No need to add our own ScrollView since OverlaySheet includes
            // one automatically.
            // But we do need to put the label into a Layout of some sort so we
            // can limit the width of the sheet.
            ColumnLayout {
                spacing: Kirigami.Units.largeSpacing

                // Selectable so that the message can be copied into a bug report
                Kirigami.SelectableLabel {
                    id: messageLabel

                    Layout.fillWidth: true
                    Layout.maximumWidth: Kirigami.Units.gridUnit * 20

                    textFormat: TextEdit.RichText
                    wrapMode: TextEdit.WordWrap
                }

                Kirigami.UrlButton {
                    Layout.fillWidth: true
                    text: i18nc("@info %1 is the name of the operating system", "Report this issue to %1", Wakka.ResourcesModel.distroName)
                    url: Wakka.ResourcesModel.distroBugReportUrl()
                }
            }

            onVisibleChanged: if (!visible) {
                sheet.destroy(1000)
            }
        }
    }

    Kirigami.PromptDialog {
        id: connectionDialog

        dialogType: Kirigami.PromptDialog.Warning

        title: i18nc("@title:dialog", "Wakka is Offline")
        subtitle: i18nc("@info", "Please connect to a network to install applications and update the system.")

        standardButtons: Kirigami.Dialog.Ok

    }

    Kirigami.Dialog {
        id: messagesSheet

        padding: Kirigami.Units.largeSpacing
        property bool showTechnicalDetails: false

        function addMessage(message: string) {
            messages.append({message});
            app.restore();
        }

        title: messagesSheet.showTechnicalDetails ? (messages.count > 1 ? i18n("Error %1 of %2", messagesSheetView.currentIndex + 1, messages.count) : i18n("Error")) : i18n("Update Issue")

        // No need to add our own ScrollView since OverlaySheet includes
        // one automatically.
        // But we do need to put the label into a Layout of some sort so we
        // can limit the width of the sheet.
        ColumnLayout {
            QQC2.Label {
                id: friendlyMessage
                visible: !messagesSheet.showTechnicalDetails
                Layout.fillWidth: true
                text: i18n("There was an issue during the update or installation process. Please try again later.")
                wrapMode: Text.WordWrap
            }

            StackLayout {
                id: messagesSheetView
                visible: messagesSheet.showTechnicalDetails
                Layout.fillWidth: true
                Layout.bottomMargin: Kirigami.Units.gridUnit

                Repeater {
                    // roles: {
                    //   message: string
                    // }
                    model: ListModel {
                        id: messages

                        onCountChanged: {
                            messagesSheet.visible = (count > 0) && !connectionDialog.visible;
                            if (count > 0 && messagesSheetView.currentIndex === -1) {
                                messagesSheetView.currentIndex = 0;
                            }
                        }
                    }

                    delegate: QQC2.Label {
                        required property string message
                        text: message
                        textFormat: Text.StyledText
                        wrapMode: Text.WordWrap
                    }
                }
            }
        }
        customFooterActions: [
            Kirigami.Action {
                text: i18nc("@action:button", "Show Previous")
                icon.name: "go-previous"
                visible: messagesSheet.showTechnicalDetails && messages.count > 1
                enabled: visible && messagesSheetView.currentIndex > 0
                onTriggered: {
                    if (messagesSheetView.currentIndex > 0) {
                        messagesSheetView.currentIndex--;
                    }
                }
            },
            Kirigami.Action {
                text: i18nc("@action:button", "Show Next")
                icon.name: "go-next"
                visible: messagesSheet.showTechnicalDetails && messages.count > 1
                enabled: visible && messagesSheetView.currentIndex < messages.count - 1
                onTriggered: {
                    if (messagesSheetView.currentIndex < messages.count) {
                        messagesSheetView.currentIndex++;
                    }
                }
            },
            Kirigami.Action {
                visible: !messagesSheet.showTechnicalDetails
                text: i18n("See Technical Details")
                icon.name: "view-process-system"
                onTriggered: {
                    messagesSheet.showTechnicalDetails = true;
                }
            },
            Kirigami.Action {
                visible: messagesSheet.showTechnicalDetails
                text: i18n("Copy to Clipboard")
                icon.name: "edit-copy"
                onTriggered: {
                    app.copyTextToClipboard(messages.get(messagesSheetView.currentIndex).message);
                }
            }
        ]

        onVisibleChanged: if (!visible) {
            messagesSheetView.currentIndex = -1;
            messages.clear();
            messagesSheet.showTechnicalDetails = false;
        }
    }

    Instantiator {
        model: Wakka.TransactionModel

        delegate: Connections {
            required property Wakka.Transaction transaction

            target: transaction

            function onProceedRequest(title, description) {
                const dialog = proceedDialog.createObject(window, { transaction, title, description })
                dialog.open()
                app.restore()
            }

            function onPassiveMessage(message) {
                messagesSheet.addMessage(message);
            }

            function onDistroErrorMessage(message, actions) {
                const dialog = distroErrorMessageDialog.createObject(window, { title: i18n("Error"), transaction, message })
                dialog.open()
                app.restore()
            }

            function onWebflowStarted(url) {
                const component = Qt.createComponent("WebflowDialog.qml");
                if (component.status === Component.Error) {
                    Qt.openUrlExternally(url);
                    console.error("Webflow Error", component.errorString())
                } else if (component.status === Component.Ready) {
                    const sheet = component.createObject(window, { transaction, url });
                    sheet.open()
                }
                component.destroy();
            }
        }
    }

    WakkaApp.PowerManagementInterface {
        reason: Wakka.TransactionModel.mainTransactionText
        preventSleep: Wakka.TransactionModel.count > 0
    }

    contextDrawer: Kirigami.ContextDrawer {}

    globalDrawer: WakkaDrawer {
        wideScreen: window.wideScreen
    }

    onCurrentTopLevelChanged: {
        pageStack.clear();
        if (currentTopLevel) {
            const pageUrl = globalPool.loadPage(currentTopLevel);
            pageStack.push(pageUrl);
        }
        globalDrawer.forceSearchFieldFocus();
    }

    WakkaApp.UnityLauncher {
        launcherId: "org.javos.wakka.desktop"
        progressVisible: Wakka.TransactionModel.count > 0
        progress: Wakka.TransactionModel.progress
    }
}
