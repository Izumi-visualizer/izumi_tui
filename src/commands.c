/*
 * This file is part of Izumi.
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

#include "system_curses.h"
#define _GNU_SOURCE

#include <linux/limits.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include <izumi/finder.h>

#include "files.h"
#include "window.h"
#include "utils.h"
#include "autocomplete.h"
#include <dirent.h>
#include <pwd.h>
#include <ctype.h>
#include <sys/stat.h>
#include "command_tree.h"

// COMMANDS and PANEL_COMMANDS are defined in include/commands.h; declare
// them here as extern to avoid duplicate-definition issues.
extern const Command COMMANDS[];
extern const Command PANEL_COMMANDS[];

ErrorKind newpanel_cb(ApplicationData *app_data) {
    return new_window(app_data) ? NO_ERROR : ERROR_ON_EXE;
}

ErrorKind closepanel_cb(ApplicationData *app_data, const int argc, const char * argv[]) {
    uint64_t panel_id;
    if (argc > 1) return ERROR_WRONG_AMOUNT_ARGS;
    if (app_data->windows == NULL) return ERROR_NO_WINDOW;

    if (argc == 1) {
        if (!parse_u64(argv[0], &panel_id)) return ERROR_WRONG_ARGS;
    }
    else {
        panel_id = app_data->window_focused;
    }

    if (panel_id >= app_data->windows_qtty) return ERROR_IDX_BIGGER;
    close_panel(app_data, panel_id);

    return NO_ERROR;
}

ErrorKind closeallpanels_cb(ApplicationData *app_data) {
    close_all_panels(app_data);

    return NO_ERROR;
}

ErrorKind open_cb(ApplicationData *app_data, const char * argv[]) {
    const char *file_name = argv[0];

    if (app_data->windows == NULL && !new_window(app_data)) return ERROR_ON_EXE;

    char *expanded = expand_path(file_name);
    if (expanded == NULL) return ERROR_FILE_NOT_EXISTS;
    char *path = realpath(expanded, NULL);
    FileData file_data = check_file(path);

    if (!file_data.exists) { free(expanded); free(path); return ERROR_FILE_NOT_EXISTS; }

    if (!file_data.is_file) { free(expanded); free(path); return ERROR_NOT_A_FILE; }
    WindowData *window = app_data->windows[app_data->window_focused];
    char *filename = read_file(path, window->tables_array);
    free(path);
    if (filename == NULL) { free(expanded); return ERROR_TRACE_READ; }
    free(filename);

    // Keep the name the user typed even when a symlink or tilde was resolved.
    free(window->filename);
    window->filename = file_basename(file_name);
    window->cycle_pinned = false;
