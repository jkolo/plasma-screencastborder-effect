/*
    SPDX-FileCopyrightText: 2025

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "screencastborder_config.h"

#include "screencastborderconfig.h"

#include <KLocalizedString>

// KWin config file name (normally from config-kwin.h)
static constexpr QLatin1String KWIN_CONFIG("kwinrc");
#include <KPluginFactory>
#include <QButtonGroup>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <kwineffects_interface.h>

K_PLUGIN_CLASS(KWin::ScreencastBorderEffectConfig)

namespace KWin
{

ScreencastBorderEffectConfig::ScreencastBorderEffectConfig(QObject *parent, const KPluginMetaData &data)
    : KCModule(parent, data)
    , m_appListModel(new QStringListModel(this))
{
    ui.setupUi(widget());
    ScreencastBorderConfig::instance(KWIN_CONFIG);
    addConfig(ScreencastBorderConfig::self(), widget());

    // Set up list view model
    ui.listViewApplications->setModel(m_appListModel);

    // Create button group for radio buttons (ensures mutual exclusivity)
    auto *modeGroup = new QButtonGroup(this);
    modeGroup->addButton(ui.radioDefault);
    modeGroup->addButton(ui.radioExcluded);
    modeGroup->addButton(ui.radioCustom);

    // Connect slider value change to label update
    connect(ui.kcfg_BorderWidth, &QSlider::valueChanged, this, &ScreencastBorderEffectConfig::onBorderWidthChanged);

    // Connect button clicks
    connect(ui.buttonAdd, &QPushButton::clicked, this, &ScreencastBorderEffectConfig::onAddApplicationClicked);
    connect(ui.buttonRemove, &QPushButton::clicked, this, &ScreencastBorderEffectConfig::onRemoveApplicationClicked);

    // Connect list selection change
    connect(ui.listViewApplications->selectionModel(), &QItemSelectionModel::selectionChanged,
            this, &ScreencastBorderEffectConfig::onApplicationSelectionChanged);

    // Connect radio button changes
    connect(ui.radioDefault, &QRadioButton::toggled, this, &ScreencastBorderEffectConfig::onModeChanged);
    connect(ui.radioExcluded, &QRadioButton::toggled, this, &ScreencastBorderEffectConfig::onModeChanged);
    connect(ui.radioCustom, &QRadioButton::toggled, this, &ScreencastBorderEffectConfig::onModeChanged);

    // Connect color button change
    connect(ui.colorButtonCustom, &KColorButton::changed, this, &ScreencastBorderEffectConfig::onCustomColorChanged);

    // Initial state
    updateRemoveButtonState();
    updateRightPanel();
    onBorderWidthChanged(ui.kcfg_BorderWidth->value());
}

ScreencastBorderEffectConfig::~ScreencastBorderEffectConfig()
{
}

void ScreencastBorderEffectConfig::load()
{
    KCModule::load();
    loadApplicationSettings();
}

void ScreencastBorderEffectConfig::save()
{
    saveApplicationSettings();

    // Force immediate write to disk - KCModule::save() alone doesn't persist ApplicationSettings
    ScreencastBorderConfig::self()->save();

    KCModule::save();

    OrgKdeKwinEffectsInterface interface(QStringLiteral("org.kde.KWin"),
                                         QStringLiteral("/Effects"),
                                         QDBusConnection::sessionBus());
    interface.reconfigureEffect(QStringLiteral("screencastborder"));
}

void ScreencastBorderEffectConfig::defaults()
{
    KCModule::defaults();

    // Clear application settings (no default apps configured)
    m_applicationSettings.clear();
    m_appListModel->setStringList(QStringList());
    updateRemoveButtonState();
    updateRightPanel();
}

void ScreencastBorderEffectConfig::onBorderWidthChanged(int value)
{
    ui.labelBorderWidthValue->setText(i18n("%1 px", value));
}

void ScreencastBorderEffectConfig::onAddApplicationClicked()
{
    bool ok;
    QString appName = QInputDialog::getText(widget(),
                                            i18n("Add Application"),
                                            i18n("Application executable name:"),
                                            QLineEdit::Normal,
                                            QString(),
                                            &ok);

    if (ok && !appName.isEmpty()) {
        // Check if already exists (case-insensitive)
        if (m_applicationSettings.contains(appName.toLower())) {
            return;
        }

        // Add with default mode
        AppColorSettings settings;
        settings.mode = AppColorMode::Default;
        settings.customColor = QColor("#ff0000");
        m_applicationSettings[appName.toLower()] = settings;

        // Update model
        QStringList apps = m_appListModel->stringList();
        apps.append(appName);
        apps.sort(Qt::CaseInsensitive);
        m_appListModel->setStringList(apps);

        // Select the newly added item
        QModelIndexList matches = m_appListModel->match(m_appListModel->index(0, 0), Qt::DisplayRole, appName, 1, Qt::MatchExactly);
        if (!matches.isEmpty()) {
            ui.listViewApplications->setCurrentIndex(matches.first());
        }

        markAsChanged();
    }
}

void ScreencastBorderEffectConfig::onRemoveApplicationClicked()
{
    QString appName = currentSelectedApplication();
    if (appName.isEmpty()) {
        return;
    }

    // Remove from settings
    m_applicationSettings.remove(appName.toLower());

    // Remove from model
    QStringList apps = m_appListModel->stringList();
    apps.removeAll(appName);
    m_appListModel->setStringList(apps);

    markAsChanged();
    updateRemoveButtonState();
    updateRightPanel();
}

void ScreencastBorderEffectConfig::onApplicationSelectionChanged()
{
    updateRemoveButtonState();
    updateRightPanel();
}

void ScreencastBorderEffectConfig::onModeChanged()
{
    if (m_updatingUI) {
        return;
    }

    QString appName = currentSelectedApplication();
    if (appName.isEmpty()) {
        return;
    }

    // Update color button enabled state
    ui.colorButtonCustom->setEnabled(ui.radioCustom->isChecked());

    // Get or create settings for this app
    AppColorSettings &settings = m_applicationSettings[appName.toLower()];

    // Update mode based on which radio is checked
    if (ui.radioDefault->isChecked()) {
        settings.mode = AppColorMode::Default;
    } else if (ui.radioExcluded->isChecked()) {
        settings.mode = AppColorMode::Excluded;
    } else if (ui.radioCustom->isChecked()) {
        settings.mode = AppColorMode::Custom;
    }

    markAsChanged();
}

void ScreencastBorderEffectConfig::onCustomColorChanged()
{
    if (m_updatingUI) {
        return;
    }

    QString appName = currentSelectedApplication();
    if (appName.isEmpty()) {
        return;
    }

    // Update custom color
    AppColorSettings &settings = m_applicationSettings[appName.toLower()];
    settings.customColor = ui.colorButtonCustom->color();

    markAsChanged();
}

void ScreencastBorderEffectConfig::updateRemoveButtonState()
{
    ui.buttonRemove->setEnabled(!currentSelectedApplication().isEmpty());
}

void ScreencastBorderEffectConfig::updateRightPanel()
{
    QString appName = currentSelectedApplication();

    // Disable right panel if no selection
    bool hasSelection = !appName.isEmpty();
    ui.widgetRightPanel->setEnabled(hasSelection);

    if (!hasSelection) {
        return;
    }

    // Block signals to prevent recursive updates
    m_updatingUI = true;

    // Get settings for this app (or create default)
    AppColorSettings settings = m_applicationSettings.value(appName.toLower(), AppColorSettings());

    // Update radio buttons based on mode
    switch (settings.mode) {
    case AppColorMode::Default:
        ui.radioDefault->setChecked(true);
        break;
    case AppColorMode::Excluded:
        ui.radioExcluded->setChecked(true);
        break;
    case AppColorMode::Custom:
        ui.radioCustom->setChecked(true);
        break;
    }

    // Update color button
    ui.colorButtonCustom->setColor(settings.customColor);
    ui.colorButtonCustom->setEnabled(settings.mode == AppColorMode::Custom);

    m_updatingUI = false;
}

QString ScreencastBorderEffectConfig::currentSelectedApplication() const
{
    QModelIndex currentIndex = ui.listViewApplications->currentIndex();
    if (!currentIndex.isValid()) {
        return QString();
    }

    return m_appListModel->data(currentIndex, Qt::DisplayRole).toString();
}

void ScreencastBorderEffectConfig::loadApplicationSettings()
{
    m_applicationSettings.clear();

    // Load from config JSON string
    QString appSettingsJson = ScreencastBorderConfig::applicationSettings();
    if (!appSettingsJson.isEmpty() && appSettingsJson != QStringLiteral("{}")) {
        QJsonDocument doc = QJsonDocument::fromJson(appSettingsJson.toUtf8());
        if (doc.isObject()) {
            QJsonObject rootObj = doc.object();
            for (auto it = rootObj.constBegin(); it != rootObj.constEnd(); ++it) {
                QString appName = it.key();
                if (it.value().isObject()) {
                    QJsonObject settingsObj = it.value().toObject();

                    // Use AppColorSettings::fromJson() to parse settings
                    QString settingsJson = QString::fromUtf8(QJsonDocument(settingsObj).toJson(QJsonDocument::Compact));
                    AppColorSettings settings = AppColorSettings::fromJson(settingsJson);

                    m_applicationSettings[appName.toLower()] = settings;
                }
            }
        }
    }

    // Update list model
    QStringList apps = m_applicationSettings.keys();
    apps.sort(Qt::CaseInsensitive);
    m_appListModel->setStringList(apps);

    updateRightPanel();
}

void ScreencastBorderEffectConfig::saveApplicationSettings()
{
    // Build JSON object from application settings
    QJsonObject rootObj;

    for (auto it = m_applicationSettings.constBegin(); it != m_applicationSettings.constEnd(); ++it) {
        QString appName = it.key();
        const AppColorSettings &settings = it.value();

        QJsonObject settingsObj;

        // Serialize mode
        switch (settings.mode) {
        case AppColorMode::Default:
            settingsObj[QStringLiteral("mode")] = QStringLiteral("default");
            break;
        case AppColorMode::Excluded:
            settingsObj[QStringLiteral("mode")] = QStringLiteral("excluded");
            break;
        case AppColorMode::Custom:
            settingsObj[QStringLiteral("mode")] = QStringLiteral("custom");
            break;
        }

        // Serialize color
        if (settings.customColor.isValid()) {
            settingsObj[QStringLiteral("color")] = settings.customColor.name(QColor::HexRgb);
        } else {
            settingsObj[QStringLiteral("color")] = QStringLiteral("#ff0000");
        }

        rootObj[appName] = settingsObj;
    }

    // Convert to JSON string
    QString jsonString = QString::fromUtf8(QJsonDocument(rootObj).toJson(QJsonDocument::Compact));

    ScreencastBorderConfig::setApplicationSettings(jsonString);
}

} // namespace KWin

#include "moc_screencastborder_config.cpp"
#include "screencastborder_config.moc"
