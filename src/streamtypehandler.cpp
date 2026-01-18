/*
    SPDX-FileCopyrightText: 2025
    SPDX-License-Identifier: GPL-2.0-or-later
*/

#include "streamtypehandler.h"
#include "outputstreamhandler.h"
#include "regionstreamhandler.h"
#include "windowstreamhandler.h"

namespace KWin
{

std::unique_ptr<IStreamTypeHandler> StreamTypeHandlerFactory::create(StreamType type,
                                                                     EffectsHandler *effects,
                                                                     QObject *parent)
{
    switch (type) {
    case StreamType::Window:
        return std::make_unique<WindowStreamHandler>(effects, parent);
    case StreamType::Output:
        return std::make_unique<OutputStreamHandler>(effects, parent);
    case StreamType::Region:
        return std::make_unique<RegionStreamHandler>(parent);
    }
    return nullptr;
}

} // namespace KWin
