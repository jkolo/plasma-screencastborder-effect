/*
    SPDX-FileCopyrightText: 2025
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "screencastbordereffect.h"
#include "core/output.h"
#include "core/rendertarget.h"
#include "core/renderviewport.h"
#include "effect/effecthandler.h"
#include "input.h"
#include "kwinscreencastborder_logging.h"
#include "scene/borderoutline.h"
#include "scene/windowitem.h"
#include "scene/workspacescene.h"
#include "screencastborderbutton.h"
#include "screencastborderconfig.h"
#include "screencastborderdbus.h"
#include "screencastborderrenderer.h"
#include "screencastdbus_utils.h"
#include "streamtypehandler.h"
#include "window.h"

#include <QDBusArgument>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>

namespace KWin
{

namespace
{
// KWin 6.7 added Effect::pointerMotion()/pointerButton() (returning void) that collide by
// signature with InputEventFilter's bool versions. A class can't override both, so the effect
// no longer inherits InputEventFilter; this adaptor takes that role and forwards to the effect.
class ScreencastInputFilter : public InputEventFilter
{
public:
    explicit ScreencastInputFilter(ScreencastBorderEffect *effect)
        : InputEventFilter(InputFilterOrder::ScreenEdge)
        , m_effect(effect)
    {
    }

    bool pointerMotion(PointerMotionEvent *event) override
    {
        return m_effect->handlePointerMotion(event);
    }

    bool pointerButton(PointerButtonEvent *event) override
    {
        return m_effect->handlePointerButton(event);
    }

private:
    ScreencastBorderEffect *m_effect;
};
} // namespace

ScreencastBorderEffect::ScreencastBorderEffect()
    : Effect()
{
    qCDebug(KWIN_SCREENCASTBORDER) << "ScreencastBorderEffect() constructor starting";

    ScreencastBorderConfig::instance(effects->config());
    loadConfig();

    // Create D-Bus client component
    m_dbusClient = new ScreencastDBusClient(this);

    // Connect D-Bus client signals
    connect(m_dbusClient, &ScreencastDBusClient::streamAdded,
            this, &ScreencastBorderEffect::onStreamAdded);
    connect(m_dbusClient, &ScreencastDBusClient::streamRemoved,
            this, &ScreencastBorderEffect::onStreamRemoved);
    connect(m_dbusClient, &ScreencastDBusClient::streamPropertiesChanged,
            this, &ScreencastBorderEffect::onStreamPropertiesChanged);
    connect(m_dbusClient, &ScreencastDBusClient::serviceConnected,
            this, &ScreencastBorderEffect::onServiceConnected);
    connect(m_dbusClient, &ScreencastDBusClient::serviceDisconnected,
            this, &ScreencastBorderEffect::onServiceDisconnected);

    // Create button controller component
    m_buttonController = new ScreencastButtonController(this);
    m_buttonController->setShowButtons(ScreencastBorderConfig::showStopButton());

    // Connect button controller signals
    connect(m_buttonController, &ScreencastButtonController::stopRequested,
            this, &ScreencastBorderEffect::onStopRequested);
    connect(m_buttonController, &ScreencastButtonController::repaintNeeded,
            this, &ScreencastBorderEffect::onRepaintNeeded);

    // Create stream type handlers
    m_handlers[StreamType::Window] = StreamTypeHandlerFactory::create(StreamType::Window, effects, this);
    m_handlers[StreamType::Output] = StreamTypeHandlerFactory::create(StreamType::Output, effects, this);
    m_handlers[StreamType::Region] = StreamTypeHandlerFactory::create(StreamType::Region, effects, this);

    // Connect handler signals
    for (auto &[type, handler] : m_handlers) {
        // geometryUpdateNeeded signal no longer needed - WindowItem children follow parent automatically
        connect(handler.get(), &IStreamTypeHandler::streamRemovalRequested,
                this, &ScreencastBorderEffect::onStreamRemovalRequested);
        connect(handler.get(), &IStreamTypeHandler::pendingStreamReady,
                this, &ScreencastBorderEffect::onPendingStreamReady);
    }

    // Connect to D-Bus service
    m_dbusClient->connectToService();

    // Register input filter (composition adaptor; see ScreencastInputFilter)
    m_inputFilter = std::make_unique<ScreencastInputFilter>(this);
    input()->installInputEventFilter(m_inputFilter.get());

    qCDebug(KWIN_SCREENCASTBORDER) << "ScreencastBorderEffect() constructor complete";
}

ScreencastBorderEffect::~ScreencastBorderEffect()
{
    if (m_inputFilter) {
        input()->uninstallInputEventFilter(m_inputFilter.get());
    }
    // Handlers automatically cleaned up via unique_ptr
}

void ScreencastBorderEffect::loadConfig()
{
    ScreencastBorderConfig::self()->read();
    m_borderColor = ScreencastBorderConfig::borderColor();
    m_borderWidth = ScreencastBorderConfig::borderWidth();

    // Load per-application settings from JSON
    m_applicationSettings.clear();
    QString appSettingsJson = ScreencastBorderConfig::applicationSettings();
    if (!appSettingsJson.isEmpty() && appSettingsJson != QStringLiteral("{}")) {
        QJsonDocument doc = QJsonDocument::fromJson(appSettingsJson.toUtf8());
        if (doc.isObject()) {
            QJsonObject rootObj = doc.object();
            for (auto it = rootObj.constBegin(); it != rootObj.constEnd(); ++it) {
                QString appName = it.key().toLower(); // Normalize to lowercase for case-insensitive lookup
                if (it.value().isObject()) {
                    QJsonObject settingsObj = it.value().toObject();

                    // Use AppColorSettings::fromJson() to parse settings
                    QString settingsJson = QString::fromUtf8(QJsonDocument(settingsObj).toJson(QJsonDocument::Compact));
                    AppColorSettings settings = AppColorSettings::fromJson(settingsJson);

                    m_applicationSettings[appName] = settings;

                    qCDebug(KWIN_SCREENCASTBORDER) << "Loaded settings for app:" << appName
                                                   << "mode:" << static_cast<int>(settings.mode)
                                                   << "color:" << settings.customColor.name();
                }
            }
        }
    }

    qCDebug(KWIN_SCREENCASTBORDER) << "loadConfig(): m_borderColor=" << m_borderColor
                                   << "isValid=" << m_borderColor.isValid()
                                   << "rgb=0x" << QString::number(m_borderColor.rgb(), 16)
                                   << "m_borderWidth=" << m_borderWidth
                                   << "applicationSettings count=" << m_applicationSettings.size();
}

void ScreencastBorderEffect::reconfigure(ReconfigureFlags flags)
{
    Q_UNUSED(flags);

    // Store old configuration to detect changes
    QColor oldBorderColor = m_borderColor;
    int oldBorderWidth = m_borderWidth;
    int oldAppSettingsCount = m_applicationSettings.size();

    // Reload configuration
    // Note: Don't call ScreencastBorderConfig::self()->load() here as it may
    // reset to defaults if keys don't exist in config file. The config is already
    // loaded and KCModule::save() commits changes to the underlying KConfigSkeleton.
    loadConfig();

    // Detect what changed
    bool borderColorChanged = (m_borderColor != oldBorderColor);
    bool borderWidthChanged = (m_borderWidth != oldBorderWidth);
    // Simple heuristic: if the count changed, settings changed
    // (could be improved by comparing keys/values, but this is sufficient for now)
    bool appSettingsChanged = (m_applicationSettings.size() != oldAppSettingsCount);
    bool visualsChanged = borderColorChanged || borderWidthChanged || appSettingsChanged;

    qCDebug(KWIN_SCREENCASTBORDER) << "reconfigure(): borderColorChanged=" << borderColorChanged
                                   << "borderWidthChanged=" << borderWidthChanged
                                   << "appSettingsChanged=" << appSettingsChanged;

    // Update button visibility
    if (m_buttonController) {
        m_buttonController->setShowButtons(ScreencastBorderConfig::showStopButton());
    }

    // Apply live updates to existing borders and buttons
    if (visualsChanged) {
        // Collect streams that should be removed (newly filtered)
        QVector<QString> streamsToRemove;

        for (auto it = m_activeScreencasts.begin(); it != m_activeScreencasts.end(); ++it) {
            const QString &path = it.key();
            const ScreencastStreamInfo &info = it.value();

            // Re-evaluate filtering (app might be newly excluded)
            bool shouldFilter = shouldFilterStream(info.consumerApp);
            if (shouldFilter) {
                qCDebug(KWIN_SCREENCASTBORDER) << "Stream now filtered by app settings:" << path << info.consumerApp;
                streamsToRemove.append(path);
                continue;
            }

            // Re-apply per-app color/width to this stream's border and button
            applyAppColorToStream(path, info);
        }

        // Remove newly-filtered streams
        for (const QString &path : streamsToRemove) {
            qCDebug(KWIN_SCREENCASTBORDER) << "Removing newly-filtered stream:" << path;
            onStreamRemoved(path);
        }
    }

    // Refresh stream list to discover streams that started while effect was disabled
    // This handles the case where effect is enabled mid-recording
    if (m_dbusClient && m_dbusClient->isConnected()) {
        qCDebug(KWIN_SCREENCASTBORDER) << "Refreshing stream list after reconfigure";
        m_dbusClient->refreshStreams();
    }

    effects->addRepaintFull();
}

void ScreencastBorderEffect::applyAppColorToStream(const QString &path, const ScreencastStreamInfo &info)
{
    // Resolve the per-application color for the current consumer and push it to
    // the existing border/button items (no-op if they haven't been created yet).
    QColor newColor = getColorForApplication(info.consumerApp);
    newColor.setAlpha(240); // Consistent alpha for border/button

    auto borderIt = m_borderItems.find(path);
    if (borderIt != m_borderItems.end()) {
        OutlinedBorderItem *borderItem = borderIt->second.get();
        BorderOutline currentOutline = borderItem->outline();

        // Create new outline with updated color/width (preserve radius)
        BorderOutline newOutline(m_borderWidth, newColor, currentOutline.radius());

        if (newOutline != currentOutline) {
            qCDebug(KWIN_SCREENCASTBORDER) << "Updating border for stream:" << path
                                           << "color:" << newColor.name()
                                           << "width:" << m_borderWidth;
            borderItem->setOutline(newOutline);
        }
    }

    auto buttonIt = m_buttonItems.find(path);
    if (buttonIt != m_buttonItems.end()) {
        ButtonItem *buttonItem = buttonIt->second.get();

        qCDebug(KWIN_SCREENCASTBORDER) << "Updating button for stream:" << path
                                       << "color:" << newColor.name()
                                       << "width:" << m_borderWidth;
        buttonItem->setBorderColor(newColor);
        buttonItem->setBorderWidth(m_borderWidth);
    }
}

void ScreencastBorderEffect::onStreamAdded(const QString &path, StreamType type, const QVariantMap &interfaces)
{
    qCDebug(KWIN_SCREENCASTBORDER) << "onStreamAdded:" << path << "type:" << static_cast<int>(type);

    // Get handler for this stream type
    auto it = m_handlers.find(type);
    if (it == m_handlers.end()) {
        qCWarning(KWIN_SCREENCASTBORDER) << "No handler for stream type:" << static_cast<int>(type);
        return;
    }

    IStreamTypeHandler *handler = it->second.get();

    // Extract common properties
    QVariantMap commonProps;
    const QVariant interfaceValue = interfaces.value(QStringLiteral("org.kde.KWin.ScreenCast"));
    if (interfaceValue.canConvert<QDBusArgument>()) {
        const QDBusArgument arg = interfaceValue.value<QDBusArgument>();
        arg >> commonProps;
    } else {
        commonProps = interfaceValue.toMap();
    }

    // Filter by consumer application (business logic in presentation layer)
    QString consumerApp = commonProps.value(QStringLiteral("ConsumerApp")).toString();
    if (shouldFilterStream(consumerApp)) {
        qCDebug(KWIN_SCREENCASTBORDER) << "Filtering stream from hidden application:" << consumerApp;
        return;
    }

    // Process stream via handler
    auto streamInfoOpt = handler->processStream(path, interfaces, commonProps);

    if (!streamInfoOpt.has_value()) {
        // Stream is pending (e.g., window with 0x0 geometry)
        // Handler will emit pendingStreamReady when ready
        qCDebug(KWIN_SCREENCASTBORDER) << "Stream is pending, handler will notify when ready:" << path;
        return;
    }

    // Register the screencast
    registerScreencast(streamInfoOpt.value());
}

void ScreencastBorderEffect::onStreamRemoved(const QString &path)
{
    qCDebug(KWIN_SCREENCASTBORDER) << "onStreamRemoved:" << path;

    // Remove from active screencasts
    if (m_activeScreencasts.remove(path) > 0) {
        qCDebug(KWIN_SCREENCASTBORDER) << "Border deactivated for" << path;

        // Disconnect handler signals (handler will clean up pending windows)
        for (auto &[type, handler] : m_handlers) {
            handler->disconnectSignals(path);
        }

        // Remove button
        m_buttonController->removeButton(path);

        // Remove border item (unique_ptr auto-deletes)
        m_borderItems.erase(path);

        // Remove button item (unique_ptr auto-deletes)
        m_buttonItems.erase(path);

        // Remove from pending borders if present (race condition cleanup)
        m_pendingBorders.erase(path);

        effects->addRepaintFull();
    }
}

void ScreencastBorderEffect::onStreamPropertiesChanged(const QString &path, const QVariantMap &changedProps)
{
    qCDebug(KWIN_SCREENCASTBORDER) << "onStreamPropertiesChanged:" << path;

    // Check if this is an active screencast
    if (!m_activeScreencasts.contains(path)) {
        // Not an active stream - handler will handle pending windows via pendingStreamReady signal
        return;
    }

    auto &info = m_activeScreencasts[path];

    // Update consumer app if changed
    if (changedProps.contains(QStringLiteral("ConsumerApp"))) {
        QString newConsumerApp = changedProps.value(QStringLiteral("ConsumerApp")).toString();
        if (newConsumerApp != info.consumerApp) {
            info.consumerApp = newConsumerApp;
            qCDebug(KWIN_SCREENCASTBORDER) << "Consumer app updated for" << path << ":" << newConsumerApp;

            // The consumer may have resolved only after the detection timeout
            // already registered this stream with an empty ConsumerApp, so the
            // per-application rules were never applied. Re-evaluate them now.
            if (shouldFilterStream(newConsumerApp)) {
                qCDebug(KWIN_SCREENCASTBORDER) << "Stream now excluded after late consumer detection:"
                                               << path << newConsumerApp;
                onStreamRemoved(path); // invalidates 'info' reference - must return
                return;
            }
            applyAppColorToStream(path, info);
        }
    }

    // Update consumer PID if changed (with validation)
    if (changedProps.contains(QStringLiteral("ConsumerPID"))) {
        quint32 newPID = changedProps.value(QStringLiteral("ConsumerPID")).toUInt();
        if (validatePID(newPID)) {
            info.consumerPID = newPID;
            qCDebug(KWIN_SCREENCASTBORDER) << "Consumer PID updated for" << path << ":" << info.consumerPID;
        } else {
            qCWarning(KWIN_SCREENCASTBORDER) << "Invalid ConsumerPID from D-Bus for" << path << ":" << newPID;
        }
    }

    // Let handler process type-specific property changes
    auto handlerIt = m_handlers.find(info.type);
    if (handlerIt != m_handlers.end()) {
        bool geometryChanged = handlerIt->second->handlePropertyChange(path, info, changedProps);

        if (geometryChanged) {
            updateButtonGeometryForStream(path);
            effects->addRepaintFull();
        }
    }
}

void ScreencastBorderEffect::onServiceConnected()
{
    qCDebug(KWIN_SCREENCASTBORDER) << "ScreencastManager service connected";
}

void ScreencastBorderEffect::onServiceDisconnected()
{
    qCDebug(KWIN_SCREENCASTBORDER) << "ScreencastManager service disconnected, clearing state";
    m_activeScreencasts.clear();
    // Handlers will clean up their own pending windows
    effects->addRepaintFull();
}

void ScreencastBorderEffect::onStopRequested(const QString &streamId)
{
    qCDebug(KWIN_SCREENCASTBORDER) << "Stop requested for:" << streamId;
    m_dbusClient->stopStream(streamId);
}

void ScreencastBorderEffect::onRepaintNeeded()
{
    effects->addRepaintFull();
}

void ScreencastBorderEffect::onWindowGeometryChanged(const QRectF &oldGeometry)
{
    Q_UNUSED(oldGeometry);

    // Get the Window that emitted the signal
    Window *window = qobject_cast<Window *>(sender());
    if (!window) {
        return;
    }

    // Find the stream for this window
    QString streamPath;
    for (const auto &[path, info] : m_activeScreencasts.asKeyValueRange()) {
        if (info.type == StreamType::Window && info.window && info.window->window() == window) {
            streamPath = path;
            break;
        }
    }

    if (streamPath.isEmpty()) {
        return; // Window not associated with any active stream
    }

    // Update stream geometry
    QRect newGeometry = window->frameGeometry().toRect();
    m_activeScreencasts[streamPath].geometry = newGeometry;

    qCDebug(KWIN_SCREENCASTBORDER) << "Window geometry changed for stream:" << streamPath
                                   << "new geometry:" << newGeometry;

    // Update border item's innerRect (border size must match new window size)
    auto borderIt = m_borderItems.find(streamPath);
    if (borderIt != m_borderItems.end()) {
        QRectF innerRect = QRectF(
                               0, 0,
                               newGeometry.width(),
                               newGeometry.height())
                               .adjusted(m_borderWidth, m_borderWidth, -m_borderWidth, -m_borderWidth);

        borderIt->second->setInnerRect(innerRect);
        qCDebug(KWIN_SCREENCASTBORDER) << "Updated border innerRect to:" << innerRect;
    }

    // Update button geometry (for hit testing - button position stays window-relative)
    updateButtonGeometryForStream(streamPath);

    // Update ButtonItem position to reflect clamped position (same logic as drag handling)
    auto buttonIt = m_buttonItems.find(streamPath);
    if (buttonIt != m_buttonItems.end() && buttonIt->second) {
        auto *button = m_buttonController->getButton(streamPath);
        if (button) {
            qreal scale = button->scale > 0 ? button->scale : 1.0;

            // Convert to window-relative coords
            QRect windowGeometry = window->frameGeometry().toRect();
            QPointF position(
                (button->buttonRect.x() / scale) - windowGeometry.x(),
                (button->buttonRect.y() / scale) - windowGeometry.y());

            buttonIt->second->setPosition(position);
        }
    }

    effects->addRepaintFull();
}

void ScreencastBorderEffect::onStreamRemovalRequested(const QString &path)
{
    qCDebug(KWIN_SCREENCASTBORDER) << "Stream removal requested for:" << path;

    if (m_activeScreencasts.remove(path) > 0) {
        // Disconnect handler signals
        for (auto &[type, handler] : m_handlers) {
            handler->disconnectSignals(path);
        }

        // Remove button
        m_buttonController->removeButton(path);

        // Remove border item (unique_ptr auto-deletes)
        m_borderItems.erase(path);

        effects->addRepaintFull();
    }
}

void ScreencastBorderEffect::onPendingStreamReady(const QString &path, const ScreencastStreamInfo &info)
{
    qCDebug(KWIN_SCREENCASTBORDER) << "Pending stream ready:" << path;

    // Register the now-ready stream
    registerScreencast(info);

    effects->addRepaintFull();
}

void ScreencastBorderEffect::registerScreencast(const ScreencastStreamInfo &streamInfo)
{
    qCDebug(KWIN_SCREENCASTBORDER) << "Registering screencast:" << streamInfo.objectPath
                                   << "geometry:" << streamInfo.geometry
                                   << "type:" << static_cast<int>(streamInfo.type);

    // Add to active screencasts (streamInfo now contains all necessary data including type)
    m_activeScreencasts[streamInfo.objectPath] = streamInfo;

    // Connect handler signals for this stream
    auto handlerIt = m_handlers.find(streamInfo.type);
    if (handlerIt != m_handlers.end()) {
        handlerIt->second->connectSignals(streamInfo.objectPath, streamInfo);
    }

    // Check if WindowItem is available for window streams (race condition mitigation)
    if (streamInfo.type == StreamType::Window) {
        if (!streamInfo.window || !streamInfo.window->windowItem()) {
            qCDebug(KWIN_SCREENCASTBORDER) << "WindowItem not ready for" << streamInfo.objectPath
                                           << "- adding to pending borders (will retry)";
            m_pendingBorders[streamInfo.objectPath] = streamInfo;
            effects->addRepaintFull(); // Trigger tryCreatePendingBorders in next paint
            return;
        }
    }

    // WindowItem available (or not needed) - create border and button immediately
    createBorderAndButton(streamInfo.objectPath, streamInfo);

    effects->addRepaintFull();
}

void ScreencastBorderEffect::createBorderItem(const ScreencastStreamInfo &streamInfo)
{
    // Get color for this application (may be custom or default)
    QColor borderColor = getColorForApplication(streamInfo.consumerApp);
    borderColor.setAlpha(240); // Consistent alpha for border
    BorderOutline outline(m_borderWidth, borderColor, BorderRadius());

    if (streamInfo.type == StreamType::Window && streamInfo.window) {
        // For window streams: attach border to WindowItem (window-relative coordinates)
        // This allows border to participate in ALL window effects (wobbly, magic lamp, etc.)
        // Border WILL be captured in screencast stream (user-requested behavior)
        // Border automatically follows window transformations via scene graph

        // Convert to window-relative coordinates (0,0 = top-left window corner)
        QRect windowGeometry = streamInfo.window->frameGeometry().toRect();
        QRectF innerRect = QRectF(
                               0, 0,
                               windowGeometry.width(),
                               windowGeometry.height())
                               .adjusted(m_borderWidth, m_borderWidth, -m_borderWidth, -m_borderWidth);

        auto borderItem = std::make_unique<OutlinedBorderItem>(
            innerRect,
            outline,
            streamInfo.window->windowItem()); // Window-relative parent
        // No setZ() - inherits window's Z-order automatically

        m_borderItems[streamInfo.objectPath] = std::move(borderItem);

        qCDebug(KWIN_SCREENCASTBORDER) << "Created window border in WindowItem (window-relative coordinates)";
    } else {
        // For output/region streams: use overlayItem (no associated window)
        // Border should render INWARD (inside monitor bounds), not outward
        // OutlinedBorderItem uses inflate() which expands rect outward by borderWidth
        // So we pre-shrink the rect by borderWidth to compensate
        QRectF innerRect = streamInfo.geometry.adjusted(
            m_borderWidth, m_borderWidth, -m_borderWidth, -m_borderWidth);

        auto borderItem = std::make_unique<OutlinedBorderItem>(
            innerRect,
            outline,
            effects->scene()->overlayItem());
        borderItem->setZ(90); // Explicit Z for overlay children
        m_borderItems[streamInfo.objectPath] = std::move(borderItem);
        qCDebug(KWIN_SCREENCASTBORDER) << "Created output/region border in overlayItem (inward rendering)";
    }
}

void ScreencastBorderEffect::createButtonItem(const ScreencastStreamInfo &streamInfo)
{
    auto *button = m_buttonController->getButton(streamInfo.objectPath);
    if (!button) {
        return;
    }

    Item *parent = nullptr;
    QPointF position;
    qreal scale = button->scale > 0 ? button->scale : 1.0;

    if (streamInfo.type == StreamType::Window && streamInfo.window) {
        // Window streams: attach to WindowItem (window-relative coordinates)
        // Button will be captured in stream and animate with window effects
        parent = streamInfo.window->windowItem();

        // Convert from screen coords to window-relative coords
        QRect windowGeometry = streamInfo.window->frameGeometry().toRect();
        position = QPointF(
            (button->buttonRect.x() / scale) - windowGeometry.x(),
            (button->buttonRect.y() / scale) - windowGeometry.y());

        qCDebug(KWIN_SCREENCASTBORDER) << "Button uses WindowItem parent (window-relative coords)";
    } else {
        // Output/region streams: attach to overlayItem (screen coordinates)
        // Button NOT captured in stream, always visible on top
        parent = effects->scene()->overlayItem();
        position = QPointF(
            button->buttonRect.x() / scale,
            button->buttonRect.y() / scale);

        qCDebug(KWIN_SCREENCASTBORDER) << "Button uses overlayItem parent (screen coords)";
    }

    if (parent) {
        // Get color for this application (may be custom or default)
        QColor borderColor = getColorForApplication(streamInfo.consumerApp);
        borderColor.setAlpha(240); // Consistent alpha for border/button

        auto buttonItem = std::make_unique<ButtonItem>(button, parent);
        buttonItem->setPosition(position);
        buttonItem->setBorderColor(borderColor);
        buttonItem->setBorderWidth(m_borderWidth);

        // Don't set explicit Z value - let scene graph handle Z-ordering naturally

        m_buttonItems[streamInfo.objectPath] = std::move(buttonItem);
        qCDebug(KWIN_SCREENCASTBORDER) << "Created ButtonItem in scene graph";
    }
}

void ScreencastBorderEffect::setupWindowGeometryTracking(Window *window)
{
    if (!window) {
        return;
    }

    // Track window geometry changes to update border size and button geometry
    // Note: Position follows automatically via WindowItem transforms, but size must be explicitly updated
    connect(window, &Window::frameGeometryChanged,
            this, &ScreencastBorderEffect::onWindowGeometryChanged);
}

void ScreencastBorderEffect::createBorderAndButton(const QString &path, const ScreencastStreamInfo &streamInfo)
{
    qCDebug(KWIN_SCREENCASTBORDER) << "Creating border and button for:" << path;

    // Create button state and calculate geometry
    m_buttonController->createButton(path);
    updateButtonGeometryForStream(path);

    // Create border item in scene graph
    createBorderItem(streamInfo);

    // Create button item in scene graph
    createButtonItem(streamInfo);

    // Setup window geometry tracking for window streams
    if (streamInfo.type == StreamType::Window && streamInfo.window) {
        if (Window *win = streamInfo.window->window()) {
            setupWindowGeometryTracking(win);
        }
    }
}

void ScreencastBorderEffect::tryCreatePendingBorders()
{
    // Retry creating borders for streams where WindowItem wasn't ready
    for (auto it = m_pendingBorders.begin(); it != m_pendingBorders.end();) {
        const QString &path = it->first;
        const ScreencastStreamInfo &info = it->second;

        // Check if window still exists
        if (!info.window) {
            qCDebug(KWIN_SCREENCASTBORDER) << "Pending border window deleted:" << path;
            it = m_pendingBorders.erase(it);
            continue;
        }

        // Check if WindowItem is now available
        if (info.window->windowItem()) {
            qCDebug(KWIN_SCREENCASTBORDER) << "WindowItem now available for pending border:" << path;
            createBorderAndButton(path, info);
            it = m_pendingBorders.erase(it);
        } else {
            ++it;
        }
    }
}

void ScreencastBorderEffect::updateButtonGeometryForStream(const QString &path)
{
    auto it = m_activeScreencasts.find(path);
    if (it == m_activeScreencasts.end()) {
        return;
    }

    const ScreencastStreamInfo &info = it.value();

    // Assume scale 1.0 for now - will be updated during paintScreen with actual scale
    qreal scale = 1.0;

    // Find the output containing this geometry to get actual scale
    const auto outputs = effects->screens();
    for (LogicalOutput *output : outputs) {
        if (output->geometry().intersects(info.geometry)) {
            scale = output->scale();
            break;
        }
    }

    // ALL geometry (window, output, region) is in logical coordinates
    // No special case needed - just convert to device coordinates for button controller
    QRectF logicalGeometry = info.geometry;

    // Convert logical to device coordinates for button controller
    QRectF scaledGeometry(
        logicalGeometry.x() * scale,
        logicalGeometry.y() * scale,
        logicalGeometry.width() * scale,
        logicalGeometry.height() * scale);

    m_buttonController->updateButtonGeometry(path, scaledGeometry, scale);
}

void ScreencastBorderEffect::paintScreen(const RenderTarget &renderTarget, const RenderViewport &viewport,
                                         int mask, const Region &region, LogicalOutput *screen)
{
    // Store current output for use in drawWindow() (multi-monitor clipping)
    m_currentOutput = screen;

    // Try creating any pending borders (race condition mitigation)
    if (!m_pendingBorders.empty()) {
        tryCreatePendingBorders();
    }

    // Update button animations (fade in/out based on interaction)
    m_buttonController->updateAnimations(QDateTime::currentMSecsSinceEpoch());

    // Update button geometry and rendering
    for (auto &[path, buttonItem] : m_buttonItems) {
        if (!buttonItem) {
            continue;
        }

        auto *button = m_buttonController->getButton(path);
        if (!button) {
            continue;
        }

        // If button is being dragged, recalculate geometry and update position
        if (button->isDragging) {
            updateButtonGeometryForStream(path);

            // Position changed due to drag - update ButtonItem position
            qreal scale = button->scale > 0 ? button->scale : 1.0;
            QPointF position;
            auto streamIt = m_activeScreencasts.find(path);
            if (streamIt != m_activeScreencasts.end()) {
                const ScreencastStreamInfo &streamInfo = streamIt.value();

                if (streamInfo.type == StreamType::Window && streamInfo.window) {
                    // Window streams: convert to window-relative coords
                    QRect windowGeometry = streamInfo.window->frameGeometry().toRect();
                    position = QPointF(
                        (button->buttonRect.x() / scale) - windowGeometry.x(),
                        (button->buttonRect.y() / scale) - windowGeometry.y());
                } else {
                    // Output/region streams: use screen coords directly
                    position = QPointF(
                        button->buttonRect.x() / scale,
                        button->buttonRect.y() / scale);
                }

                buttonItem->setPosition(position);
            }
        }
        // When not dragging, position is NOT updated:
        // - WindowItem children automatically follow parent transformations (move/resize)
        // - overlayItem children remain in fixed screen positions

        // Update button rendering (handles collapse animation, opacity, textures)
        buttonItem->updateButton();
    }

    effects->paintScreen(renderTarget, viewport, mask, region, screen);

    // Border and button rendering handled by scene graph (OutlinedBorderItem + ButtonItem)
    // WindowItem children automatically inherit all parent transformations (wobbly, magic lamp, etc.)
}

// prePaintWindow() removed - no longer needed with WindowItem parenting

void ScreencastBorderEffect::drawWindow(const RenderTarget &renderTarget, const RenderViewport &viewport,
                                        EffectWindow *w, int mask, const Region &region, WindowPaintData &data)
{
    effects->drawWindow(renderTarget, viewport, w, mask, region, data);

    // Border rendering handled by scene graph (OutlinedBorderItem)
    // WindowItem children automatically inherit parent transformations
}

bool ScreencastBorderEffect::handlePointerMotion(PointerMotionEvent *event)
{
    if (m_activeScreencasts.isEmpty()) {
        return false;
    }

    QPointF pos = event->position;
    qint64 currentTime = QDateTime::currentMSecsSinceEpoch();

    // Let button controller handle the motion
    bool consumed = m_buttonController->handlePointerMotion(pos, currentTime);

    // If dragging, update button geometry based on stream geometry
    // (Button controller needs current geometry to calculate new ratio)
    if (consumed) {
        for (const auto &[path, info] : m_activeScreencasts.asKeyValueRange()) {
            auto *button = m_buttonController->getButton(path);
            if (button && button->isDragging) {
                updateButtonGeometryForStream(path);
            }
        }
    }

    return consumed;
}

bool ScreencastBorderEffect::handlePointerButton(PointerButtonEvent *event)
{
    if (m_activeScreencasts.isEmpty()) {
        return false;
    }

    QPointF pos = event->position;
    bool pressed = (event->state == PointerButtonState::Pressed);
    qint64 currentTime = QDateTime::currentMSecsSinceEpoch();

    // Check for occlusion before letting button controller handle the event
    if (pressed && event->button == Qt::LeftButton) {
        for (const auto &[path, info] : m_activeScreencasts.asKeyValueRange()) {
            auto *button = m_buttonController->getButton(path);
            if (button && button->buttonRectLogical.contains(pos)) {
                if (isButtonOccluded(pos, info)) {
                    qCDebug(KWIN_SCREENCASTBORDER) << "Button occluded, ignoring click";
                    return false;
                }
            }
        }
    }

    return m_buttonController->handlePointerButton(pos, event->button, pressed, currentTime);
}

bool ScreencastBorderEffect::isButtonOccluded(const QPointF &pos, const ScreencastStreamInfo &info) const
{
    // For window streams, verify the click is on the actual recorded window (not occluded)
    if (info.type == StreamType::Window) {
        Window *topWindow = input()->findToplevel(pos);
        if (!info.window || !topWindow || topWindow != info.window->window()) {
            // Button is occluded by another window
            return true;
        }
    }
    // For output/region streams, buttons are in overlay layer (always on top)
    // Scene graph renders them above all windows via overlayItem parent, so they can't be occluded
    else {
        // No occlusion check needed - overlay items are always clickable
        return false;
    }

    return false;
}

bool ScreencastBorderEffect::shouldFilterStream(const QString &consumerApp) const
{
    return shouldExcludeApplication(consumerApp);
}

bool ScreencastBorderEffect::shouldExcludeApplication(const QString &consumerApp) const
{
    // Empty consumer app means detection hasn't happened yet - don't filter
    if (consumerApp.isEmpty()) {
        return false;
    }

    // Check if application has exclusion configured (case-insensitive lookup)
    auto it = m_applicationSettings.find(consumerApp.toLower());
    if (it != m_applicationSettings.end() && it->mode == AppColorMode::Excluded) {
        qCDebug(KWIN_SCREENCASTBORDER) << "Excluding stream from application:" << consumerApp;
        return true;
    }

    return false;
}

QColor ScreencastBorderEffect::getColorForApplication(const QString &consumerApp) const
{
    // Empty consumer app means detection hasn't happened yet - use default
    if (consumerApp.isEmpty()) {
        qCDebug(KWIN_SCREENCASTBORDER) << "getColorForApplication: consumerApp is empty, using default color"
                                       << m_borderColor.name();
        return m_borderColor;
    }

    // Check if application has custom color configured (case-insensitive lookup)
    auto it = m_applicationSettings.find(consumerApp.toLower());
    if (it == m_applicationSettings.end()) {
        // No configuration for this app - use default
        qCDebug(KWIN_SCREENCASTBORDER) << "getColorForApplication: No settings found for" << consumerApp
                                       << "(normalized:" << consumerApp.toLower() << ")"
                                       << "- using default color" << m_borderColor.name();
        return m_borderColor;
    }

    // Application is configured - return appropriate color based on mode
    qCDebug(KWIN_SCREENCASTBORDER) << "getColorForApplication: Found settings for" << consumerApp
                                   << "mode:" << static_cast<int>(it->mode)
                                   << "customColor:" << it->customColor.name();

    switch (it->mode) {
    case AppColorMode::Custom:
        qCDebug(KWIN_SCREENCASTBORDER) << "getColorForApplication: Using custom color" << it->customColor.name()
                                       << "for app:" << consumerApp;
        return it->customColor;
    case AppColorMode::Default:
    case AppColorMode::Excluded:
        // For Default and Excluded modes, return global color
        // (Excluded shouldn't reach here since stream should be filtered)
        qCDebug(KWIN_SCREENCASTBORDER) << "getColorForApplication: Using default/excluded mode, returning"
                                       << m_borderColor.name() << "for app:" << consumerApp;
        return m_borderColor;
    }

    // Fallback (should never reach here)
    qCDebug(KWIN_SCREENCASTBORDER) << "getColorForApplication: Unexpected fallback for app:" << consumerApp;
    return m_borderColor;
}

// findStreamPathForWindow() removed - no longer needed with WindowItem parenting
// calculateWindowTransform() removed - WindowItem children inherit transforms automatically

bool ScreencastBorderEffect::supported()
{
    return effects->isOpenGLCompositing();
}

} // namespace KWin

#include "moc_screencastbordereffect.cpp"
