/*
    SPDX-FileCopyrightText: 2025 Jerzy Krason <jerzy.krason@gmail.com>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#pragma once

#include <QColor>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

namespace KWin
{

/**
 * @brief Mode for per-application border color configuration
 */
enum class AppColorMode {
    Default, ///< Use global BorderColor setting
    Excluded, ///< Don't show border for this application
    Custom ///< Use application-specific custom color
};

/**
 * @brief Settings for per-application border color configuration
 *
 * Each application can have one of three modes:
 * - Default: uses the global BorderColor from config
 * - Excluded: application's screencasts won't show borders
 * - Custom: uses a custom color specific to this application
 */
struct AppColorSettings
{
    AppColorMode mode = AppColorMode::Default;
    QColor customColor; ///< Used only when mode == Custom

    /**
     * @brief Serialize settings to JSON string
     * @return JSON string in format: {"mode": "default|excluded|custom", "color": "#rrggbb"}
     */
    QString toJson() const
    {
        QJsonObject obj;

        // Serialize mode
        switch (mode) {
        case AppColorMode::Default:
            obj[QStringLiteral("mode")] = QStringLiteral("default");
            break;
        case AppColorMode::Excluded:
            obj[QStringLiteral("mode")] = QStringLiteral("excluded");
            break;
        case AppColorMode::Custom:
            obj[QStringLiteral("mode")] = QStringLiteral("custom");
            break;
        }

        // Serialize color (always include for consistency, even if not used in Default/Excluded modes)
        if (customColor.isValid()) {
            obj[QStringLiteral("color")] = customColor.name(QColor::HexRgb);
        } else {
            obj[QStringLiteral("color")] = QStringLiteral("#ff0000"); // Fallback to red
        }

        return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    }

    /**
     * @brief Deserialize settings from JSON string
     * @param json JSON string in format: {"mode": "default|excluded|custom", "color": "#rrggbb"}
     * @return AppColorSettings object, or default-constructed on parse error
     */
    static AppColorSettings fromJson(const QString &json)
    {
        AppColorSettings settings;

        QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
        if (!doc.isObject()) {
            return settings; // Return default on parse error
        }

        QJsonObject obj = doc.object();

        // Deserialize mode
        QString modeStr = obj[QStringLiteral("mode")].toString().toLower();
        if (modeStr == QStringLiteral("default")) {
            settings.mode = AppColorMode::Default;
        } else if (modeStr == QStringLiteral("excluded")) {
            settings.mode = AppColorMode::Excluded;
        } else if (modeStr == QStringLiteral("custom")) {
            settings.mode = AppColorMode::Custom;
        } else {
            settings.mode = AppColorMode::Default; // Fallback
        }

        // Deserialize color
        QString colorStr = obj[QStringLiteral("color")].toString();
        if (!colorStr.isEmpty()) {
            settings.customColor = QColor::fromString(colorStr);
            if (!settings.customColor.isValid()) {
                settings.customColor = QColor::fromString(QStringLiteral("#ff0000")); // Fallback to red
            }
        } else {
            settings.customColor = QColor::fromString(QStringLiteral("#ff0000")); // Fallback to red
        }

        return settings;
    }
};

} // namespace KWin
