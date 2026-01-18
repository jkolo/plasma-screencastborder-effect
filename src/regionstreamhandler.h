/*
    SPDX-FileCopyrightText: 2025
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include "streamtypehandler.h"

namespace KWin
{

/**
 * @brief Handles region-specific screencast streams.
 *
 * Region streams record a static rectangular screen region. This handler:
 * - Extracts geometry from D-Bus properties (X, Y, Width, Height)
 * - No signal connections needed (region is static)
 * - Updates geometry only via D-Bus PropertyChanged events
 */
class RegionStreamHandler : public IStreamTypeHandler
{
    Q_OBJECT

public:
    explicit RegionStreamHandler(QObject *parent = nullptr);
    ~RegionStreamHandler() override = default;

    std::optional<ScreencastStreamInfo> processStream(
        const QString &path,
        const QVariantMap &interfaces,
        const QVariantMap &commonProps) override;

    bool handlePropertyChange(
        const QString &path,
        ScreencastStreamInfo &info,
        const QVariantMap &changedProps) override;

    void connectSignals(
        const QString &path,
        const ScreencastStreamInfo &info) override;

    void disconnectSignals(const QString &path) override;
};

} // namespace KWin
