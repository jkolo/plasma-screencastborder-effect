/*
    SPDX-FileCopyrightText: 2025

    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "screencastbordereffect.h"

namespace KWin
{

KWIN_EFFECT_FACTORY_SUPPORTED(ScreencastBorderEffect,
                              "metadata.json.stripped",
                              return ScreencastBorderEffect::supported();)

} // namespace KWin

#include "main.moc"
