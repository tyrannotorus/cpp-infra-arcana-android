// =============================================================================
// Copyright Martin Törnqvist
//
// SPDX-License-Identifier: AGPL-3.0-or-later
// =============================================================================

#include "io.hpp"

#include <algorithm>
#include <cstdint>

#include "SDL.h"
#include "SDL_video.h"
#include "config.hpp"
#include "coords.hpp"
#include "debug.hpp"
#include "io_internal.hpp"
#include "version.hpp"

// -----------------------------------------------------------------------------
// Private
// -----------------------------------------------------------------------------
static P get_sdl_window_px_dims()
{
    P px_dims;

    SDL_GetWindowSize(io::g_sdl_window, &px_dims.x, &px_dims.y);

    return px_dims;
}

static std::string make_window_title()
{
    std::string title = "Infra Arcana ";

    title += version_info::g_version_str;

    const auto git_sha1_result = version_info::read_git_sha1_str_from_file();

    if (git_sha1_result) {
        title += " (" + git_sha1_result.value() + ")";
    }

    return title;
}

static uint32_t get_sdl_window_flags(const IsFullscreen is_fullscreen)
{
    if (is_fullscreen == IsFullscreen::no) {
        return SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE;
    }
    else {
        return SDL_WINDOW_FULLSCREEN_DESKTOP;
    }
}

static SDL_Window* create_sdl_window(
    const P& px_dims,
    const IsFullscreen is_fullscreen)
{
    TRACE_FUNC_BEGIN;

    TRACE << "Attempting to create window with size: "
          << px_dims.x << ", " << px_dims.y << "\n";

    SDL_Window* window = nullptr;

    const auto title = make_window_title();

    const auto sdl_window_flags = get_sdl_window_flags(is_fullscreen);

    window =
        SDL_CreateWindow(
            title.c_str(),
            SDL_WINDOWPOS_CENTERED,
            SDL_WINDOWPOS_CENTERED,
            px_dims.x,
            px_dims.y,
            sdl_window_flags);

    if (!window) {
        TRACE << "Failed to create window: "
              << "\n"
              << SDL_GetError()
              << "\n";
    }

    TRACE_FUNC_END;

    return window;
}

static P calc_offsets_to_center_rectangle(
    const P& outer_dims,
    const P& inner_dims)
{
    const auto extra_space = outer_dims - inner_dims;

    const auto offsets = extra_space.scaled_down(2);

    return offsets;
}

static P calc_rendering_offsets(
    const P& window_px_dims,
    const P& rendering_area_px_dims)
{
    const auto offsets =
        calc_offsets_to_center_rectangle(
            window_px_dims,
            rendering_area_px_dims);

    return offsets;
}

static void update_rendering_offsets()
{
    // NOTE: The window may be scaled up, but the screen panel is never
    // scaled up. Therefore we scale down the window size to compare it with
    // the screen panel, and then scale up the offsets again afterwards.

    const auto window_px_dims = get_sdl_window_px_dims();

    const int scale_factor = config::video_scale_factor();

    const auto window_logical_px_dims = window_px_dims.scaled_down(scale_factor);

    const auto screen_panel_logical_px_dims = coords::panel_px_dims(Panel::screen);

    const auto rendering_px_offset =
        calc_rendering_offsets(
            window_logical_px_dims,
            screen_panel_logical_px_dims);

    io::g_rendering_px_offset = rendering_px_offset.scaled_up(scale_factor);
}

static SDL_Window* init_window_fullscreen()
{
    TRACE << "Initializing with fullscreen" << "\n";

    // NOTE: The window covers the whole display in desktop fullscreen mode, regardless of the
    // size requested here.
    return create_sdl_window(io::get_native_resolution(), IsFullscreen::yes);
}

static SDL_Window* init_window_windowed()
{
    TRACE << "Initializing with windowed mode" << "\n";

    const auto window_size =
        P(
            config::window_px_w(),
            config::window_px_h());

    return create_sdl_window(window_size, IsFullscreen::no);
}

