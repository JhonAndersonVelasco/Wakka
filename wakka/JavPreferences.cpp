/*
 *   SPDX-FileCopyrightText: 2026 JavOS / Wakka
 *   SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
 */

#include "JavPreferences.h"

#include <KLocalizedString>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QStyleHints>
#include <QTextStream>
#include <QUrl>

using namespace Qt::StringLiterals;

namespace
{
QString configDirPath()
{
    QDir configDir(QDir::homePath() + QStringLiteral("/.config"));
    const QString current = QStringLiteral("wakka");
    const QString legacy = QStringLiteral("jav-pkgadmin");
    if (!configDir.exists(current) && configDir.exists(legacy)) {
        if (configDir.rename(legacy, current)) {
            return configDir.filePath(current);
        }
        return configDir.filePath(legacy);
    }
    return configDir.filePath(current);
}
} // namespace

JavPreferences::JavPreferences(QObject *parent)
    : QObject(parent)
{
    loadSettings();
    ensureUserLocalesExist();
    m_activeLanguage = resolveEffectiveLanguage(m_language);
    loadLanguageFile(m_activeLanguage);
    applyTheme();
    KLocalizedString::setLanguages({m_activeLanguage});
}

QString JavPreferences::localesDir() const
{
    return configDirPath() + QStringLiteral("/locales");
}

QString JavPreferences::resolveEffectiveLanguage(const QString &configured)
{
    if (configured == u"es"_s || configured == u"en"_s) {
        return configured;
    }
    const QString sys = QLocale::system().name().toLower();
    if (sys.startsWith(u"es"_s)) {
        return QStringLiteral("es");
    }
    return QStringLiteral("en");
}

void JavPreferences::loadSettings()
{
    QFile f(configDirPath() + QStringLiteral("/settings.json"));
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
        m_theme = obj.value(u"theme"_s).toString(QStringLiteral("system"));
        m_language = obj.value(u"language"_s).toString(QStringLiteral("auto"));
        m_packageVersionsToKeep = qBound(0, obj.value(u"packageVersionsToKeep"_s).toInt(1), 3);
    }
}

void JavPreferences::saveSettings() const
{
    QDir().mkpath(configDirPath());
    QJsonObject obj;
    obj.insert(QStringLiteral("theme"), m_theme);
    obj.insert(QStringLiteral("language"), m_language);
    obj.insert(QStringLiteral("packageVersionsToKeep"), m_packageVersionsToKeep);
    QFile f(configDirPath() + QStringLiteral("/settings.json"));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(obj).toJson());
    }
}

void JavPreferences::ensureUserLocalesExist()
{
    QDir().mkpath(localesDir());
    for (const QString &lang : {QStringLiteral("es"), QStringLiteral("en")}) {
        const QString resPath = QStringLiteral(":/qt/qml/org/javos/wakka/locales/") + lang + QStringLiteral(".json");
        const QString userPath = localesDir() + QLatin1Char('/') + lang + QStringLiteral(".json");

        QFile resFile(resPath);
        if (!resFile.open(QIODevice::ReadOnly)) {
            continue;
        }
        const QJsonObject defaults = QJsonDocument::fromJson(resFile.readAll()).object();

        QJsonObject merged = defaults;
        QFile userFile(userPath);
        if (userFile.exists() && userFile.open(QIODevice::ReadOnly)) {
            const QJsonObject existing = QJsonDocument::fromJson(userFile.readAll()).object();
            userFile.close();
            // Preserve user-edited translations while ensuring any newly added keys exist
            for (auto it = existing.constBegin(); it != existing.constEnd(); ++it) {
                merged.insert(it.key(), it.value());
            }
        }
        if (userFile.open(QIODevice::WriteOnly)) {
            userFile.write(QJsonDocument(merged).toJson(QJsonDocument::Indented));
        }
    }
}

void JavPreferences::loadLanguageFile(const QString &lang)
{
    m_translations.clear();

    auto loadIntoMap = [this](const QString &path) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) {
            return;
        }
        const QJsonObject obj = QJsonDocument::fromJson(f.readAll()).object();
        for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
            m_translations.insert(it.key(), it.value().toString());
        }
    };

    // Load bundled defaults first, then user-editable overrides
    loadIntoMap(QStringLiteral(":/qt/qml/org/javos/wakka/locales/") + lang + QStringLiteral(".json"));
    loadIntoMap(localesDir() + QLatin1Char('/') + lang + QStringLiteral(".json"));
}

void JavPreferences::setTheme(const QString &theme)
{
    if (m_theme == theme) {
        return;
    }
    m_theme = theme;
    saveSettings();
    applyTheme();
    Q_EMIT themeChanged();
}

void JavPreferences::setPackageVersionsToKeep(int count)
{
    count = qBound(0, count, 3);
    if (m_packageVersionsToKeep == count) {
        return;
    }
    m_packageVersionsToKeep = count;
    saveSettings();
    Q_EMIT packageVersionsToKeepChanged();
}

