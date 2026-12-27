/*
 *   SPDX-FileCopyrightText: 2022 Aleix Pol Gonzalez <aleixpol@kde.org>
 *
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

import QtQuick
import QtQuick.Layouts
import org.javos.wakka as Wakka
import org.kde.kirigami as Kirigami

Kirigami.InlineMessage {
    id: root

    required property Wakka.AbstractResource resource
    Wakka.Activatable.active: resource.hasData && query.count.number === 0

    Layout.fillWidth: true
    text: i18nd("libwakka", "%1 is not installed but it still has user data and settings present.", resource.name)
    height: visible ? implicitHeight : 0

    Wakka.ResourcesProxyModel {
        id: query
        backendFilter: root.resource.backend
        resourcesUrl: "flatpak:" + root.resource.ref
        stateFilter: Wakka.AbstractResource.Installed

        readonly property var p0: Connections {
            target: root.resource
            function onStateChanged() {
                query.invalidateFilter()
            }
        }
    }

    onVisibleChanged: {
        if (visible) {
            actions[0].enabled = true
        }
    }

    actions: [
        Kirigami.Action {
            icon.name: "trash-empty-symbolic"
            text: i18nd("libwakka", "Move to Trash")
            onTriggered: {
                enabled = false
                root.text = i18nd("libwakka", "Clearing settings and user data…")
                root.resource.clearUserData()
            }
        }
    ]
}
