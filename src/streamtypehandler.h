/*
    SPDX-FileCopyrightText: 2025
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#pragma once

#include <QMetaObject>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <QString>
#include <QVariantMap>

#include <optional>

namespace KWin
{

class EffectWindow;
class EffectsHandler;
class LogicalOutput;

/**
 * @brief Type of screencast stream.
 */
enum class StreamType {
    Window, ///< Recording a specific window
    Output, ///< Recording an entire monitor/output
    Region ///< Recording a rectangular screen region
};

/**
 * @brief Common information about a registered screencast stream.
 *
 * Stores metadata and state for a screencast, including
 * geometry, consumer application info, and references (for window streams).
 */
struct ScreencastStreamInfo
{
    QString objectPath; ///< D-Bus object path
    StreamType type; ///< Type of stream (Window/Output/Region)
    QRect geometry; ///< Screen area being recorded
    QString consumerApp; ///< Application consuming the stream (e.g., "obs", "firefox")
    quint32 consumerPID = 0; ///< PID of consuming application
    QPointer<EffectWindow> window; ///< Window being recorded (window streams only)
    qreal titlebarHeight = 32.0; ///< Cached titlebar height for button positioning
};

/**
 * @brief Interface for handling stream type-specific logic.
 *
 * Each screencast type (Window, Output, Region) has different requirements
 * for geometry extraction, signal connections, and property updates.
 * Implementations handle these differences.
 */
class IStreamTypeHandler : public QObject
{
    Q_OBJECT

public:
    explicit IStreamTypeHandler(QObject *parent = nullptr)
        : QObject(parent)
    {
    }

    virtual ~IStreamTypeHandler() = default;

    /**
     * @brief Process a new stream of this type.
     * @param path D-Bus object path
     * @param interfaces D-Bus interface map with type-specific properties
     * @param commonProps Common stream properties (ConsumerApp, ConsumerPID, etc.)
     * @return Stream info if successful, nullopt if pending/failed
     *
     * Extracts geometry and type-specific data from interfaces.
     * May return nullopt if stream requires pending state (e.g., window with 0x0 geometry).
     */
    virtual std::optional<ScreencastStreamInfo> processStream(
        const QString &path,
        const QVariantMap &interfaces,
        const QVariantMap &commonProps) = 0;

    /**
     * @brief Handle property changes for this stream type.
     * @param path D-Bus object path
     * @param info Current stream info (will be updated if geometry changed)
     * @param changedProps Changed D-Bus properties
     * @return true if geometry changed (repaint needed), false otherwise
     *
     * Updates stream info based on D-Bus property changes.
     * May update geometry, consumer info, or other type-specific data.
     */
    virtual bool handlePropertyChange(
        const QString &path,
        ScreencastStreamInfo &info,
        const QVariantMap &changedProps) = 0;

    /**
     * @brief Connect signals for geometry tracking.
     * @param path D-Bus object path
     * @param info Stream info with necessary references
     *
     * Sets up connections to track geometry changes specific to this stream type.
     * For example, window streams connect to windowFrameGeometryChanged.
     */
    virtual void connectSignals(
        const QString &path,
        const ScreencastStreamInfo &info) = 0;

    /**
     * @brief Disconnect signals when stream ends.
     * @param path D-Bus object path
     *
     * Removes signal connections created by connectSignals().
     */
    virtual void disconnectSignals(const QString &path) = 0;

Q_SIGNALS:
    /**
     * @brief Emitted when stream should be removed (e.g., window closed).
     * @param path D-Bus object path
     */
    void streamRemovalRequested(const QString &path);

    /**
     * @brief Emitted when a pending stream becomes ready for registration.
     * @param path D-Bus object path
     * @param info Complete stream info for the now-ready stream
     *
     * Used by handlers that defer stream creation (e.g., WindowStreamHandler
     * waiting for valid geometry). When the stream becomes ready, this signal
     * notifies the Effect to register it.
     */
    void pendingStreamReady(const QString &path, const ScreencastStreamInfo &info);
};

/**
 * @brief Factory for creating stream type handlers.
 */
class StreamTypeHandlerFactory
{
public:
    /**
     * @brief Create handler for the specified stream type.
     * @param type Stream type to handle
     * @param effects Effects handler for accessing KWin APIs
     * @param parent Parent QObject
     * @return Handler instance, or nullptr if type is invalid
     */
    static std::unique_ptr<IStreamTypeHandler> create(StreamType type,
                                                      EffectsHandler *effects,
                                                      QObject *parent = nullptr);
};

} // namespace KWin
