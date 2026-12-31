pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.javos.wakka as Wakka
import org.kde.kcmutils as KCMUtils
import org.kde.kirigami as Kirigami
import org.kde.kirigami.delegates as KD
import org.kde.kitemmodels as KItemModels

WakkaPage {
    id: page

    property string search
    readonly property string name: title

    clip: true
    title: prefs.t("settings.title", prefs.rev, i18n("Settings"))

    Kirigami.Action {
        id: configureUpdatesAction
        text: prefs.t("settings.configure_updates", prefs.rev, i18n("Configure Updates…"))
        displayHint: Kirigami.DisplayHint.AlwaysHide
        onTriggered: {
            KCMUtils.KCMLauncher.openSystemSettings("kcm_updates");
        }
    }

    actions: feedbackLoader.item?.actions ?? [configureUpdatesAction]

    header: ColumnLayout {
        spacing: Kirigami.Units.smallSpacing

        Kirigami.AbstractCard {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.largeSpacing
            contentItem: ColumnLayout {
                spacing: Kirigami.Units.smallSpacing

                QQC2.ToolButton {
                    id: repositoriesExpanded
                    Layout.fillWidth: true
                    text: prefs.t("settings.repositories", prefs.rev, i18n("Pacman repositories"))
                    icon.name: checked ? "go-down" : "go-next"
                    checkable: true
                    checked: false
                }

                Kirigami.FormLayout {
                    visible: repositoriesExpanded.checked
                    Layout.fillWidth: true

                    Kirigami.InlineMessage {
                        Layout.fillWidth: true
                        type: Kirigami.MessageType.Warning
                        text: prefs.t("settings.repo_warning", prefs.rev, i18n("Third-party repositories can replace Arch packages and require their own trusted signing keys. Verify the repository and its keyring before adding it."))
                    }

                    RowLayout {
                        Kirigami.FormData.label: prefs.t("settings.repo_name", prefs.rev, i18n("Repository name:"))
                        Layout.fillWidth: true
                        QQC2.TextField {
                            id: repositoryNameField
                            placeholderText: "garuda"
                            Layout.preferredWidth: 140
                        }
                        QQC2.ComboBox {
                            id: repositorySourceType
                            model: [
                                { text: prefs.t("settings.repo_server", prefs.rev, i18n("Server URL")), value: "server" },
                                { text: prefs.t("settings.repo_include", prefs.rev, i18n("Include file")), value: "include" }
                            ]
                            textRole: "text"
                            valueRole: "value"
                        }
                    }

                    QQC2.TextField {
                        Kirigami.FormData.label: repositorySourceType.currentValue === "include"
                            ? prefs.t("settings.repo_include", prefs.rev, i18n("Include file"))
                            : prefs.t("settings.repo_server", prefs.rev, i18n("Server URL"))
                        id: repositorySourceField
                        placeholderText: repositorySourceType.currentValue === "include"
                            ? "/etc/pacman.d/chaotic-mirrorlist"
                            : "https://mirror.example/$repo/os/$arch"
                        Layout.fillWidth: true
                    }
                    Flow {
                        Kirigami.FormData.label: " "
                        spacing: Kirigami.Units.smallSpacing
                        Layout.fillWidth: true
                        QQC2.Button {
                            text: prefs.t("settings.repo_garuda_preset", prefs.rev, i18n("Garuda preset"))
                            icon.name: "preferences-desktop-theme-global"
                            onClicked: {
                                repositoryNameField.text = "garuda"
                                repositorySourceType.currentIndex = 1
                                repositorySourceField.text = "/etc/pacman.d/chaotic-mirrorlist"
                            }
                        }
                        QQC2.Button {
                            text: prefs.t("settings.repo_add", prefs.rev, i18n("Add repository"))
                            icon.name: "list-add"
                            enabled: !maintenance.systemConfigBusy
                            onClicked: maintenance.addPacmanRepository(repositoryNameField.text.trim(),
                                                                        repositorySourceType.currentValue,
                                                                        repositorySourceField.text.trim())
                        }
                    }

                    Repeater {
                        model: maintenance.managedPacmanRepositories
                        delegate: RowLayout {
                            required property var modelData
                            Layout.fillWidth: true
                            QQC2.Label {
                                text: "[" + modelData.name + "]  " + modelData.details
                                elide: Text.ElideMiddle
                                Layout.fillWidth: true
                            }
                            QQC2.Button {
                                icon.name: "edit-delete"
                                text: prefs.t("settings.repo_remove", prefs.rev, i18n("Remove"))
                                enabled: !maintenance.systemConfigBusy
                                onClicked: maintenance.removePacmanRepository(modelData.name)
                            }
                        }
                    }

                    QQC2.Label {
                        visible: maintenance.systemConfigStatus.length > 0
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: maintenance.systemConfigStatus
                    }
                }
            }
        }

        Kirigami.AbstractCard {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.largeSpacing
            contentItem: ColumnLayout {
                spacing: Kirigami.Units.smallSpacing

                QQC2.ToolButton {
                    id: reflectorExpanded
                    Layout.fillWidth: true
                    text: prefs.t("settings.reflector", prefs.rev, i18n("Mirror list (Reflector)"))
                    icon.name: checked ? "go-down" : "go-next"
                    checkable: true
                    checked: false
                }

                ColumnLayout {
                    visible: reflectorExpanded.checked
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing

                    QQC2.Label {
                        text: prefs.t("settings.reflector_description", prefs.rev, i18n("Choose recent HTTPS mirrors and sort them by speed or synchronization age."))
                        wrapMode: Text.WordWrap
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        QQC2.Label {
                            text: prefs.t("settings.reflector_latest", prefs.rev, i18n("Latest mirrors:"))
                        }
                        QQC2.ComboBox {
                            id: reflectorLatest
                            model: [5, 10, 20, 50]
                            currentIndex: 1
                        }
                        QQC2.TextField {
                            id: reflectorCountry
                            placeholderText: prefs.t("settings.reflector_country", prefs.rev, i18n("Country, optional (e.g. Colombia)"))
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        QQC2.Label {
                            text: prefs.t("settings.reflector_options", prefs.rev, i18n("Sort and run:"))
                        }
                        QQC2.ComboBox {
                            id: reflectorSort
                            model: [
                                { text: prefs.t("settings.reflector_rate", prefs.rev, i18n("Fastest")), value: "rate" },
                                { text: prefs.t("settings.reflector_age", prefs.rev, i18n("Most recently synced")), value: "age" },
                                { text: prefs.t("settings.reflector_score", prefs.rev, i18n("Best score")), value: "score" }
                            ]
                            textRole: "text"
                            valueRole: "value"
                            Layout.fillWidth: true
                            Layout.minimumWidth: 0
                        }
                        QQC2.Button {
                            text: prefs.t("settings.reflector_run", prefs.rev, i18n("Run Reflector"))
                            icon.name: "view-refresh"
                            enabled: !maintenance.systemConfigBusy && maintenance.reflectorAvailable
                            onClicked: maintenance.runReflector([5, 10, 20, 50][reflectorLatest.currentIndex],
                                                                reflectorCountry.text.trim(),
                                                                reflectorSort.currentValue)
                        }
                    }

                    QQC2.Label {
                        visible: !maintenance.reflectorAvailable
                        Layout.fillWidth: true
                        Layout.minimumWidth: 0
                        wrapMode: Text.WordWrap
                        text: prefs.t("settings.reflector_missing", prefs.rev, i18n("Reflector is not installed. Install the optional reflector package to use this feature."))
                    }
                }
            }
        }

        Kirigami.AbstractCard {
            Layout.fillWidth: true
            Layout.margins: Kirigami.Units.largeSpacing

            contentItem: Kirigami.FormLayout {
                Layout.fillWidth: true

                Kirigami.Heading {
                    Kirigami.FormData.isSection: true
                    text: prefs.t("settings.general_header", prefs.rev)
                }

                QQC2.ComboBox {
                    Kirigami.FormData.label: prefs.t("settings.theme", prefs.rev)
                    model: [
                        { text: prefs.t("settings.theme.system", prefs.rev), value: "system" },
                        { text: prefs.t("settings.theme.light", prefs.rev), value: "light" },
                        { text: prefs.t("settings.theme.dark", prefs.rev), value: "dark" }
                    ]
                    textRole: "text"
                    valueRole: "value"
                    currentIndex: prefs.theme === "light" ? 1 : (prefs.theme === "dark" ? 2 : 0)
                    onActivated: prefs.theme = currentValue
                }

                QQC2.ComboBox {
                    Kirigami.FormData.label: prefs.t("settings.language", prefs.rev)
                    model: [
                        { text: prefs.t("settings.lang.auto", prefs.rev), value: "auto" },
                        { text: prefs.t("settings.lang.es", prefs.rev), value: "es" },
                        { text: prefs.t("settings.lang.en", prefs.rev), value: "en" }
                    ]
                    textRole: "text"
                    valueRole: "value"
                    currentIndex: prefs.language === "es" ? 1 : (prefs.language === "en" ? 2 : 0)
                    onActivated: prefs.language = currentValue
                }

                QQC2.SpinBox {
                    Kirigami.FormData.label: prefs.t("settings.package_versions", prefs.rev, i18n("Previous package versions"))
                    from: 0
                    to: 3
                    value: prefs.packageVersionsToKeep
                    editable: false
                    onValueModified: prefs.packageVersionsToKeep = value
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    opacity: 0.75
                    font: Kirigami.Theme.smallFont
                    text: prefs.t("settings.package_versions_hint", prefs.rev,
                                  i18n("Keep this many previous package versions in Pacman’s cache for rollback."))
                }

                QQC2.CheckBox {
                    Kirigami.FormData.label: prefs.t("settings.autostart_label", prefs.rev)
                    text: prefs.t("settings.autostart", prefs.rev)
                    checked: prefs.autostartEnabled
                    onToggled: prefs.autostartEnabled = checked
                }

                Flow {
                    Kirigami.FormData.label: prefs.t("settings.locales_label", prefs.rev)
                    spacing: Kirigami.Units.smallSpacing
                    Layout.fillWidth: true

                    QQC2.Button {
                        icon.name: "folder-open"
                        text: prefs.t("settings.edit_locales", prefs.rev)
                        onClicked: prefs.openLocalesFolder()
                    }
                    QQC2.Button {
                        icon.name: "view-refresh"
                        text: prefs.t("settings.reload_locales", prefs.rev)
                        onClicked: prefs.reloadTranslations()
                    }
                }

                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    opacity: 0.75
                    font: Kirigami.Theme.smallFont
                    text: prefs.t("settings.locales_hint", prefs.rev)
                }
            }
        }

        Repeater {
            model: Wakka.SourcesModel.sources

            delegate: Kirigami.InlineMessage {
                id: delegate

                required property Wakka.AbstractSourcesBackend modelData

                Layout.fillWidth: true
                Layout.margins: Kirigami.Units.smallSpacing
                text: modelData.inlineAction?.toolTip ?? ""
                visible: modelData.inlineAction?.visible ?? false
                actions: Kirigami.Action {
                    icon.name: delegate.modelData.inlineAction?.iconName ?? ""
                    text: delegate.modelData.inlineAction?.text ?? ""
                    onTriggered: delegate.modelData.inlineAction?.trigger()
                }
            }
        }
    }

    ListView {
        id: sourcesView
        model: KItemModels.KSortFilterProxyModel {
            sourceModel: Wakka.SourcesModel
            filterString: page.search
            filterCaseSensitivity: Qt.CaseInsensitive
        }

        Component.onCompleted: Qt.callLater(Wakka.SourcesModel.showingNow)
        currentIndex: -1
        pixelAligned: true
        section.property: "sourceName"
        section.delegate: Kirigami.ListSectionHeader {
            id: backendItem

            required property string section

            height: Math.ceil(Math.max(Kirigami.Units.gridUnit * 2.5, contentItem.implicitHeight))

            readonly property Wakka.AbstractSourcesBackend backend: Wakka.SourcesModel.sourcesBackendByName(section)
            readonly property Wakka.AbstractResourcesBackend resourcesBackend: backend.resourcesBackend
            readonly property bool isDefault: Wakka.ResourcesModel.currentApplicationBackend === resourcesBackend

            width: sourcesView.width

            Connections {
                target: backendItem.backend
                function onPassiveMessage(message) {
                    window.showPassiveNotification(message)
                }
                function onProceedRequest(title, description) {
                    const dialog = sourceProceedDialog.createObject(window, {
                        sourcesBackend: backendItem.backend,
                        title,
                        description,
                    })
                    dialog.open()
                }
            }

            contentItem: RowLayout {
                spacing: Kirigami.Units.smallSpacing

                Kirigami.Heading {
                    text: resourcesBackend.displayName
                    level: 3
                    font.weight: backendItem.isDefault ? Font.Bold : Font.Normal
                }

                Kirigami.ActionToolBar {
                    id: actionBar

                    alignment: Qt.AlignRight

                    Kirigami.Action {
                        id: isDefaultbackendLabelAction

                        visible: backendItem.isDefault
                        displayHint: Kirigami.DisplayHint.KeepVisible
                        displayComponent: Kirigami.Heading {
                            text: i18n("Default Source")
                            level: 3
                            font.weight: Font.Bold
                        }
                    }

                    Kirigami.Action {
                        id: addSourceAction
                        text: i18n("Add Source…")
                        icon.name: "list-add"
                        visible: backendItem.backend && backendItem.backend.supportsAdding

                        onTriggered: {
                            const addSourceDialog = dialogComponent.createObject(window, {
                                displayName: backendItem.backend.resourcesBackend.displayName,
                            })
                            addSourceDialog.open()
                        }
                    }

                    Component {
                        id: dialogComponent
                        AddSourceDialog {
                            source: backendItem.backend

                            onClosed: {
                                destroy();
                            }
                        }
                    }

                    Kirigami.Action {
                        id: makeDefaultAction
                        visible: resourcesBackend && resourcesBackend.hasApplications && !backendItem.isDefault

                        text: i18n("Make Default")
                        icon.name: "favorite"
                        onTriggered: Wakka.ResourcesModel.currentApplicationBackend = backendItem.backend.resourcesBackend
                    }

                    Component {
                        id: kirigamiAction
                        ConvertWakkaAction {}
                    }

                    function mergeActions(moreActions) {
                        const actions = [
                            isDefaultbackendLabelAction,
                            makeDefaultAction,
                            addSourceAction
                        ]
                        for (const action of moreActions) {
                            actions.push(kirigamiAction.createObject(this, { action }))
                        }
                        return actions;
                    }
                    actions: mergeActions(backendItem.backend.actions)
                }
            }
        }

        Component {
            id: sourceProceedDialog
            Kirigami.OverlaySheet {
                id: sheet

                property Wakka.AbstractSourcesBackend sourcesBackend
                property alias description: descriptionLabel.text
                property bool acted: false

                parent: page.QQC2.Overlay.overlay
                showCloseButton: false

                implicitWidth: Kirigami.Units.gridUnit * 30

                Kirigami.SelectableLabel {
                    id: descriptionLabel
                    width: parent.width
                    textFormat: TextEdit.RichText
                    wrapMode: TextEdit.Wrap
                }

                footer: QQC2.DialogButtonBox {
                    QQC2.Button {
                        QQC2.DialogButtonBox.buttonRole: QQC2.DialogButtonBox.AcceptRole
                        text: i18n("Proceed")
                        icon.name: "dialog-ok"
                    }

                    QQC2.Button {
                        QQC2.DialogButtonBox.buttonRole: QQC2.DialogButtonBox.RejectRole
                        text: i18n("Cancel")
                        icon.name: "dialog-cancel"
                    }

                    onAccepted: {
                        sheet.sourcesBackend.proceed()
                        sheet.acted = true
                        sheet.close()
                    }

                    onRejected: {
                        sheet.sourcesBackend.cancel()
                        sheet.acted = true
                        sheet.close()
                    }
                }

                onOpened: {
                    descriptionLabel.forceActiveFocus(Qt.PopupFocusReason);
                }

                onClosed: {
                    if (!acted) {
                        sourcesBackend.cancel()
                    }
                    destroy();
                }
            }
        }

        delegate: Kirigami.SwipeListItem {
            id: delegate

            required property int index
            required property var model

            enabled: model.display.length > 0 && model.enabled
            highlighted: ListView.isCurrentItem
            supportsMouseEvents: false

            Keys.onReturnPressed: enabledBox.clicked()
            Keys.onSpacePressed: enabledBox.clicked()
            actions: [
                Kirigami.Action {
                    icon.name: "go-up"
                    tooltip: i18n("Increase priority")
                    enabled: delegate.model.sourcesBackend.firstDisambiguatedSourceId !== delegate.model.disambiguatedSourceId
                    visible: delegate.model.sourcesBackend.canMoveSources
                    onTriggered: {
                        const ret = delegate.model.sourcesBackend.moveSource(delegate.model.disambiguatedSourceId, -1)
                        if (!ret) {
                            window.showPassiveNotification(i18n("Failed to increase “%1” preference", delegate.model.display))
                        }
                    }
                },
                Kirigami.Action {
                    icon.name: "go-down"
                    tooltip: i18n("Decrease priority")
                    enabled: delegate.model.sourcesBackend.lastDisambiguatedSourceId !== delegate.model.disambiguatedSourceId
                    visible: delegate.model.sourcesBackend.canMoveSources
                    onTriggered: {
                        const ret = delegate.model.sourcesBackend.moveSource(delegate.model.disambiguatedSourceId, +1)
                        if (!ret) {
                            window.showPassiveNotification(i18n("Failed to decrease “%1” preference", delegate.model.display))
                        }
                    }
                },
                Kirigami.Action {
                    icon.name: "edit-delete"
                    tooltip: i18n("Remove repository")
                    visible: delegate.model.sourcesBackend.supportsAdding
                    onTriggered: {
                        const backend = delegate.model.sourcesBackend
                        if (!backend.removeSource(delegate.model.disambiguatedSourceId)) {
                            console.warn("Failed to remove the source", delegate.model.display)
                        }
                    }
                },
                Kirigami.Action {
                    icon.name: delegate.mirrored ? "go-next-symbolic-rtl" : "go-next-symbolic"
                    tooltip: i18n("Show contents")
                    visible: delegate.model.sourcesBackend.canFilterSources
                    onTriggered: {
                        Navigation.openApplicationListSource(delegate.model.disambiguatedSourceId, delegate.model.display)
                    }
                }
            ]

            contentItem: RowLayout {
                spacing: Kirigami.Units.smallSpacing

                QQC2.CheckBox {
                    id: enabledBox

                    readonly property var idx: index !== -1 ? sourcesView.model.index(index, 0) : null
                    readonly property /*Qt::CheckState*/int modelChecked: delegate.model.checkState
                    checked: modelChecked !== Qt.Unchecked
                    enabled: idx && sourcesView.model.flags(idx) & Qt.ItemIsUserCheckable
                    onClicked: if (idx) {
                        sourcesView.model.setData(idx, checkState, Qt.CheckStateRole)
                        checked = Qt.binding(() => (modelChecked !== Qt.Unchecked))
                    }
                    QQC2.ToolTip.text: i18nc("@info:tooltip", "Enable this source")
                    QQC2.ToolTip.visible: hovered
                    QQC2.ToolTip.delay: Kirigami.Units.toolTipDelay
                }
                QQC2.Label {
                    text: delegate.model.display + (delegate.model.toolTip ? " - <i>" + delegate.model.toolTip + "</i>" : "")
                    elide: Text.ElideRight
                    textFormat: Text.StyledText
                    Layout.fillWidth: true
                }
            }
        }

        footer: ColumnLayout {
            spacing: 0
            width: ListView.view.width

            Kirigami.ListSectionHeader {
                Layout.fillWidth: true

                visible: back.count > 0
                text: i18n("Missing Backends")
            }

            Repeater {
                id: back
                model: Wakka.ResourcesProxyModel {
                    extending: "org.javos.wakka.desktop"
                    filterMinimumState: false
                    stateFilter: Wakka.AbstractResource.None
                }
                delegate: QQC2.ItemDelegate {
                    id: delegate

                    required property int index
                    required property var model
                    required property string name

                    Layout.fillWidth: true
                    background: null
                    hoverEnabled: false
                    down: false

                    contentItem: RowLayout {
                        spacing: Kirigami.Units.smallSpacing
                        KD.IconTitleSubtitle {
                            title: name
                            icon.source: delegate.model.icon
                            subtitle: delegate.model.comment
                            Layout.fillWidth: true
                        }
                        InstallApplicationButton {
                            application: delegate.model.application
                        }
                    }
                }
            }
        }
    }
}
