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
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "interact.h"
#include "window.h"
#include "command_tree.h"
#include "error.h"
#include "autocomplete.h"
#include "help.h"

static void reset_history_position(CommandHistory *history) {
    free(history->draft);
    history->draft = NULL;
    history->position = history->count;
}

void free_command_history(CommandHistory *history) {
    for (size_t i = 0; i < history->count; ++i) free(history->entries[i]);
    history->count = 0;
    reset_history_position(history);
}

static void remember_command(CommandHistory *history, const char *command) {
    if (command[strspn(command, " \t\r\n\v\f")] == '\0' ||
        (history->count != 0 && strcmp(history->entries[history->count - 1], command) == 0))
        return;
    char *entry = strdup(command);
    if (entry == NULL) return;
    if (history->count == COMMAND_HISTORY_LIMIT) {
        free(history->entries[0]);
        --history->count;
        memmove(history->entries, history->entries + 1,
                history->count * sizeof(*history->entries));
    }
    history->entries[history->count++] = entry;
}

static void browse_history(ApplicationData *app, bool older) {
    CommandHistory *history = &app->history;
    if (older ? history->position == 0 : history->position == history->count) return;
    size_t position = older ? history->position - 1 : history->position + 1;
    if (position == history->count) {
        free(app->command);
        app->command = history->draft;
        history->draft = NULL;
    } else {
        char *entry = strdup(history->entries[position]);
        if (entry == NULL) return;
        if (history->position == history->count) history->draft = app->command;
        else free(app->command);
        app->command = entry;
    }
    history->position = position;
}

