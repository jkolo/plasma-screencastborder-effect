# SPDX-FileCopyrightText: 2024 Jerzy Drozdz <jerzy.drozdz@jerzydrozdz.pl>
# SPDX-License-Identifier: GPL-2.0-or-later

#######################################
# Effect Plugin

# Generate stripped metadata (KWin expects metadata.json.stripped)
configure_file(metadata.json metadata.json.stripped COPYONLY)

set(screencastborder_SOURCES
    main.cpp
    screencastbordereffect.cpp
    screencastborderdbus.cpp
    screencastdbus_utils.cpp
    screencastborderbutton.cpp
    screencastborderrenderer.cpp
    screencastborderitem.cpp
    streamtypehandler.cpp
    windowstreamhandler.cpp
    outputstreamhandler.cpp
    regionstreamhandler.cpp
)

ecm_qt_declare_logging_category(screencastborder_SOURCES
    HEADER kwinscreencastborder_logging.h
    IDENTIFIER KWIN_SCREENCASTBORDER
    CATEGORY_NAME kwin_screencastborder
    DEFAULT_SEVERITY Warning
)

kconfig_add_kcfg_files(screencastborder_SOURCES
    screencastborderconfig.kcfgc
)

kcoreaddons_add_plugin(screencastborder
    INSTALL_NAMESPACE "kwin/effects/plugins"
)

target_sources(screencastborder PRIVATE ${screencastborder_SOURCES})

target_link_libraries(screencastborder PRIVATE
    KWin::kwin
    KF6::ConfigGui
    KF6::I18n
    Qt::DBus
)

install(FILES screencastborder.kcfg DESTINATION ${KDE_INSTALL_KCFGDIR})

#######################################
# Config Module
if(BUILD_KCM)
    add_subdirectory(kcm)
endif()
