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
    title: prefs.t("about.title", prefs.rev, i18n("About Wakka"))
    objectName: "about"

    readonly property bool isHome: true

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        Kirigami.AbstractCard {
            Layout.fillWidth: true
            contentItem: RowLayout {
                spacing: Kirigami.Units.largeSpacing

                Image {
                    source: "qrc:/qt/qml/org/javos/wakka/wakka.png"
                    sourceSize.width: 96
                    sourceSize.height: 96
                    Layout.preferredWidth: 80
                    Layout.preferredHeight: 80
                    fillMode: Image.PreserveAspectFit
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 4

                    Kirigami.Heading {
                        level: 1
                        text: "Wakka"
                    }
                    QQC2.Label {
                        opacity: 0.75
                        text: prefs.t("about.version", prefs.rev) + " 2.0.0 (JavOS / Arch Linux)"
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        text: prefs.t("about.description", prefs.rev)
                    }
                    QQC2.Label {
                        opacity: 0.7
                        font: Kirigami.Theme.smallFont
                        text: prefs.t("about.license", prefs.rev)
                    }
                }
            }
        }

        Kirigami.AbstractCard {
            Layout.fillWidth: true
            contentItem: ColumnLayout {
                spacing: Kirigami.Units.smallSpacing

                Kirigami.Heading {
                    level: 3
                    text: prefs.t("about.author_heading", prefs.rev)
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: Kirigami.Units.mediumSpacing

                    Kirigami.Icon {
                        source: "user-identity"
                        implicitWidth: Kirigami.Units.iconSizes.medium
                        implicitHeight: Kirigami.Units.iconSizes.medium
                    }

                    ColumnLayout {
                        Layout.fillWidth: true
                        QQC2.Label {
                            font.bold: true
                            text: prefs.t("about.author_name", prefs.rev)
                        }
                        QQC2.Label {
                            opacity: 0.85
                            text: prefs.t("about.author_role", prefs.rev)
                        }
                        QQC2.Label {
                            opacity: 0.8
                            text: "jhandervelbux@gmail.com"
                        }
                        QQC2.Label {
                            opacity: 0.85
                            font.italic: true
                            text: prefs.t("about.credit", prefs.rev)
                        }
                    }
                }
            }
        }

        Kirigami.AbstractCard {
            Layout.fillWidth: true
            contentItem: ColumnLayout {
                spacing: Kirigami.Units.smallSpacing

                Kirigami.Heading {
                    level: 3
                    text: prefs.t("about.issues_heading", prefs.rev)
                }
                QQC2.Label {
                    Layout.fillWidth: true
                    wrapMode: Text.WordWrap
                    text: prefs.t("about.issues_desc", prefs.rev)
                }
            }
        }
    }
}
