/*
 *   SPDX-FileCopyrightText: 2020 Aleix Pol Gonzalez <aleixpol@blue-systems.com>
 *
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#include "WakkaAction.h"

WakkaAction::WakkaAction(QObject *parent)
    : QObject(parent)
{
}

WakkaAction::WakkaAction(const QString &icon, const QString &text, QObject *parent)
    : QObject(parent)
    , m_text(text)
    , m_icon(icon)
{
}

WakkaAction::WakkaAction(const QString &text, QObject *parent)
    : QObject(parent)
    , m_text(text)
{
}

void WakkaAction::setEnabled(bool enabled)
{
    if (enabled == m_isEnabled)
        return;

    m_isEnabled = enabled;
    Q_EMIT enabledChanged(enabled);
}

void WakkaAction::setVisible(bool visible)
{
    if (visible == m_isVisible)
        return;

    m_isVisible = visible;
    Q_EMIT visibleChanged(visible);
}

void WakkaAction::setIconName(const QString &icon)
{
    if (icon == m_icon)
        return;

    m_icon = icon;
    Q_EMIT iconNameChanged(icon);
}

void WakkaAction::setText(const QString &text)
{
    if (text == m_text)
        return;

    m_text = text;
    Q_EMIT textChanged(text);
}

void WakkaAction::setToolTip(const QString &toolTip)
{
    if (toolTip == m_toolTip)
        return;

    m_toolTip = toolTip;
    Q_EMIT toolTipChanged(toolTip);
}

void WakkaAction::trigger()
{
    Q_EMIT triggered();
}

#include "moc_WakkaAction.cpp"