bool parse_input(ApplicationData *app_data, int ch) {
    // Terminal resized: nothing to do, the caller re-renders with the new size
    if (ch == KEY_RESIZE) return true;

    if (app_data->comparison.active) {
        InstructionComparison *view = &app_data->comparison;
        switch (ch) {
            case 27: // Escape
                view->active = false;
                erase();
                for (uint64_t i = 0; i < app_data->windows_qtty; ++i)
                    if (app_data->windows[i]->win != NULL) touchwin(app_data->windows[i]->win);
                break;
            case 'j':
            case KEY_DOWN:
                if (view->offset < view->max_offset) ++view->offset;
                break;
            case 'k':
            case KEY_UP:
                if (view->offset > 0) --view->offset;
                break;
            default:
                break;
        }
        return true;
    }

    if (app_data->active_ids != NULL) {
        active_at_input(app_data, ch);
        return true;
    }

    if (app_data->showing_recent) {
        recent_trace_input(app_data, ch);
        return true;
    }

    if (app_data->mode == SOURCES) {
        WindowData *window = app_data->windows[app_data->window_focused];
        uint64_t selected = app_data->source_selected;
        switch (ch) {
            case 27: // Escape
                app_data->mode = NORMAL;
                werase(stdscr);
                break;
            case KEY_UP:
                if (selected > 0) --app_data->source_selected;
                break;
            case KEY_DOWN:
                if (selected < window->lane_sources_amount) ++app_data->source_selected;
                break;
            case ' ':
                if (selected > 0) {
                    TraceSource *source = &window->lane_sources[selected-1];
                    source->hidden = !source->hidden;
                }
                break;
        }
        return true;
    }

    if (app_data->mode == DETAILS) {
        size_t page = getmaxy(stdscr) > 2 ? getmaxy(stdscr) - 2 : 1;
        size_t offset = app_data->details_offset;
        switch (ch) {
            case 27: // Escape
                app_data->mode = NORMAL;
                erase();
                break;
            case KEY_DOWN:
            case 'j':
                if (offset < app_data->details_max_offset) ++offset;
                break;
            case KEY_UP:
            case 'k':
                if (offset != 0) --offset;
                break;
            case KEY_NPAGE:
                if (page > app_data->details_max_offset - offset)
                    offset = app_data->details_max_offset;
                else
                    offset += page;
                break;
            case KEY_PPAGE:
                offset = page > offset ? 0 : offset - page;
                break;
        }
        app_data->details_offset = offset;
        return true;
    }

    if (app_data->mode == NORMAL) {
        switch (ch) {
            case 'h':
            case KEY_LEFT:
            case 'l':
            case KEY_RIGHT:
            case 'H':
            case 'L': {
                bool forward = ch == 'l' || ch == KEY_RIGHT || ch == 'L';
                bool page = ch == 'H' || ch == 'L';
                for (uint64_t i = 0; i < app_data->windows_qtty; ++i) {
                    if (!app_data->windows_synced && i != app_data->window_focused) continue;
                    WindowData *win = app_data->windows[i];
                    uint64_t unit = page ? visible_cycle_columns(win, &app_data->config) : 1;
                    if (unit == 0) continue;
                    unalign_window(win);
                    uint64_t count = app_data->number == 0 ? 1 : app_data->number;
                    uint64_t limit = forward ? UINT64_MAX-win->first_cycle : win->first_cycle;
                    uint64_t shift = count > limit/unit ? limit : count*unit;
                    win->first_cycle = forward ? win->first_cycle+shift : win->first_cycle-shift;
                    win->cycle_pinned = true;
                }
                break;
            }
            case '\n':
            case KEY_ENTER:
                app_data->error = open_instruction_details(app_data);
                break;
            case 27:
                if (app_data->windows_qtty != 0)
                    clear_instruction_filter(app_data->windows[app_data->window_focused]);
                break;
            case 'j':
            case KEY_DOWN:
            case 'k':
            case KEY_UP:
                for (uint64_t i = 0; i < app_data->windows_qtty; ++i) {
                    if (!app_data->windows_synced && i != app_data->window_focused) continue;
                    WindowData *win = app_data->windows[i];
                    win->cycle_pinned = false;
                    bool forward = ch == 'j' || ch == KEY_DOWN;
                    uint64_t count = app_data->number == 0 ? 1 : app_data->number;
                    win->first_subrow = 0;
                    if (!app_data->config.show_empty_rows || win->filtered_ids != NULL)
                        move_visible_instruction(win, forward, count);
                    else if (forward)
                        win->first_instruction += count > UINT64_MAX-win->first_instruction ?
                            UINT64_MAX-win->first_instruction : count;
                    else
                        win->first_instruction = count > win->first_instruction ?
                            0 : win->first_instruction-count;
                }
                break;
            case 'J':
            case 'K':
            case KEY_NPAGE:
            case KEY_PPAGE:
                for (uint64_t i = 0; i < app_data->windows_qtty; ++i) {
                    if (!app_data->windows_synced && i != app_data->window_focused) continue;
                    WindowData *win = app_data->windows[i];
                    win->cycle_pinned = false;
                    uint64_t count = app_data->number == 0 ? 1 : app_data->number;
                    if (ch == KEY_NPAGE || ch == KEY_PPAGE) {
                        uint64_t height = win->height;
                        if (height == 0)
                            height = app_data->windows[app_data->window_focused]->height;
                        count = height > 3 ? height-3 : 1;
                    }
                    scroll_instruction_rows(win, ch == 'J' || ch == KEY_NPAGE,
                        count, app_data->config.show_empty_rows);
                }
                break;
            case ':':
                app_data->mode = COMMAND;

                if (app_data->command != NULL) {
                    free(app_data->command);
                }

                app_data->command = malloc(1);
                app_data->command[0] = '\0';
                break;
            case 'n':
                if (app_data->command != NULL) {
                    free(app_data->command);
                }
                app_data->command = malloc(5*sizeof(char));
                strcpy(app_data->command, "next");
                app_data->error = run_command(app_data);
                break;
            case 'N':
                if (app_data->command != NULL) {
                    free(app_data->command);
                }
                app_data->command = malloc(5*sizeof(char));
                strcpy(app_data->command, "prev");
                app_data->error = run_command(app_data);
                break;

            default:
                break;
        }

        switch (ch) {
            case '0':
            case '1':
            case '2':
            case '3':
            case '4':
            case '5':
            case '6':
            case '7':
            case '8':
            case '9':
                if (app_data->number > (UINT64_MAX - (uint64_t)(ch - '0')) / 10)
                    app_data->number = UINT64_MAX;
                else
                    app_data->number = app_data->number * 10 + ch - '0';
                break;

            default:
                app_data->number = 0;
                break;
        }
    }
    else if (app_data->mode == COMMAND) {
        int len;
        switch (ch) {
            case 27: // Escape
                reset_history_position(&app_data->history);
                app_data->mode = NORMAL;
                break;
            case '\n': // Enter
            case KEY_ENTER:
                remember_command(&app_data->history, app_data->command);
                reset_history_position(&app_data->history);
                app_data->error = run_command(app_data);
                if (app_data->mode == COMMAND) app_data->mode = NORMAL;
                break;
            case KEY_UP:
            case KEY_DOWN:
                browse_history(app_data, ch == KEY_UP);
                break;
            case KEY_BACKSPACE: // Backspace
            case 127:
            case '\b':
                if (strlen(app_data->command) > 0) {
                    int len = strlen(app_data->command);

                    app_data->command = realloc(app_data->command, sizeof(char) * len);
                    app_data->command[len - 1] = '\0';
                }
                break;
            case '\t': // Tab - accept autocomplete if available
                if (accept_autocomplete_suggestion(app_data)) {
                    /* suggestion accepted, do nothing else */
                }
                break;
            default:
                if (ch < 0 || ch > 255 || !isprint((unsigned char)ch)) break;
                len = strlen(app_data->command);

                app_data->command = realloc(app_data->command, sizeof(char) * (len + 2));
                app_data->command[len + 1] = '\0';
                app_data->command[len] = ch;
                break;
        }
    }
    else if (app_data->mode == HELP) {
        handle_help_input(app_data, ch);
    }

    return true;
}
