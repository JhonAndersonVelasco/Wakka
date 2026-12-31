/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#pragma once

#include <QMap>
#include <QObject>
#include <QString>

class JavPreferences : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString theme READ theme WRITE setTheme NOTIFY themeChanged)
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged)
    Q_PROPERTY(QString activeLanguage READ activeLanguage NOTIFY languageChanged)
    Q_PROPERTY(int rev READ rev NOTIFY languageChanged)
    Q_PROPERTY(QString localesDir READ localesDir CONSTANT)
    Q_PROPERTY(bool autostartEnabled READ autostartEnabled WRITE setAutostartEnabled NOTIFY autostartEnabledChanged)
    Q_PROPERTY(int packageVersionsToKeep READ packageVersionsToKeep WRITE setPackageVersionsToKeep NOTIFY packageVersionsToKeepChanged)

public:
    explicit JavPreferences(QObject *parent = nullptr);

    QString theme() const
    {
        return m_theme;
    }
    void setTheme(const QString &theme);

    QString language() const
    {
        return m_language;
    }
    void setLanguage(const QString &language);

    QString activeLanguage() const
    {
        return m_activeLanguage;
    }
    int rev() const
    {
        return m_rev;
    }
    QString localesDir() const;
    bool autostartEnabled() const;
    void setAutostartEnabled(bool enabled);
    int packageVersionsToKeep() const { return m_packageVersionsToKeep; }
    void setPackageVersionsToKeep(int count);

    Q_INVOKABLE QString t(const QString &key, const QString &fallback = {}) const;
    Q_INVOKABLE QString t(const QString &key, int /*revision*/, const QString &fallback = {}) const;
    Q_INVOKABLE void reloadTranslations();
    Q_INVOKABLE void openLocalesFolder();

    void applyTheme();

Q_SIGNALS:
    void themeChanged();
    void languageChanged();
    void autostartEnabledChanged();
    void packageVersionsToKeepChanged();

private:
    void loadSettings();
    void saveSettings() const;
    void ensureUserLocalesExist();
    void loadLanguageFile(const QString &lang);
    static QString resolveEffectiveLanguage(const QString &configured);

    QString m_theme = QStringLiteral("system");
    QString m_language = QStringLiteral("auto");
    QString m_activeLanguage = QStringLiteral("es");
    int m_rev = 0;
    int m_packageVersionsToKeep = 1;
    QMap<QString, QString> m_translations;
};