// If the decoration sizes cannot be read on this platform, they are set to zero.
static void read_window_borders(
    SDL_Window* const window,
    int& top,
    int& left,
    int& bottom,
    int& right)
{
    // On X11, the window manager reports the decoration sizes some time after the window is
    // shown, so we may need to wait for them. If there are no decorations at all, we simply
    // give up waiting after a while.
    const Uint32 max_wait_ms = 250;

    const Uint32 t_stop_waiting = SDL_GetTicks() + max_wait_ms;

    while (true) {
        if (SDL_GetWindowBordersSize(window, &top, &left, &bottom, &right) != 0) {
            top = 0;
            left = 0;
            bottom = 0;
            right = 0;

            return;
        }

        const bool has_borders = (top != 0) || (left != 0) || (bottom != 0) || (right != 0);

        if (has_borders || SDL_TICKS_PASSED(SDL_GetTicks(), t_stop_waiting)) {
            return;
        }

        SDL_PumpEvents();

        SDL_Delay(10);
    }
}

// The window is initially positioned relative to the whole display, which does not take panels,
// taskbars etc into account, nor the window decorations. A window as large as the usable area
// would then be pushed partially off-screen (e.g. by a panel at the top of the screen). To avoid
// this, the window (including decorations) is shrunk to fit in the usable area if necessary, and
// centered within it.
static void fit_window_in_usable_area(SDL_Window* const window)
{
    int display_idx = SDL_GetWindowDisplayIndex(window);

    if (display_idx < 0) {
        display_idx = 0;
    }

    SDL_Rect usable_area;

    if (SDL_GetDisplayUsableBounds(display_idx, &usable_area) != 0) {
        TRACE << "Failed to read usable display area: " << SDL_GetError() << "\n";

        return;
    }

    int border_top = 0;
    int border_left = 0;
    int border_bottom = 0;
    int border_right = 0;

    read_window_borders(window, border_top, border_left, border_bottom, border_right);

    const int max_w = std::max(1, usable_area.w - border_left - border_right);
    const int max_h = std::max(1, usable_area.h - border_top - border_bottom);

    P size;

    SDL_GetWindowSize(window, &size.x, &size.y);

    if ((size.x > max_w) || (size.y > max_h)) {
        size.x = std::min(size.x, max_w);
        size.y = std::min(size.y, max_h);

        TRACE << "Shrinking window to fit in usable display area: "
              << size.x << "x" << size.y
              << "\n";

        SDL_SetWindowSize(window, size.x, size.y);

        // The window manager may not allow the exact requested size.
        SDL_GetWindowSize(window, &size.x, &size.y);
    }

    // NOTE: The window position refers to the window contents, excluding decorations.
    const int x = usable_area.x + border_left + ((max_w - size.x) / 2);
    const int y = usable_area.y + border_top + ((max_h - size.y) / 2);

    TRACE << "Usable area: "
          << usable_area.x << ", " << usable_area.y << ", "
          << usable_area.w << "x" << usable_area.h
          << ", borders (top, left, bottom, right): "
          << border_top << ", " << border_left << ", "
          << border_bottom << ", " << border_right
          << ", placing window at: " << x << ", " << y
          << "\n";

    SDL_SetWindowPosition(window, x, y);
}

