/*
    SPDX-FileCopyrightText: 2025
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "regionstreamhandler.h"
#include "kwinscreencastborder_logging.h"
#include "screencastdbus_utils.h"

#include <QDBusArgument>

namespace KWin
{

RegionStreamHandler::RegionStreamHandler(QObject *parent)
    : IStreamTypeHandler(parent)
{
}

std::optional<ScreencastStreamInfo> RegionStreamHandler::processStream(
    const QString &path,
    const QVariantMap &interfaces,
    const QVariantMap &commonProps)
{
    // Extract region-specific properties using utility function
    QVariantMap regionProps = extractDBusProperties(interfaces, SCREENCAST_REGION_INTERFACE);

    // Extract and validate geometry from D-Bus properties
    QRect geometry = extractGeometry(regionProps, path);
    if (geometry.isEmpty()) {
        qCWarning(KWIN_SCREENCASTBORDER) << "Invalid or empty geometry for region" << path;
        return std::nullopt;
    }

    // Create stream info
    ScreencastStreamInfo info;
    info.objectPath = path;
    info.type = StreamType::Region;
    info.geometry = geometry;

    // Extract consumer information
    extractConsumerInfo(commonProps, info.consumerApp, info.consumerPID);

    qCDebug(KWIN_SCREENCASTBORDER) << "Processed region stream" << path << "with geometry" << geometry;

    return info;
}

bool RegionStreamHandler::handlePropertyChange(
    const QString &path,
    ScreencastStreamInfo &info,
    const QVariantMap &changedProps)
{
    // Use validated geometry update helper
    QRect newGeometry;
    if (updateGeometryFromProperties(changedProps, info.geometry, newGeometry)) {
        qCDebug(KWIN_SCREENCASTBORDER) << "Region geometry updated for" << path
                                       << "from" << info.geometry << "to" << newGeometry;
        info.geometry = newGeometry;
        return true;
    }

    return false;
}

void RegionStreamHandler::connectSignals(
    const QString &path,
    const ScreencastStreamInfo &info)
{
    Q_UNUSED(path);
    Q_UNUSED(info);
    // No signals to connect for static regions
}

void RegionStreamHandler::disconnectSignals(const QString &path)
{
    Q_UNUSED(path);
    // No signals to disconnect
}

} // namespace KWin

#include "moc_regionstreamhandler.cpp"
