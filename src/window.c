/*
 * This file is par of Izumi.
 *
 * Izumi is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software
 * Foundation, either version 3 of the License, or (at your option) any later
 * version.
 *
 * Izumi is distributed in the hope that it will be useful, but WITHOUT ANY
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
 * FOR A PARTICULAR PURPOSE. See the GNU General Public License for more
 * details.
 *
 * You should have received a copy of the GNU General Public License along with
 * Izumi. If not, see <https://www.gnu.org/licenses/>.
 */

#include <complex.h>
#include "system_curses.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <unistd.h>
#include <stdint.h>
#include <time.h>

#include "window.h"
#include "config.h"
#include "interact.h"
#include "configure.h"
#include "error.h"
#include "autocomplete.h"
#include "i18n.h"

void get_window_data(WindowData *win_data, ApplicationData *app_data) {
    uint64_t screen_height = getmaxy(stdscr);
    win_data->width = getmaxx(stdscr);
    win_data->height = app_data->windows_qtty ?
        (screen_height > 1 ? screen_height-1 : 1)/app_data->windows_qtty : 1;
    if (win_data->height == 0) win_data->height = 1;

    win_data->x = 0;
    win_data->y = win_data->height * win_data->index;
    if (win_data->y >= screen_height) win_data->y = screen_height - 1;
}

uint64_t visible_cycle_columns(const WindowData *win_data, const Configuration *config) {
    if (win_data->width <= 2 || config->bar_offset >= win_data->width-2 ||
        config->stage_width == 0 || config->stage_width == UINT64_MAX) return 0;
    return 1 + (win_data->width-3-config->bar_offset)/(config->stage_width+1);
}

