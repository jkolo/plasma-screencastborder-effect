# SPDX-FileCopyrightText: 2024 Jerzy Drozdz <jerzy.drozdz@jerzydrozdz.pl>
# SPDX-License-Identifier: GPL-2.0-or-later

# Generate D-Bus interface for reconfiguring effects
qt_add_dbus_interface(effects_interface_SRCS
    org.kde.kwin.Effects.xml
    kwineffects_interface
)

set(kwin_screencastborder_config_SRCS
    screencastborder_config.cpp
    ${effects_interface_SRCS}
)

ki18n_wrap_ui(kwin_screencastborder_config_SRCS screencastborder_config.ui)
kconfig_add_kcfg_files(kwin_screencastborder_config_SRCS ../screencastborderconfig.kcfgc)

kcoreaddons_add_plugin(kwin_screencastborder_config
    INSTALL_NAMESPACE "kwin/effects/configs"
)

target_sources(kwin_screencastborder_config PRIVATE ${kwin_screencastborder_config_SRCS})

target_link_libraries(kwin_screencastborder_config
    KF6::KCMUtils
    KF6::CoreAddons
    KF6::I18n
    Qt::DBus
)
