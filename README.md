# Screencast Border Indicator Effect

A KWin effect plugin that provides visual feedback for active screencast recordings by drawing colored borders around the recorded area.

## Features

- Colored border rendering for window/output/region screencasts
- Interactive stop button with drag-to-reposition capability
- Auto-hide/show animation for button based on mouse proximity
- Pin button to keep button visible permanently
- Multi-monitor support with proper coordinate scaling
- Per-application color customization
- Consumer application detection and display

## Requirements

- KDE Plasma 6.x
- KWin 6.5.3 or later (with D-Bus API for screencast stream introspection)
- Qt 6.9.0+
- KDE Frameworks 6.18.0+

## Building

```bash
mkdir build && cd build
cmake ..
make
sudo make install
```

## Configuration

The effect can be configured through KDE System Settings:
1. Open System Settings
2. Navigate to Workspace Behavior → Desktop Effects
3. Find "Screencast Border" and click the configuration button

### Per-Application Settings

You can customize behavior for specific applications:
- **Default**: Use the global border color
- **Excluded**: Don't show border for this application's screencasts
- **Custom**: Use a custom color for this application

## How It Works

This effect connects to KWin's D-Bus API (`org.kde.KWin` at `/org/kde/KWin/ScreenCast`) to monitor active screencast streams. When a stream is detected, the effect:

1. Determines the stream type (window, output, or region)
2. Calculates the appropriate geometry for the border
3. Renders a colored border around the recorded area
4. Optionally shows a stop button for quick termination

The effect requires KWin to expose the screencast stream D-Bus API, which was added in KWin 6.5.3.

## License

GPL-2.0-or-later

## Author

Jerzy Drozdz <jerzy.drozdz@jerzydrozdz.pl>