// -----------------------------------------------------------------------------
// io
// -----------------------------------------------------------------------------
namespace io
{
SDL_Window* g_sdl_window = nullptr;
SDL_Renderer* g_sdl_renderer = nullptr;

void init_window()
{
    if (g_sdl_window) {
        SDL_DestroyWindow(g_sdl_window);

        g_sdl_window = nullptr;
    }

    const P native_resolution = get_native_resolution();

    TRACE
        << "Native resolution: "
        << native_resolution.x << "x"
        << native_resolution.y
        << "\n";

    if (config::is_fullscreen()) {
        g_sdl_window = init_window_fullscreen();

        if (!g_sdl_window) {
            // Fullscreen failed, do windowed mode instead.
            config::set_fullscreen(false);
        }
    }

    // NOTE: Fullscreen may have been disabled while attempting to set up a
    // fullscreen window (see above), so we check again here if fullscreen
    // is enabled.
    if (!config::is_fullscreen()) {
        g_sdl_window = init_window_windowed();
    }

    if (!g_sdl_window) {
        TRACE_ERROR_RELEASE
            << "Failed to set up window"
            << "\n"
            << SDL_GetError()
            << "\n";

        PANIC;
    }
}

void init_window_layout()
{
    if (!config::is_fullscreen()) {
        fit_window_in_usable_area(g_sdl_window);
    }

    const auto window_px_dims = get_sdl_window_px_dims();

    if (!config::is_fullscreen()) {
        config::set_window_px_w(window_px_dims.x);
        config::set_window_px_h(window_px_dims.y);
    }

    const auto window_logical_px_dims =
        window_px_dims.scaled_down(
            config::video_scale_factor());

    TRACE << "Window size: "
          << window_px_dims.x << "x"
          << window_px_dims.y
          << ", logical size: "
          << window_logical_px_dims.x << "x"
          << window_logical_px_dims.y
          << "\n";

    panels::init(coords::px_to_gui(window_logical_px_dims));

    update_rendering_offsets();
}

void try_set_window_gui_cells(P new_gui_dims)
{
    const auto new_logical_px_size = coords::gui_to_px(new_gui_dims);

    const auto new_px_size =
        new_logical_px_size.scaled_up(
            config::video_scale_factor());

    SDL_SetWindowSize(g_sdl_window, new_px_size.x, new_px_size.y);
}

void on_window_resized()
{
    const auto new_px_dims = get_sdl_window_px_dims();

    const auto new_logical_px_dims =
        new_px_dims.scaled_down(
            config::video_scale_factor());

    TRACE << "New window size: "
          << new_px_dims.x << "x"
          << new_px_dims.y
          << "\n";

    TRACE << "New logical window size: "
          << new_logical_px_dims.x << "x"
          << new_logical_px_dims.y
          << "\n";

    config::set_window_px_w(new_px_dims.x);
    config::set_window_px_h(new_px_dims.y);

    panels::init(coords::px_to_gui(new_logical_px_dims));

    update_rendering_offsets();

    states::on_window_resized();
}

bool is_window_maximized()
{
    // TODO: This does not seem to work very well:
    // * The flag is sometimes not set when maximizing the window
    // * The flag sometimes gets "stuck" after the window is restored from
    //   being maximized. The flag is only cleared again after tabbing to
    //   another window and back again, or after minimizing and restoring
    //   the window
    //
    // Is this an SDL bug?
    //
    return SDL_GetWindowFlags(g_sdl_window) & SDL_WINDOW_MAXIMIZED;
}

P sdl_window_gui_dims()
{
    const auto px_dims = get_sdl_window_px_dims();

    const auto logical_px_dims =
        px_dims.scaled_down(
            config::video_scale_factor());

    return coords::px_to_gui(logical_px_dims);
}

#ifndef NDEBUG
bool g_allow_render = false;
#endif  // NDEBUG

void update_screen()
{
#ifndef NDEBUG
    const bool is_game_state =
        !states::is_empty() &&
        (states::current_state()->id() == StateId::game);

    if (is_game_state) {
        ASSERT(g_allow_render);
    }
#endif  // NDEBUG

    SDL_RenderPresent(g_sdl_renderer);

#ifndef NDEBUG
    if (is_game_state) {
        g_allow_render = false;
    }
#endif  // NDEBUG
}

void clear_screen()
{
#ifndef NDEBUG
    const bool is_game_state =
        !states::is_empty() &&
        (states::current_state()->id() == StateId::game);

    if (is_game_state) {
        // Do not allow rendering after screen is cleared, we do not want to just show a
        // black screen. The map should always be shown.
        g_allow_render = false;
    }
#endif  // NDEBUG

    SDL_SetRenderDrawColor(g_sdl_renderer, 0U, 0U, 0U, 0xFFU);

    SDL_RenderClear(g_sdl_renderer);
}

P get_native_resolution()
{
    SDL_Rect bounds;
    const auto result = SDL_GetDisplayBounds(0, &bounds);

    if (result != 0) {
        TRACE_ERROR_RELEASE
            << "Failed to read native resolution"
            << "\n"
            << SDL_GetError()
            << "\n";

        PANIC;
    }

    return {bounds.w, bounds.h};
}

P get_usable_resolution()
{
    SDL_Rect bounds;
    const auto result = SDL_GetDisplayUsableBounds(0, &bounds);

    if (result != 0) {
        TRACE_ERROR_RELEASE
            << "Failed to read usable resolution"
            << "\n"
            << SDL_GetError()
            << "\n";

        PANIC;
    }

    return {bounds.w, bounds.h};
}

}  // namespace io
