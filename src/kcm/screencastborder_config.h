/*
    SPDX-FileCopyrightText: 2025

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <KCModule>
#include <QStringListModel>

#include "../screencastbordertypes.h"
#include "ui_screencastborder_config.h"

namespace KWin
{

class ScreencastBorderEffectConfig : public KCModule
{
    Q_OBJECT

public:
    explicit ScreencastBorderEffectConfig(QObject *parent, const KPluginMetaData &data);
    ~ScreencastBorderEffectConfig() override;

public Q_SLOTS:
    void save() override;
    void load() override;
    void defaults() override;

private Q_SLOTS:
    void onBorderWidthChanged(int value);
    void onAddApplicationClicked();
    void onRemoveApplicationClicked();
    void onApplicationSelectionChanged();
    void onModeChanged();
    void onCustomColorChanged();
    void updateRemoveButtonState();
    void updateRightPanel();

private:
    void loadApplicationSettings();
    void saveApplicationSettings();
    QString currentSelectedApplication() const;

    ::Ui::ScreencastBorderEffectConfig ui;
    QStringListModel *m_appListModel = nullptr;
    QMap<QString, AppColorSettings> m_applicationSettings; ///< Application settings map
    bool m_updatingUI = false; ///< Flag to prevent recursive updates
};

} // namespace KWin
