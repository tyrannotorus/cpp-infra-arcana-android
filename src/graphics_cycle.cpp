// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include "graphics_cycle.hpp"

#include <cstddef>
#include <cstdint>

#include "SDL_timer.h"
#include "debug.hpp"
#include "state.hpp"

// -----------------------------------------------------------------------------
// Private
// -----------------------------------------------------------------------------
static const size_t s_nr_cycle_types = (size_t)GraphicsCycle::END;
static uint32_t s_last_cycle_ms[s_nr_cycle_types] = {};
static int s_cycle_nr[s_nr_cycle_types] = {};

static uint32_t cycle_delay_ms(const GraphicsCycle cycle)
{
    switch (cycle) {
    case GraphicsCycle::fast:
        return 200;

    case GraphicsCycle::slow:
        return 1400;

    case GraphicsCycle::END:
        break;
    }

    ASSERT(false);

    return 0;
}

// -----------------------------------------------------------------------------
// graphics_cycle
// -----------------------------------------------------------------------------
namespace graphics_cycle
{
bool step()
{
    bool did_step = false;

    const auto current_time_ms = SDL_GetTicks();

    for (size_t i = 0; i < s_nr_cycle_types; ++i) {
        const auto cycle = (GraphicsCycle)i;

        const auto d = current_time_ms - s_last_cycle_ms[i];

        if (d < cycle_delay_ms(cycle)) {
            continue;
        }

        s_last_cycle_ms[i] = current_time_ms;

        states::cycle_graphics(cycle);

        ++s_cycle_nr[i];

        did_step = true;
    }

    return did_step;
}

int nr(const GraphicsCycle cycle)
{
    if (cycle == GraphicsCycle::END) {
        ASSERT(false);

        return 0;
    }

    return s_cycle_nr[(size_t)cycle];
}

}  // namespace graphics_cycle