void JavPreferences::applyTheme()
{
    if (!qGuiApp) {
        return;
    }
    if (m_theme == u"light"_s) {
        qGuiApp->styleHints()->setColorScheme(Qt::ColorScheme::Light);
    } else if (m_theme == u"dark"_s) {
        qGuiApp->styleHints()->setColorScheme(Qt::ColorScheme::Dark);
    } else {
        qGuiApp->styleHints()->unsetColorScheme();
    }
}

void JavPreferences::setLanguage(const QString &language)
{
    if (m_language == language) {
        return;
    }
    m_language = language;
    saveSettings();
    m_activeLanguage = resolveEffectiveLanguage(m_language);
    loadLanguageFile(m_activeLanguage);
    KLocalizedString::setLanguages({m_activeLanguage});
    ++m_rev;
    Q_EMIT languageChanged();
}

void JavPreferences::reloadTranslations()
{
    ensureUserLocalesExist();
    loadLanguageFile(m_activeLanguage);
    ++m_rev;
    Q_EMIT languageChanged();
}

void JavPreferences::openLocalesFolder()
{
    ensureUserLocalesExist();
    QDesktopServices::openUrl(QUrl::fromLocalFile(localesDir()));
}

QString JavPreferences::t(const QString &key, const QString &fallback) const
{
    const auto it = m_translations.constFind(key);
    if (it != m_translations.constEnd() && !it.value().isEmpty()) {
        return it.value();
    }
    return fallback.isEmpty() ? key : fallback;
}

QString JavPreferences::t(const QString &key, int, const QString &fallback) const
{
    return t(key, fallback);
}

bool JavPreferences::autostartEnabled() const
{
    const QString userDesktop = QDir::homePath() + QStringLiteral("/.config/autostart/org.javos.wakka.tray.desktop");
    const QString legacyUserDesktop = QDir::homePath() + QStringLiteral("/.config/autostart/org.javos.pkgadmin.tray.desktop");
    if (!QFile::exists(userDesktop) && QFile::exists(legacyUserDesktop)) {
        QFile::rename(legacyUserDesktop, userDesktop);
    }
    QFile f(userDesktop);
    if (f.exists() && f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        const QString content = QString::fromUtf8(f.readAll());
        for (const QString &line : content.split(QLatin1Char('\n'))) {
            const QString trimmed = line.trimmed();
            if (trimmed.compare(u"Hidden=true"_s, Qt::CaseInsensitive) == 0
                || trimmed.compare(u"X-GNOME-Autostart-enabled=false"_s, Qt::CaseInsensitive) == 0) {
                return false;
            }
        }
        return true;
    }
    return QFile::exists(QStringLiteral("/etc/xdg/autostart/org.javos.wakka.tray.desktop"))
        || QFile::exists(QStringLiteral("/etc/xdg/autostart/org.javos.pkgadmin.tray.desktop"));
}

void JavPreferences::setAutostartEnabled(bool enabled)
{
    if (enabled == autostartEnabled()) {
        return;
    }
    const QString autostartDir = QDir::homePath() + QStringLiteral("/.config/autostart");
    QDir().mkpath(autostartDir);
    const QString userDesktop = autostartDir + QStringLiteral("/org.javos.wakka.tray.desktop");
    const bool hasSystemAutostart = QFile::exists(QStringLiteral("/etc/xdg/autostart/org.javos.wakka.tray.desktop"))
        || QFile::exists(QStringLiteral("/etc/xdg/autostart/org.javos.pkgadmin.tray.desktop"));

    if (enabled) {
        QString execBin = QStringLiteral("wakka");
        if (!QFile::exists(QStringLiteral("/usr/bin/wakka")) && QCoreApplication::instance()) {
            execBin = QCoreApplication::applicationFilePath();
        }
        QFile f(userDesktop);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream out(&f);
            out << "[Desktop Entry]\n"
                << "Name=Wakka (Tray)\n"
                << "Name[es]=Wakka (Bandeja del sistema)\n"
                << "Comment=System tray monitor for updates, cache sync, cleaner, and malware protection\n"
                << "Exec=" << execBin << " --minimized\n"
                << "Icon=wakka\n"
                << "Type=Application\n"
                << "Categories=Qt;KDE;System;\n"
                << "X-KDE-autostart-after=panel\n"
                << "X-GNOME-Autostart-enabled=true\n"
                << "Hidden=false\n"
                << "NoDisplay=true\n";
        }
    } else if (hasSystemAutostart) {
        // Override global /etc/xdg/autostart entry per XDG Autostart specification
        QFile f(userDesktop);
        if (f.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream out(&f);
            out << "[Desktop Entry]\n"
                << "Type=Application\n"
                << "Name=Wakka (Tray)\n"
                << "Hidden=true\n"
                << "X-GNOME-Autostart-enabled=false\n";
        }
    } else {
        QFile::remove(userDesktop);
    }

    Q_EMIT autostartEnabledChanged();
}

#include "moc_JavPreferences.cpp"
