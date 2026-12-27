/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls as QQC2
import QtQuick.Dialogs
import QtQuick.Layouts
import org.kde.kirigami as Kirigami

WakkaPage {
    id: page
    title: prefs.t("local.title", prefs.rev, i18n("Local Packages"))
    objectName: "localpkg"

    readonly property bool isHome: false

    FileDialog {
        id: pkgDialog
        title: prefs.t("local.browse", prefs.rev, i18n("Select local package"))
        nameFilters: [
            i18n("All supported packages (*.pkg.tar.zst *.pkg.tar.xz *.deb *.AppImage *.appimage *.flatpak *.flatpakref *.flatpakrepo)"),
            i18n("Arch packages (*.pkg.tar.zst *.pkg.tar.xz *.pkg.tar.gz)"),
            i18n("Debian packages (*.deb)"),
            i18n("AppImage (*.AppImage *.appimage)"),
            i18n("Flatpak (*.flatpak *.flatpakref *.flatpakrepo)")
        ]
        onAccepted: {
            if (selectedFile) {
                app.openLocalPackage(selectedFile)
            }
        }
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: true
            type: Kirigami.MessageType.Information
            text: prefs.t("local.info", prefs.rev)
        }

        Kirigami.AbstractCard {
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(Kirigami.Units.gridUnit * 14, dropColumn.implicitHeight + Kirigami.Units.largeSpacing * 4)

            contentItem: Item {
                anchors.fill: parent

                DropArea {
                    id: dropArea
                    anchors.fill: parent
                    onDropped: drop => {
                        if (drop.hasUrls && drop.urls.length > 0) {
                            app.openLocalPackage(drop.urls[0])
                        }
                    }
                }

                Rectangle {
                    anchors.fill: parent
                    anchors.margins: Kirigami.Units.largeSpacing
                    radius: Kirigami.Units.cornerRadius
                    color: dropArea.containsDrag ? Kirigami.Theme.highlightColor : "transparent"
                    opacity: dropArea.containsDrag ? 0.15 : 1.0
                    border.width: 2
                    border.color: dropArea.containsDrag ? Kirigami.Theme.highlightColor : Kirigami.Theme.disabledTextColor
                }

                ColumnLayout {
                    id: dropColumn
                    anchors.verticalCenter: parent.verticalCenter
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.margins: Kirigami.Units.largeSpacing * 2
                    spacing: Kirigami.Units.largeSpacing

                    Kirigami.Icon {
                        Layout.alignment: Qt.AlignHCenter
                        source: "package-x-generic"
                        implicitWidth: Kirigami.Units.iconSizes.huge
                        implicitHeight: Kirigami.Units.iconSizes.huge
                    }

                    Kirigami.Heading {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 0
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        level: 3
                        text: prefs.t("local.drop_title", prefs.rev)
                    }

                    QQC2.Label {
                        Layout.fillWidth: true
                        Layout.preferredWidth: 0
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        opacity: 0.75
                        text: prefs.t("local.formats", prefs.rev)
                    }

                    QQC2.Button {
                        Layout.alignment: Qt.AlignHCenter
                        icon.name: "document-open"
                        text: prefs.t("local.browse", prefs.rev)
                        onClicked: pkgDialog.open()
                    }
                }
            }
        }

        Kirigami.AbstractCard {
            Layout.fillWidth: true

            contentItem: ColumnLayout {
                spacing: Kirigami.Units.mediumSpacing

                Repeater {
                    model: [
                        { labelKey: "local.deb_label", descKey: "local.deb_desc" },
                        { labelKey: "local.appimage_label", descKey: "local.appimage_desc" },
                        { labelKey: "local.flatpak_label", descKey: "local.flatpak_desc" }
                    ]

                    delegate: GridLayout {
                        id: rowDelegate
                        required property var modelData
                        Layout.fillWidth: true
                        columns: page.compact ? 1 : 2
                        columnSpacing: Kirigami.Units.largeSpacing
                        rowSpacing: Kirigami.Units.smallSpacing / 2

                        QQC2.Label {
                            Layout.preferredWidth: page.compact ? -1 : Kirigami.Units.gridUnit * 8
                            Layout.fillWidth: page.compact
                            Layout.alignment: Qt.AlignTop | (page.compact ? Qt.AlignLeft : Qt.AlignRight)
                            horizontalAlignment: page.compact ? Text.AlignLeft : Text.AlignRight
                            font.bold: true
                            wrapMode: Text.WordWrap
                            text: prefs.t(rowDelegate.modelData.labelKey, prefs.rev)
                        }

                        QQC2.Label {
                            Layout.fillWidth: true
                            Layout.preferredWidth: 0
                            Layout.alignment: Qt.AlignTop
                            wrapMode: Text.WordWrap
                            opacity: 0.9
                            text: prefs.t(rowDelegate.modelData.descKey, prefs.rev)
                        }
                    }
                }
            }
        }
    }
}
