/*
 *   SPDX-FileCopyrightText: 2024 Aleix Pol Gonzalez <aleixpol@kde.org>
 *
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

import QtQuick
import QtQuick.Layouts
import org.javos.wakka as Wakka
import org.kde.kirigami as Kirigami

Kirigami.InlineMessage {
    required property Wakka.AbstractResource resource
    Wakka.Activatable.active: true

    Layout.fillWidth: true
    text: "Message on top " + resource.name
}
