/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

WakkaPage {
    id: page
    title: prefs.t("cleaner.title", prefs.rev, i18n("Deep Cleaner"))
    objectName: "cleaner"

    readonly property bool isHome: false

    actions: [
        Kirigami.Action {
            icon.name: "view-refresh"
            text: prefs.t("cleaner.analyze", prefs.rev)
            enabled: !maintenance.cleanerBusy
            onTriggered: maintenance.analyzeCleanup(prefs.packageVersionsToKeep)
        },
        Kirigami.Action {
            icon.name: "edit-clear-all"
            text: prefs.t("cleaner.clean", prefs.rev)
            enabled: !maintenance.cleanerBusy
            onTriggered: confirmDialog.open()
        }
    ]

    Kirigami.PromptDialog {
        id: confirmDialog
        title: prefs.t("cleaner.confirm_title", prefs.rev)
        subtitle: prefs.t("cleaner.confirm_sub", prefs.rev)
            .replace("{total}", maintenance.formatBytes(maintenance.cleanerTotalReclaimableBytes))
            .replace("{user}", maintenance.formatBytes(maintenance.cleanerUserBytes))
            .replace("{admin}", maintenance.formatBytes(maintenance.cleanerAdminBytes))
        standardButtons: Kirigami.Dialog.Ok | Kirigami.Dialog.Cancel
        onAccepted: maintenance.runCleanup(prefs.packageVersionsToKeep)
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        Kirigami.AbstractCard {
            Layout.fillWidth: true
            contentItem: ColumnLayout {
                spacing: Kirigami.Units.mediumSpacing

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.largeSpacing

                    Kirigami.Icon {
                        source: "edit-clear-all"
                        implicitWidth: Kirigami.Units.iconSizes.large
                        implicitHeight: Kirigami.Units.iconSizes.large
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        Kirigami.Heading {
                            level: 3
                            text: prefs.t("cleaner.header", prefs.rev)
                        }
                        QQC2.Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            text: maintenance.cleanerStatusText.length > 0
                                ? maintenance.cleanerStatusText
                                : prefs.t("cleaner.hint", prefs.rev)
                        }
                    }
                }

                // Separated User vs Admin reclaimable space summary
                Flow {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.largeSpacing

                    RowLayout {
                        spacing: 6
                        Kirigami.Icon {
                            source: "user-identity"
                            implicitWidth: Kirigami.Units.iconSizes.small
                            implicitHeight: Kirigami.Units.iconSizes.small
                        }
                        QQC2.Label {
                            text: prefs.t("cleaner.user_space", prefs.rev)
                            opacity: 0.8
                        }
                        QQC2.Label {
                            font.bold: true
                            text: maintenance.formatBytes(maintenance.cleanerUserBytes)
                        }
                    }

                    RowLayout {
                        spacing: 6
                        Kirigami.Icon {
                            source: "dialog-password"
                            implicitWidth: Kirigami.Units.iconSizes.small
                            implicitHeight: Kirigami.Units.iconSizes.small
                        }
                        QQC2.Label {
                            text: prefs.t("cleaner.admin_space", prefs.rev)
                            opacity: 0.8
                        }
                        QQC2.Label {
                            font.bold: true
                            color: Kirigami.Theme.neutralTextColor
                            text: maintenance.formatBytes(maintenance.cleanerAdminBytes)
                        }
                    }

                    RowLayout {
                        spacing: 6
                        QQC2.Label {
                            text: prefs.t("cleaner.total_space", prefs.rev)
                            opacity: 0.8
                        }
                        QQC2.Label {
                            font.bold: true
                            color: Kirigami.Theme.positiveTextColor
                            text: maintenance.formatBytes(maintenance.cleanerTotalReclaimableBytes)
                        }
                    }
                }

                QQC2.ProgressBar {
                    Layout.fillWidth: true
                    visible: maintenance.cleanerBusy
                    indeterminate: true
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.smallSpacing

                    QQC2.Button {
                        icon.name: "search"
                        text: prefs.t("cleaner.analyze", prefs.rev)
                        enabled: !maintenance.cleanerBusy
                        onClicked: maintenance.analyzeCleanup(prefs.packageVersionsToKeep)
                    }
                    QQC2.Button {
                        icon.name: "edit-clear-all"
                        text: prefs.t("cleaner.clean", prefs.rev) + " (" + maintenance.formatBytes(maintenance.cleanerTotalReclaimableBytes) + ")"
                        enabled: !maintenance.cleanerBusy
                        highlighted: true
                        onClicked: confirmDialog.open()
                    }
                }
            }
        }

        Repeater {
            model: maintenance.cleanerItems
            delegate: Kirigami.AbstractCard {
                id: card
                required property var modelData
                Layout.fillWidth: true

                contentItem: RowLayout {
                    spacing: Kirigami.Units.largeSpacing

                    QQC2.CheckBox {
                        checked: card.modelData.enabled
                        enabled: !maintenance.cleanerBusy
                        onToggled: maintenance.setCleanerItemEnabled(card.modelData.id, checked)
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        spacing: 2

                        Flow {
                            Layout.fillWidth: true
                            spacing: 6

                            Kirigami.Heading {
                                level: 4
                                text: prefs.t("cleaner.item." + card.modelData.id + ".name", prefs.rev, card.modelData.name)
                            }
                            Kirigami.Chip {
                                text: card.modelData.category
                                closable: false
                                enabled: false
                            }
                            Kirigami.Chip {
                                visible: card.modelData.needsRoot
                                text: prefs.t("common.admin", prefs.rev)
                                icon.name: "dialog-password"
                                closable: false
                                enabled: false
                            }
                        }

                        QQC2.Label {
                            Layout.fillWidth: true
                            wrapMode: Text.WordWrap
                            opacity: 0.78
                            text: prefs.t("cleaner.item." + card.modelData.id + ".desc", prefs.rev, card.modelData.description)
                        }
                    }

                    ColumnLayout {
                        Layout.alignment: Qt.AlignRight | Qt.AlignVCenter
                        QQC2.Label {
                            Layout.alignment: Qt.AlignRight
                            font.bold: true
                            text: maintenance.formatBytes(card.modelData.bytes)
                        }
                        QQC2.Label {
                            Layout.alignment: Qt.AlignRight
                            opacity: 0.7
                            font: Kirigami.Theme.smallFont
                            text: prefs.t("cleaner.items_count", prefs.rev).replace("{count}", card.modelData.fileCount)
                        }
                    }
                }
            }
        }
    }
}
