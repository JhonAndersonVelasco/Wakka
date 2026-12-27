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
    title: prefs.t("scheduler.title", prefs.rev, i18n("Task Scheduler"))
    objectName: "scheduler"

    readonly property bool isHome: false

    readonly property var frequencyOptions: [
        { text: prefs.t("scheduler.freq.login", prefs.rev), value: "login" },
        { text: prefs.t("scheduler.freq.hourly", prefs.rev), value: "hourly" },
        { text: prefs.t("scheduler.freq.daily", prefs.rev), value: "daily" },
        { text: prefs.t("scheduler.freq.weekly", prefs.rev), value: "weekly" },
        { text: prefs.t("scheduler.freq.monthly", prefs.rev), value: "monthly" }
    ]

    function indexForFreq(freq: string): int {
        for (let i = 0; i < frequencyOptions.length; ++i) {
            if (frequencyOptions[i].value === freq) {
                return i;
            }
        }
        return 2;
    }

    ColumnLayout {
        spacing: Kirigami.Units.largeSpacing

        Kirigami.InlineMessage {
            Layout.fillWidth: true
            visible: true
            type: Kirigami.MessageType.Information
            text: prefs.t("scheduler.info", prefs.rev)
        }

        // 1. Scheduled Update Checks (Cache download happens automatically whenever updates are found)
        Kirigami.AbstractCard {
            Layout.fillWidth: true
            contentItem: ColumnLayout {
                spacing: Kirigami.Units.mediumSpacing

                readonly property var cfg: maintenance.scheduleConfig.updates ?? ({ enabled: true, frequency: "daily" })

                RowLayout {
                    Layout.fillWidth: true
                    Kirigami.Icon {
                        source: "system-software-update"
                        implicitWidth: Kirigami.Units.iconSizes.medium
                        implicitHeight: Kirigami.Units.iconSizes.medium
                    }
                    Kirigami.Heading {
                        Layout.fillWidth: true
                        level: 3
                        text: prefs.t("scheduler.updates_title", prefs.rev)
                        wrapMode: Text.WordWrap
                    }
                    QQC2.Switch {
                        id: updEnabled
                        checked: parent.parent.cfg.enabled
                    }
                }

                Kirigami.FormLayout {
                    Layout.fillWidth: true
                    QQC2.ComboBox {
                        id: updFreq
                        Kirigami.FormData.label: prefs.t("scheduler.freq", prefs.rev)
                        model: page.frequencyOptions
                        textRole: "text"
                        valueRole: "value"
                        currentIndex: page.indexForFreq(parent.parent.cfg.frequency ?? "daily")
                    }
                    QQC2.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        opacity: 0.8
                        text: prefs.t("scheduler.updates_note", prefs.rev)
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    QQC2.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        opacity: 0.75
                        text: maintenance.scheduleStatus.updates?.summary ?? prefs.t("scheduler.no_runs", prefs.rev)
                    }
                    QQC2.Button {
                        icon.name: "media-playback-start"
                        text: prefs.t("scheduler.run_now", prefs.rev)
                        onClicked: maintenance.runScheduledTaskNow("updates")
                    }
                    QQC2.Button {
                        icon.name: "document-save"
                        text: prefs.t("common.save", prefs.rev)
                        highlighted: true
                        onClicked: maintenance.updateSchedule("updates", updEnabled.checked, updFreq.currentValue, {
                            download_to_cache: true
                        })
                    }
                }
            }
        }

        // 2. Scheduled Deep Cleaner
        Kirigami.AbstractCard {
            Layout.fillWidth: true
            contentItem: ColumnLayout {
                spacing: Kirigami.Units.mediumSpacing

                readonly property var cfg: maintenance.scheduleConfig.cleaner ?? ({ enabled: false, frequency: "weekly", profile: "safe" })

                RowLayout {
                    Layout.fillWidth: true
                    Kirigami.Icon {
                        source: "edit-clear-all"
                        implicitWidth: Kirigami.Units.iconSizes.medium
                        implicitHeight: Kirigami.Units.iconSizes.medium
                    }
                    Kirigami.Heading {
                        Layout.fillWidth: true
                        level: 3
                        text: prefs.t("scheduler.cleaner_title", prefs.rev)
                        wrapMode: Text.WordWrap
                    }
                    QQC2.Switch {
                        id: clnEnabled
                        checked: parent.parent.cfg.enabled
                    }
                }

                Kirigami.FormLayout {
                    Layout.fillWidth: true
                    QQC2.ComboBox {
                        id: clnFreq
                        Kirigami.FormData.label: prefs.t("scheduler.freq", prefs.rev)
                        model: page.frequencyOptions
                        textRole: "text"
                        valueRole: "value"
                        currentIndex: page.indexForFreq(parent.parent.cfg.frequency ?? "weekly")
                    }
                    QQC2.ComboBox {
                        id: clnProfile
                        Kirigami.FormData.label: prefs.t("scheduler.profile", prefs.rev)
                        model: [
                            { text: prefs.t("scheduler.profile_safe", prefs.rev), value: "safe" },
                            { text: prefs.t("scheduler.profile_deep", prefs.rev), value: "deep" }
                        ]
                        textRole: "text"
                        valueRole: "value"
                        currentIndex: (parent.parent.cfg.profile ?? "safe") === "deep" ? 1 : 0
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    QQC2.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        opacity: 0.75
                        text: maintenance.scheduleStatus.cleaner?.summary ?? prefs.t("scheduler.no_runs", prefs.rev)
                    }
                    QQC2.Button {
                        icon.name: "media-playback-start"
                        text: prefs.t("scheduler.run_now", prefs.rev)
                        onClicked: maintenance.runScheduledTaskNow("cleaner")
                    }
                    QQC2.Button {
                        icon.name: "document-save"
                        text: prefs.t("common.save", prefs.rev)
                        highlighted: true
                        onClicked: maintenance.updateSchedule("cleaner", clnEnabled.checked, clnFreq.currentValue, {
                            profile: clnProfile.currentValue
                        })
                    }
                }
            }
        }

        // 3. Scheduled Malware Scan
        Kirigami.AbstractCard {
            Layout.fillWidth: true
            contentItem: ColumnLayout {
                spacing: Kirigami.Units.mediumSpacing

                readonly property var cfg: maintenance.scheduleConfig.malware ?? ({ enabled: false, frequency: "weekly", mode: "quick", auto_freshclam: true })

                RowLayout {
                    Layout.fillWidth: true
                    Kirigami.Icon {
                        source: "security-high"
                        implicitWidth: Kirigami.Units.iconSizes.medium
                        implicitHeight: Kirigami.Units.iconSizes.medium
                    }
                    Kirigami.Heading {
                        Layout.fillWidth: true
                        level: 3
                        text: prefs.t("scheduler.malware_title", prefs.rev)
                        wrapMode: Text.WordWrap
                    }
                    QQC2.Switch {
                        id: malEnabled
                        checked: parent.parent.cfg.enabled
                    }
                }

                Kirigami.FormLayout {
                    Layout.fillWidth: true
                    QQC2.ComboBox {
                        id: malFreq
                        Kirigami.FormData.label: prefs.t("scheduler.freq", prefs.rev)
                        model: page.frequencyOptions
                        textRole: "text"
                        valueRole: "value"
                        currentIndex: page.indexForFreq(parent.parent.cfg.frequency ?? "weekly")
                    }
                    QQC2.ComboBox {
                        id: malMode
                        Kirigami.FormData.label: prefs.t("scheduler.mode", prefs.rev)
                        model: [
                            { text: prefs.t("scheduler.mode_quick", prefs.rev), value: "quick" },
                            { text: prefs.t("scheduler.mode_full", prefs.rev), value: "full" }
                        ]
                        textRole: "text"
                        valueRole: "value"
                        currentIndex: (parent.parent.cfg.mode ?? "quick") === "full" ? 1 : 0
                    }
                    QQC2.CheckBox {
                        id: malFreshclam
                        text: prefs.t("scheduler.freshclam", prefs.rev)
                        checked: parent.parent.cfg.auto_freshclam ?? true
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    QQC2.Label {
                        Layout.fillWidth: true
                        wrapMode: Text.WordWrap
                        opacity: 0.75
                        text: maintenance.scheduleStatus.malware?.summary ?? prefs.t("scheduler.no_runs", prefs.rev)
                    }
                    QQC2.Button {
                        icon.name: "media-playback-start"
                        text: prefs.t("scheduler.run_now", prefs.rev)
                        onClicked: maintenance.runScheduledTaskNow("malware")
                    }
                    QQC2.Button {
                        icon.name: "document-save"
                        text: prefs.t("common.save", prefs.rev)
                        highlighted: true
                        onClicked: maintenance.updateSchedule("malware", malEnabled.checked, malFreq.currentValue, {
                            mode: malMode.currentValue,
                            auto_freshclam: malFreshclam.checked
                        })
                    }
                }
            }
        }
    }
}
