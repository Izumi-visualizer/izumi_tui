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

#ifndef _XOPEN_SOURCE
#define _XOPEN_SOURCE 700
#endif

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
#include "help.h"

void get_window_data(WindowData *win_data, ApplicationData *app_data) {
    uint64_t rows = getmaxy(stdscr) - 1; // Reserve the status line.
    uint64_t panels = app_data->windows_qtty;
    uint64_t index = win_data->index;
    win_data->width = getmaxx(stdscr);
    win_data->x = 0;
    win_data->y = 0;
    if (panels <= 1 || app_data->panel_maximized || panels > rows) {
        win_data->height = index == app_data->window_focused ? rows : 0;
        return;
    }

    uint64_t split_rows = rows;
    uint64_t split_panels = panels;
    uint64_t inserted_rows = 0;
    const WindowData *sized = app_data->sized_panel;
    if (sized != NULL) {
        // Leave two borders and two instruction rows per panel when possible.
        uint64_t minimum = rows / panels;
        if (minimum > 4) minimum = 4;
        uint64_t height = rows * app_data->panel_percent / 100;
        uint64_t maximum = rows - (panels - 1) * minimum;
        if (height < minimum) height = minimum;
        if (height > maximum) height = maximum;
        split_rows -= height;
        --split_panels;
        if (win_data == sized) {
            win_data->y = split_rows * index / split_panels;
            win_data->height = height;
            return;
        }
        if (index > sized->index) {
            --index;
            inserted_rows = height;
        }
    }

    // Cumulative boundaries distribute rounding without leaving blank rows.
    uint64_t start = split_rows * index / split_panels;
    win_data->y = start + inserted_rows;
    win_data->height = split_rows * (index + 1) / split_panels - start;
}

uint64_t visible_cycle_columns(const WindowData *win_data, const Configuration *config) {
    if (win_data->width <= 2 || config->bar_offset >= win_data->width-2 ||
        config->stage_width == 0 || config->stage_width == UINT64_MAX) return 0;
    return 1 + (win_data->width-3-config->bar_offset)/(config->stage_width+1);
}

bool new_window(ApplicationData *app_data) {
    WindowData *win = malloc(sizeof(*win));
    if (win == NULL) return false;
    *win = (WindowData){.index = app_data->windows_qtty,
                        .last_search.data_kind = PC};
    win->tables_array = calloc(1, sizeof(*win->tables_array));
    if (win->tables_array == NULL) {
        free(win);
        return false;
    }

    size_t focused = app_data->window_focused;
    app_data->window_focused = app_data->windows_qtty++;
    get_window_data(win, app_data);
    --app_data->windows_qtty;
    app_data->window_focused = focused;
    win->win = newwin(win->height ? win->height : 1, win->width, win->y, win->x);
    WindowData **windows = win->win == NULL ? NULL :
        realloc(app_data->windows, (app_data->windows_qtty + 1) * sizeof(*windows));
    if (windows == NULL) {
        close_window(win);
        return false;
    }
    app_data->windows = windows;
    app_data->window_focused = app_data->windows_qtty++;
    windows[app_data->window_focused] = win;
    return true;
    get_window_data(win_data, app_data);

    win_data->win = newwin(win_data->height, win_data->width, win_data->y, win_data->x);

    win_data->filename = NULL;
    win_data->first_instruction = 0;
    win_data->first_subrow = 0;
    win_data->first_cycle = 0;
    win_data->reveal_jump_row = false;

    win_data->tables_array = malloc(sizeof(InstructionTableArray));
    win_data->tables_array->qtty_tables = 0;
    win_data->tables_array->avail_tables = 0;
    win_data->tables_array->tables = NULL;

    win_data->last_search.pattern = NULL;
    win_data->last_search.data_kind = PC;

    win_data->timelines_amount = 0;
    win_data->timelines = NULL;

    win_data->lane_sources_amount = 0;
    win_data->lane_sources = NULL;

    app_data->window_focused = app_data->windows_qtty - 1;
}

void close_window(WindowData *win_data) {
    unalign_window(win_data);
    if (win_data->tables_array != NULL) {
        free_InstructionTableArray(win_data->tables_array);
        free(win_data->tables_array);
        win_data->tables_array = NULL;
    }

    if (win_data->win != NULL) {
        delwin(win_data->win);
        win_data->win = NULL;
    }

    if (win_data->filename != NULL) {
        free(win_data->filename);
        win_data->filename = NULL;
    }

    if (win_data->last_search.pattern != NULL) {
        free(win_data->last_search.pattern);
        win_data->last_search.pattern = NULL;
    }

    clear_lane_sources(win_data);
    clear_instruction_filter(win_data);
    free(win_data->trace_watch.path);
    for (size_t i = 0; i < win_data->marker_count; ++i)
        free(win_data->markers[i].name);
    free(win_data->markers);

    free(win_data);
    win_data = NULL;
}

void close_application(ApplicationData *app_data) {
    free_recent_traces(app_data);
    free(app_data->active_ids);
    close_all_panels(app_data);
    free(app_data->command);
    free_command_history(&app_data->history);

    endwin();
    exit(0);
}

void close_all_panels(ApplicationData *app_data) {
    // Closed panels may still occupy lines the background has not modified.
    if (app_data->windows_qtty != 0 && stdscr != NULL) touchwin(stdscr);
    if (app_data->mode == SOURCES) app_data->mode = NORMAL;
    app_data->comparison.active = false;
    for (uint64_t i = 0; i < app_data->windows_qtty; i++) {
        if (app_data->windows[i] != NULL) {
            close_window(app_data->windows[i]);
        }
    }

    app_data->windows_qtty = 0;
    app_data->window_focused = 0;
    app_data->panel_maximized = false;
    app_data->sized_panel = NULL;
    free(app_data->windows);
    app_data->windows = NULL;
}

void close_panel(ApplicationData *app_data, uint64_t panel_id) {
    if (app_data->windows == NULL) return;

        if (panel_id >= app_data->windows_qtty) return;

        if (app_data->sized_panel == app_data->windows[panel_id])
            app_data->sized_panel = NULL;
        if (app_data->mode == SOURCES) app_data->mode = NORMAL;
        app_data->comparison.active = false;
        close_window(app_data->windows[panel_id]);

        app_data->windows_qtty--;
        if (app_data->windows_qtty < 2) {
            app_data->panel_maximized = false;
            app_data->sized_panel = NULL;
        }

        for (uint64_t i = panel_id; i < app_data->windows_qtty; ++i) {
            app_data->windows[i] = app_data->windows[i+1];
            app_data->windows[i]->index--;
        }

        app_data->windows = realloc(app_data->windows, app_data->windows_qtty * sizeof(WindowData *));

        if (app_data->window_focused > panel_id) {
            app_data->window_focused--;
        }
        if (app_data->windows_qtty == 0) {
            free(app_data->windows);
            app_data->windows = NULL;
            app_data->window_focused = 0;
        } else if (app_data->window_focused >= app_data->windows_qtty) {
            app_data->window_focused = app_data->windows_qtty - 1;
        }
}

void init_application(ApplicationData *app_data) {
    app_data->copy_notice = NULL;
    app_data->recent_count = 0;
    app_data->showing_recent = false;
    app_data->persist_recent = true;
    load_recent_traces(app_data);
    app_data->active_ids = NULL;
    initscr();
    cbreak();
    noecho();
    refresh();
    keypad(stdscr, TRUE);
    curs_set(0);
    start_color();

    set_color(app_data, COLOR_COMMANDS, COLOR_WHITE, COLOR_BLACK, false);
    set_color(app_data, COLOR_BOX, COLOR_WHITE, COLOR_BLACK, false);
    set_color(app_data, COLOR_TEXT, COLOR_WHITE, COLOR_BLACK, false);
    set_color(app_data, COLOR_TEXT_BOLD, COLOR_WHITE, COLOR_BLACK, true);
    set_color(app_data, COLOR_STATUS, COLOR_BLACK, COLOR_BLUE, true);
    set_color(app_data, COLOR_STAGES + 0, COLOR_BLACK, COLOR_BLUE, true);
    set_color(app_data, COLOR_STAGES + 1, COLOR_BLACK, COLOR_RED, true);
    set_color(app_data, COLOR_STAGES + 2, COLOR_BLACK, COLOR_GREEN, true);
    set_color(app_data, COLOR_STAGES + 3, COLOR_BLACK, COLOR_YELLOW, true);
    set_color(app_data, COLOR_STAGES + 4, COLOR_BLACK, COLOR_MAGENTA, true);
    set_color(app_data, COLOR_STAGES + 5, COLOR_BLACK, COLOR_CYAN, true);
    set_color(app_data, COLOR_ERROR_TEXT, COLOR_RED, COLOR_BLACK, true);
    set_color(app_data, COLOR_TIMELINE, COLOR_BLACK, COLOR_YELLOW, false);

    apply_colors(app_data);

    app_data->windows = NULL;
    app_data->windows_qtty = 0;
    app_data->window_focused = 0;
    app_data->panel_maximized = false;
    app_data->sized_panel = NULL;

    app_data->mode = NORMAL;
    app_data->command = NULL;
    app_data->history = (CommandHistory){0};
    app_data->number = 0;
    app_data->windows_synced = false;

    app_data->config.bar_offset = 32;
    app_data->config.stage_width = 3;
    app_data->config.show_empty_rows = true;
    app_data->config.watch_files = false;

    app_data->quit_requested = false;

    app_data->show_marker_delta = false;
    app_data->show_clip_exported = false;
    app_data->error = NO_ERROR;
    app_data->status_notice = NULL;
    app_data->comparison = (InstructionComparison){0};

    execute_config_commands(app_data, read_config_file(get_config_path()));
}

static WindowData *pending_reload(ApplicationData *app_data) {
    if (!app_data->config.watch_files || app_data->mode != NORMAL) return NULL;
    for (uint64_t i = 0; i < app_data->windows_qtty; ++i)
        if (app_data->windows[i]->reload_pending) return app_data->windows[i];
    return NULL;
}

static bool detect_trace_changes(ApplicationData *app_data) {
    bool changed = false;
    for (uint64_t i = 0; i < app_data->windows_qtty; ++i) {
        WindowData *win = app_data->windows[i];
        bool pending = trace_changed(&win->trace_watch);
        for (size_t j = 0; j < win->lane_sources_amount; ++j)
            if (trace_changed(&win->attached_watches[j])) pending = true;
        if (pending) win->reload_pending = true;
        changed |= pending;
    }
    return changed;
}

void main_loop(ApplicationData *app_data) {
    uint64_t next_check = 0;
    render(app_data);
    while (!app_data->quit_requested) {
        timeout(app_data->config.watch_files ? 500 : -1);
        int key = getch();
        WindowData *win = pending_reload(app_data);
        bool redraw = key != ERR;

        if (win != NULL && key != ERR && key != KEY_RESIZE) {
            if (key == 'y' || key == 'Y') {
                if (!reload_trace(&win->trace_watch, win->attached_watches,
                                  win->lane_sources_amount, win->tables_array))
                    app_data->error = ERROR_RELOAD_TRACE;
                win->reload_pending = false;
            } else if (key == 'n' || key == 'N' || key == 27 || key == '\n' || key == KEY_ENTER) {
                win->reload_pending = false;
            } else {
                redraw = false;
            }
        } else if (key != ERR) {
            parse_input(app_data, key);
        }
        if (app_data->config.watch_files && !app_data->quit_requested) {
            struct timespec now = {0};
            clock_gettime(CLOCK_MONOTONIC, &now);
            uint64_t ms = (uint64_t)now.tv_sec * 1000 + now.tv_nsec / 1000000;
            if (ms >= next_check || key == ERR) {
                next_check = ms + 500;
                if (detect_trace_changes(app_data) && win == NULL && pending_reload(app_data) != NULL)
                    redraw = true;
            }
        }
        if (redraw) render(app_data);
    }
}

void clear_lane_sources(WindowData *win_data) {
    for (uint64_t i = 0; i < win_data->lane_sources_amount; ++i) {
        free(win_data->lane_sources[i].name);
        if (win_data->attached_watches != NULL) free(win_data->attached_watches[i].path);
    }
    free(win_data->attached_watches);
    win_data->attached_watches = NULL;
    free(win_data->lane_sources);
    win_data->lane_sources = NULL;
    win_data->lane_sources_amount = 0;
}

typedef struct {
    uint32_t source;
    uint64_t lane;
} LaneId;

static int compare_lane(const void *a, const void *b) {
    const LaneId *x = a, *y = b;
    if (x->source != y->source) return x->source < y->source ? -1 : 1;
    return (x->lane > y->lane) - (x->lane < y->lane);
}

// Only lane/source pairs which have stage records occupy space. Values need
// not be consecutive or start at zero; sort them, never allocate by max ID.
static bool source_visible(const WindowData *window, uint32_t source) {
    return source == 0 || source > window->lane_sources_amount ||
           !window->lane_sources[source-1].hidden;
}

static uint64_t instruction_lanes(const WindowData *window, Instruction *inst, LaneId **lanes) {
    *lanes = NULL;
    if (inst == NULL || !inst->valid || inst->stages == NULL || inst->qtty_stages == 0)
        return 0;
    *lanes = malloc(inst->qtty_stages * sizeof(LaneId));
    uint64_t stages = 0;
    for (uint64_t i = 0; i < inst->qtty_stages; ++i)
        if (source_visible(window, inst->stages[i].source) &&
            (inst->stages[i].open || inst->stages[i].duration > 0)) {
            (*lanes)[stages].source = inst->stages[i].source;
            (*lanes)[stages].lane = inst->stages[i].lane;
            ++stages;
        }
    if (stages == 0) return 0;
    qsort(*lanes, stages, sizeof(LaneId), compare_lane);
    uint64_t count = 1;
    for (uint64_t i = 1; i < stages; ++i)
        if ((*lanes)[i].source != (*lanes)[count-1].source ||
            (*lanes)[i].lane != (*lanes)[count-1].lane)
            (*lanes)[count++] = (*lanes)[i];
    return count;
}

static uint64_t instruction_height(const WindowData *window, Instruction *inst) {
    LaneId *lanes;
    uint64_t count = instruction_lanes(window, inst, &lanes);
    free(lanes);
    return count > 1 ? count + 1 : 2;
}

/* Byte length of each character as curses will draw it in the current
 * locale; bytes that are not a valid character are drawn one by one. */
static size_t char_bytes(const char *s, mbstate_t *state) {
    size_t n = mbrlen(s, MB_CUR_MAX, state);
    if (n == 0 || n > MB_CUR_MAX) { /* invalid or incomplete sequence */
        memset(state, 0, sizeof(*state));
        return 1;
    }
    return n;
}

/* Number of characters in `s`. */
static size_t text_chars(const char *s) {
    mbstate_t state = { 0 };
    size_t chars = 0;
    for (size_t i = 0; s[i] != '\0'; i += char_bytes(s + i, &state)) ++chars;
    return chars;
}

/* Byte offset of the `n`-th character of `s`. */
static size_t text_offset(const char *s, size_t n) {
    mbstate_t state = { 0 };
    size_t i = 0;
    for (; s[i] != '\0' && n > 0; --n) i += char_bytes(s + i, &state);
    return i;
}

/* Prints `text` at (y, x) using at most `max` columns. Text that does not
 * fit is shortened in the middle with "..." so both its start and its end
 * (usually the distinguishing part of a file name) stay visible. */
static void print_truncated(WINDOW *win, int y, int x, const char *text, int max) {
    size_t chars = text_chars(text);

    if (max <= 0) return;

    if (chars <= (size_t) max) {
        mvwaddstr(win, y, x, text);
    } else if (max <= 3) {
        mvwaddnstr(win, y, x, text, text_offset(text, max));
    } else {
        size_t keep = max - 3;
        size_t head = text_offset(text, (keep + 1) / 2);
        size_t tail = text_offset(text, chars - keep / 2);

        mvwaddnstr(win, y, x, text, head);
        waddstr(win, "...");
        waddstr(win, text + tail);
    }
}

static void lane_label(WindowData *win_data, LaneId lane, char *buffer, size_t size) {
    if (lane.source == 0) {
        int n = snprintf(buffer, size, "  ");
        snprintf(buffer + n, size - n, _("Lane %lu"), lane.lane);
    } else if (lane.source <= win_data->lane_sources_amount &&
             win_data->lane_sources[lane.source-1].name != NULL)
        snprintf(buffer, size, "  %s:%lu",
                 win_data->lane_sources[lane.source-1].name, lane.lane);
    else
        snprintf(buffer, size, "  src%u:%lu", lane.source, lane.lane);
}

static void print_instruction_rows(ApplicationData *app_data, WindowData *win_data,
        Configuration *config, Instruction *inst, uint64_t y, uint64_t first_cycle,
        uint64_t index, uint64_t skip, uint64_t rows, int highlight) {
    LaneId *lanes;
    uint64_t lane_count = instruction_lanes(win_data, inst, &lanes);
    bool multiple = lane_count > 1;
    uint64_t width = win_data->width;
    uint64_t sidebar = config->bar_offset < width ? config->bar_offset : width;
    uint64_t stride = config->stage_width + 1;
    enable_colors_win(app_data, win_data, COLOR_TEXT);
    for (uint64_t r = 0; r < rows; ++r) {
        uint64_t logical = skip + r;
        if (stride > 1 && sidebar < width)
            for (uint64_t x = sidebar; x < width-1; x += stride < width ? stride : width)
                mvwaddch(win_data->win, y+r, x, ACS_VLINE);
        if (inst == NULL || !inst->valid || sidebar < 2) continue;
        if (highlight) {
            wattron(win_data->win, highlight);
            mvwhline(win_data->win, y+r, 1, ' ', sidebar-1);
        }
        char *label = NULL;
        if (logical == 0) {
            if (multiple) {
                const char *pc = inst->mem_addr ? inst->mem_addr : "";
                const char *text = inst->instruction ? inst->instruction : "";
                label = malloc(strlen(pc) + strlen(text) + 64);
                if (pc[0] != '\0' && text[0] != '\0')
                    snprintf(label, strlen(pc) + strlen(text) + 64,
                             "%lu %s %s", index, pc, text);
                else if (pc[0] != '\0')
                    snprintf(label, strlen(pc) + strlen(text) + 64,
                             "%lu %s", index, pc);
                else
                    snprintf(label, strlen(pc) + strlen(text) + 64,
                             "%lu %s", index, text);
            } else {
                label = malloc(64);
                snprintf(label, 64, "%lu %s", index, inst->mem_addr ? inst->mem_addr : "");
            }
        } else if (multiple) {
            label = malloc(256);
            lane_label(win_data, lanes[logical-1], label, 256);
        } else if (inst->instruction != NULL) {
            label = malloc(strlen(inst->instruction) + 3);
            snprintf(label, strlen(inst->instruction) + 3, "  %s", inst->instruction);
        }
        bool selected = y == 1 && r == 0 && win_data->index == app_data->window_focused;
        if (selected) wattron(win_data->win, A_REVERSE);
        if (label != NULL) {
            uint64_t column = logical == 0 && inst->flushed ? 2 : 1;
            if (column < sidebar)
                mvwaddnstr(win_data->win, y+r, column, label, sidebar-column);
            free(label);
        }
        if (inst->flushed) mvwaddch(win_data->win, y+r, 1, '!');
        if (selected) wattroff(win_data->win, A_REVERSE);
        if (highlight) wattroff(win_data->win, highlight);
    }
    disable_colors_win(app_data, win_data, COLOR_TEXT);

    if (lane_count != 0 && stride > 1 && sidebar + 1 < width-1) {
        uint64_t left = sidebar + 1, available = width-1-left;
        for (uint64_t i = 0; i < inst->qtty_stages; ++i) {
            Stage *stage = &inst->stages[i];
            if (!source_visible(win_data, stage->source) ||
                (stage->duration == 0 && !stage->open)) continue;
            uint64_t lane = 0;
            while (lanes[lane].source != stage->source ||
                   lanes[lane].lane != stage->lane) ++lane;
            uint64_t logical = multiple ? lane+1 : 1;
            if (logical < skip || logical-skip >= rows) continue;
            uint64_t duration = stage->duration ? stage->duration : 1;
            uint64_t delta = 0;
            if (stage->cycle < first_cycle) {
                uint64_t clipped = first_cycle-stage->cycle;
                if (clipped >= duration) continue;
                duration -= clipped;
            } else {
                delta = stage->cycle-first_cycle;
            }
            if (delta > available/stride) continue;
            uint64_t offset = delta*stride;
            if (offset >= available) continue;
            uint64_t space = available-offset;
            uint64_t remaining_cycles = UINT64_MAX-(first_cycle+delta);
            if (remaining_cycles < space/stride)
                space = (remaining_cycles+1)*stride-1;
            bool stage_end_visible = duration <= (space+1)/stride;
            uint64_t span = stage_end_visible ? duration*stride-1 : space;
            uint64_t screen_y = y + logical-skip;
            enable_colors_win(app_data, win_data, COLOR_STAGES + i%6);
            mvwhline(win_data->win, screen_y, left+offset, ' ', span);
            uint64_t name_width = config->stage_width < span ? config->stage_width : span;
            mvwaddnstr(win_data->win, screen_y, left+offset, stage->name, name_width);
            // Mark the last stage on each lane, never another lane's block.
            bool last = true;
            for (uint64_t j = i+1; j < inst->qtty_stages; ++j)
                if (inst->stages[j].source == stage->source &&
                    inst->stages[j].lane == stage->lane) last = false;
            if (last && inst->flushed && stage_end_visible)
                mvwaddch(win_data->win, screen_y, left+offset+span-1, 'X');
            disable_colors_win(app_data, win_data, COLOR_STAGES + i%6);
        }
    }
    free(lanes);
}

void print_instruction(ApplicationData *app_data, WindowData *win_data, Configuration *config,
        Instruction *inst, uint64_t y, uint64_t *first_cycle, uint64_t index) {
    if (inst != NULL && inst->valid)
        for (uint64_t i = 0; i < inst->qtty_stages; ++i)
            if (source_visible(win_data, inst->stages[i].source) &&
                inst->stages[i].cycle < *first_cycle) *first_cycle = inst->stages[i].cycle;
    if (win_data->height < 2 || y >= win_data->height-1) return;
    uint64_t rows = instruction_height(win_data, inst);
    if (rows > win_data->height-1-y) rows = win_data->height-1-y;
    print_instruction_rows(app_data, win_data, config, inst, y, *first_cycle, index, 0, rows, 0);
}

Instruction *instruction_at(WindowData *win_data, uint64_t index) {
    InstructionTableArray *tables = win_data->tables_array;
    if (tables == NULL || tables->tables == NULL ||
        index/256 >= tables->qtty_tables || tables->tables[index/256] == NULL)
        return NULL;
    return &tables->tables[index/256]->content[index%256];
}

void unalign_window(WindowData *window) {
    if (window->alignment_peer == NULL) return;
    window->alignment_peer->alignment_peer = NULL;
    window->alignment_peer = NULL;
}

static void position_at_cycle(WindowData *window, uint64_t cycle) {
    InstructionTableArray *tables = window->tables_array;
    uint64_t best_distance = UINT64_MAX;
    bool found = false;
    for (uint64_t t = 0; t < tables->qtty_tables; ++t) {
        InstructionTable *table = tables->tables[t];
        if (table == NULL) continue;
        for (uint64_t i = 0; i < 256; ++i) {
            const Instruction *inst = &table->content[i];
            if (!inst->valid) continue;
            for (uint64_t s = 0; s < inst->qtty_stages; ++s) {
                const Stage *stage = &inst->stages[s];
                if (stage->duration == 0 && !stage->open) continue;
                uint64_t distance;
                if (stage->cycle > cycle) {
                    distance = stage->cycle-cycle;
                } else {
                    uint64_t elapsed = cycle-stage->cycle;
                    uint64_t duration = stage->duration ? stage->duration : 1;
                    distance = elapsed < duration ? 0 : elapsed-duration+1;
                }
                if (!found || distance < best_distance) {
                    found = true;
                    best_distance = distance;
                    window->first_instruction = t*256+i;
                    window->first_subrow = 0;
                }
                if (distance == 0) return;
            }
        }
    }
}

void align_windows(WindowData *first, uint64_t first_cycle,
                   WindowData *second, uint64_t second_cycle) {
    unalign_window(first);
    unalign_window(second);
    first->alignment_peer = second;
    second->alignment_peer = first;
    first->alignment_cycle = first->first_cycle = first_cycle;
    second->alignment_cycle = second->first_cycle = second_cycle;
    position_at_cycle(first, first_cycle);
    position_at_cycle(second, second_cycle);
}

ErrorKind open_instruction_details(ApplicationData *app_data) {
    if (app_data->windows_qtty == 0) return ERROR_NO_WINDOW;
    WindowData *win = app_data->windows[app_data->window_focused];
    Instruction *inst = instruction_at(win, win->first_instruction);
    if (inst == NULL || !inst->valid) return ERROR_NO_INSTRUCTION;
    app_data->details_offset = 0;
    app_data->details_max_offset = 0;
    app_data->mode = DETAILS;
    return NO_ERROR;
}

typedef struct {
    size_t row;
    size_t offset;
    size_t height;
    int width;
} DetailsPage;

/* Wrap by terminal cells, keeping multibyte characters intact. Replace
 * nonprinting bytes so a trace label cannot move the curses cursor. */
static void detail_text(DetailsPage *page, const char *text) {
    int col = 0;
    mbstate_t state = {0};
    for (size_t offset = 0; text[offset] != '\0';) {
        wchar_t ch;
        size_t bytes = mbrtowc(&ch, text + offset, MB_CUR_MAX, &state);
        bool invalid = bytes > MB_CUR_MAX;
        if (invalid) {
            memset(&state, 0, sizeof(state));
            bytes = 1;
        }
        int width = invalid ? -1 : wcwidth(ch);
        bool replace = width < 0 || width > page->width;
        if (replace) width = 1;
        if (col + width > page->width) {
            ++page->row;
            col = 0;
        }
        if (page->row >= page->offset && page->row - page->offset < page->height) {
            int y = 1 + (int)(page->row - page->offset);
            mvaddnstr(y, col, replace ? "?" : text + offset, bytes);
        }
        col += width;
        offset += bytes;
    }
    ++page->row;
}

static void detail_body(WindowData *win, Instruction *inst, DetailsPage *page) {
    char field[256];
    snprintf(field, sizeof(field), _("Instruction ID: %lu"), win->first_instruction);
    detail_text(page, field);
    detail_text(page, _("PC:"));
    detail_text(page, inst->mem_addr ? inst->mem_addr : _("Unavailable"));
    detail_text(page, _("Disassembly:"));
    detail_text(page, inst->instruction ? inst->instruction : _("Unavailable"));
    detail_text(page, inst->qtty_stages ? _("Stages:") : _("No stages recorded"));

    for (uint64_t i = 0; i < inst->qtty_stages; ++i) {
        const Stage *stage = &inst->stages[i];
        detail_text(page, stage->name);
        lane_label(win, (LaneId){stage->source, stage->lane}, field, sizeof(field));
        detail_text(page, field + 2); // omit the lane label's sidebar indentation
        if (stage->open)
            snprintf(field, sizeof(field), _("Start: %lu  Duration: open"), stage->cycle);
        else
            snprintf(field, sizeof(field), _("Start: %lu  Duration: %lu cycles"),
                     stage->cycle, stage->duration);
        detail_text(page, field);
    }
}

static void render_details(ApplicationData *app_data) {
    int height = getmaxy(stdscr);
    int width = getmaxx(stdscr);
    erase();
    enable_colors_app(app_data, COLOR_STATUS);
    print_truncated(stdscr, 0, 0, _("Instruction details"), width);
    if (height > 1)
        print_truncated(stdscr, height-1, 0, _("Esc: close   Up/Down, PgUp/PgDn: scroll"), width);
    disable_colors_app(app_data, COLOR_STATUS);

    if (height > 2) {
        WindowData *win = app_data->windows[app_data->window_focused];
        Instruction *inst = instruction_at(win, win->first_instruction);
        DetailsPage page = { .offset = app_data->details_offset,
                             .height = height-2, .width = width > 1 ? width-1 : 1 };
        enable_colors_app(app_data, COLOR_TEXT);
        detail_body(win, inst, &page);
        app_data->details_max_offset = page.row > page.height ? page.row - page.height : 0;
        if (page.offset > app_data->details_max_offset) {
            app_data->details_offset = page.offset = app_data->details_max_offset;
            page.row = 0;
            detail_body(win, inst, &page);
        }
        disable_colors_app(app_data, COLOR_TEXT);
    }
    wnoutrefresh(stdscr);
    doupdate();
}

ErrorKind open_instruction_comparison(ApplicationData *app, uint64_t other) {
    InstructionComparison view = {.active = true, .panels = {app->window_focused, other}};
    for (size_t side = 0; side < 2; ++side) {
        WindowData *win = app->windows[view.panels[side]];
        Instruction *inst = instruction_at(win, win->first_instruction);
        if (inst == NULL || !inst->valid) return ERROR_COMPARISON_INSTRUCTION;
    }
    app->comparison = view;
    return NO_ERROR;
}

typedef struct {
    size_t row, offset, height;
    int widths[2], columns[2];
} ComparisonPage;

/* Wrap each field by terminal cells. Invalid or nonprinting trace bytes are
 * displayed as '?' so they cannot move the cursor outside a column. */
static size_t comparison_text(const ComparisonPage *page, size_t side, const char *text) {
    int col = 0, width = page->widths[side];
    size_t row = page->row;
    mbstate_t state = {0};
    for (size_t i = 0; text[i] != '\0';) {
        wchar_t ch;
        size_t bytes = mbrtowc(&ch, text + i, MB_CUR_MAX, &state);
        bool invalid = bytes > MB_CUR_MAX;
        if (invalid) {
            memset(&state, 0, sizeof(state));
            bytes = 1;
        }
        int cells = invalid ? -1 : wcwidth(ch);
        bool replace = cells < 1 || cells > width;
        if (replace) cells = 1;
        if (col + cells > width) {
            ++row;
            col = 0;
        }
        if (row >= page->offset && row - page->offset < page->height)
            mvaddnstr(1 + (int)(row - page->offset), page->columns[side] + col,
                      replace ? "?" : text + i, replace ? 1 : bytes);
        col += cells;
        i += bytes;
    }
    return row + 1;
}

static void comparison_pair(ComparisonPage *page, const char *left, const char *right,
                            bool highlight) {
    bool different = highlight && strcmp(left, right) != 0;
    if (different) attron(A_BOLD);
    size_t end_left = comparison_text(page, 0, left);
    size_t end_right = comparison_text(page, 1, right);
    if (different) attroff(A_BOLD);
    page->row = end_left > end_right ? end_left : end_right;
}

static void comparison_body(ApplicationData *app, ComparisonPage *page) {
    WindowData *windows[2];
    Instruction *inst[2];
    char field[2][256];
    uint64_t origin[2] = {UINT64_MAX, UINT64_MAX};
    uint64_t count[2];
    for (size_t side = 0; side < 2; ++side) {
        windows[side] = app->windows[app->comparison.panels[side]];
        uint64_t id = windows[side]->first_instruction;
        inst[side] = instruction_at(windows[side], id);
        if (inst[side] != NULL && !inst[side]->valid) inst[side] = NULL;
        count[side] = inst[side] == NULL ? 0 : inst[side]->qtty_stages;
        for (uint64_t i = 0; i < count[side]; ++i)
            if (inst[side]->stages[i].cycle < origin[side])
                origin[side] = inst[side]->stages[i].cycle;
        snprintf(field[side], sizeof(field[side]), _("Panel %lu / instruction %lu"),
                 windows[side]->index, id);
    }
    comparison_pair(page, field[0], field[1], false);
    for (size_t side = 0; side < 2; ++side)
        snprintf(field[side], sizeof(field[side]), "PC: %s",
                 inst[side] != NULL && inst[side]->mem_addr != NULL ?
                 inst[side]->mem_addr : _("Unavailable"));
    comparison_pair(page, field[0], field[1], true);
    comparison_pair(page,
                    inst[0] != NULL && inst[0]->instruction != NULL ? inst[0]->instruction : _("Unavailable"),
                    inst[1] != NULL && inst[1]->instruction != NULL ? inst[1]->instruction : _("Unavailable"),
                    true);
    comparison_pair(page, count[0] ? _("Stages (relative cycles)") : _("No stages recorded"),
                    count[1] ? _("Stages (relative cycles)") : _("No stages recorded"), false);

    uint64_t stages = count[0] > count[1] ? count[0] : count[1];
    for (uint64_t i = 0; i < stages; ++i) {
        const char *names[2] = {"", ""};
        const char *lanes[2] = {"", ""};
        char lane[2][256];
        for (size_t side = 0; side < 2; ++side) {
            field[side][0] = '\0';
            if (i >= count[side]) continue;
            const Stage *stage = &inst[side]->stages[i];
            names[side] = stage->name;
            lane_label(windows[side], (LaneId){stage->source, stage->lane}, lane[side], sizeof(lane[side]));
            lanes[side] = lane[side] + 2;
            uint64_t start = stage->cycle - origin[side];
            if (stage->open)
                snprintf(field[side], sizeof(field[side]), _("Start: +%lu  Duration: open"), start);
            else
                snprintf(field[side], sizeof(field[side]), _("Start: +%lu  Duration: %lu"), start, stage->duration);
        }
        comparison_pair(page, names[0], names[1], true);
        comparison_pair(page, lanes[0], lanes[1], true);
        comparison_pair(page, field[0], field[1], true);
    }
}

static void render_comparison(ApplicationData *app) {
    int width = getmaxx(stdscr), height = getmaxy(stdscr);
    int divider = width / 2;
    erase();
    enable_colors_app(app, COLOR_STATUS);
    print_truncated(stdscr, 0, 0, _("Instruction comparison"), width);
    if (height > 1)
        print_truncated(stdscr, height-1, 0, _("Esc: close   Up/Down: scroll"), width-1);
    disable_colors_app(app, COLOR_STATUS);
    if (height > 2 && width > 2) {
        for (int y = 1; y < height-1; ++y) mvaddch(y, divider, ACS_VLINE);
        ComparisonPage page = {.height = height-2, .offset = app->comparison.offset,
                               .widths = {divider, width-divider-1},
                               .columns = {0, divider+1}};
        enable_colors_app(app, COLOR_TEXT);
        comparison_body(app, &page);
        app->comparison.max_offset = page.row > page.height ? page.row-page.height : 0;
        if (page.offset > app->comparison.max_offset) {
            app->comparison.offset = page.offset = app->comparison.max_offset;
            page.row = 0;
            comparison_body(app, &page);
        }
        disable_colors_app(app, COLOR_TEXT);
    }
    wnoutrefresh(stdscr);
    doupdate();
}

static bool row_has_stages(WindowData *win_data, uint64_t index) {
    Instruction *inst = instruction_at(win_data, index);
    return inst != NULL && inst->valid && inst->stages != NULL && inst->qtty_stages > 0;
}

// Search actual instruction IDs, retaining those IDs for labels and searches.
// Skip absent table ranges in one step rather than scanning every empty slot.
static const Instruction *seek_instruction(WindowData *win_data, uint64_t *index,
                                           bool forward, bool visible_only) {
    InstructionTableArray *tables = win_data->tables_array;
    if (tables == NULL || tables->tables == NULL || tables->qtty_tables == 0)
        return NULL;
    uint64_t limit = tables->qtty_tables * 256;
    if (*index >= limit) {
        if (forward) return NULL;
        *index = limit - 1;
    }
    for (;;) {
        const InstructionTable *table = tables->tables[*index/256];
        if (table != NULL) {
            const Instruction *inst = &table->content[*index%256];
            if (inst->valid && (!visible_only || inst->flushed ||
                                (inst->stages != NULL && inst->qtty_stages > 0)))
                return inst;
            if (forward) {
                if (++*index >= limit) return NULL;
            } else {
                if (*index == 0) return NULL;
                --*index;
            }
        } else {
            if (forward) {
                *index = (*index/256 + 1) * 256;
                if (*index >= limit) return NULL;
            } else {
                if (*index/256 == 0) return NULL;
                *index = (*index/256) * 256 - 1;
            }
        }
    }
}

static bool visible_instruction(WindowData *win_data, uint64_t *index, bool forward) {
    if (win_data->filtered_ids != NULL) return filtered_instruction(win_data, index, forward);
    return seek_instruction(win_data, index, forward, true) != NULL;
}

bool jump_flush_burst(WindowData *win_data, bool forward) {
    uint64_t index = win_data->first_instruction, start = index;
    const Instruction *inst;
    if (forward) {
        if (index == UINT64_MAX) return false;
        // A gap in instruction IDs does not end the current burst.
        uint64_t previous = index;
        inst = seek_instruction(win_data, &previous, false, false);
        bool in_burst = inst != NULL && inst->flushed;
        ++index;
        while ((inst = seek_instruction(win_data, &index, true, false)) != NULL) {
            if (inst->flushed && !in_burst) {
                start = index;
                break;
            }
            in_burst = inst->flushed;
            ++index;
        }
    } else {
        while (index > 0) {
            --index;
            inst = seek_instruction(win_data, &index, false, false);
            if (inst == NULL) break;
            if (inst->flushed)
                start = index;
            else if (start != win_data->first_instruction)
                break;
        }
    }
    if (start == win_data->first_instruction) return false;
    win_data->first_instruction = start;
    win_data->first_subrow = 0;
    return true;
}

void move_visible_instruction(WindowData *win_data, bool forward, uint64_t count) {
    win_data->first_subrow = 0;
    uint64_t index = win_data->first_instruction;
    if (!visible_instruction(win_data, &index, true) &&
        !visible_instruction(win_data, &index, false)) return;
    win_data->first_instruction = index;
    while (count-- > 0) {
        uint64_t next = win_data->first_instruction;
        if (forward) {
            if (next == UINT64_MAX) break;
            ++next;
        } else {
            if (next == 0) break;
            --next;
        }
        if (!visible_instruction(win_data, &next, forward)) break;
        win_data->first_instruction = next;
    }
}

void scroll_instruction_rows(WindowData *win_data, bool forward, uint64_t count,
                             bool show_empty_rows) {
    while (count-- > 0) {
        uint64_t height = instruction_height(win_data, instruction_at(win_data, win_data->first_instruction));
        if (forward && win_data->first_subrow + 1 < height) {
            ++win_data->first_subrow;
        } else if (!forward && win_data->first_subrow > 0) {
            --win_data->first_subrow;
        } else {
            uint64_t next = win_data->first_instruction;
            if ((forward && next == UINT64_MAX) || (!forward && next == 0)) break;
            next = forward ? next+1 : next-1;
            if ((!show_empty_rows || win_data->filtered_ids != NULL) &&
                !visible_instruction(win_data, &next, forward)) break;
            win_data->first_instruction = next;
            win_data->first_subrow = forward ? 0 :
                instruction_height(win_data, instruction_at(win_data, next))-1;
        }
    }
}

void render_window(ApplicationData *app_data, WindowData *win_data) {
    get_window_data(win_data, app_data);
    if (win_data->height == 0) return;

    if (wresize(win_data->win, win_data->height, win_data->width) == ERR ||
        mvwin(win_data->win, win_data->y, win_data->x) == ERR) return;
    werase(win_data->win);

    bool aligned = win_data->alignment_peer != NULL;
    if (aligned) win_data->first_cycle = win_data->alignment_cycle;
    uint64_t shown_timelines = win_data->height > 3 ? win_data->height-3 : 0;
    if (shown_timelines > win_data->marker_count) shown_timelines = win_data->marker_count;

    if (win_data->tables_array != NULL && win_data->height > 2) {
        uint64_t reserved = shown_timelines + (shown_timelines != 0 ? 1 : 0);
        uint64_t budget = win_data->height-2;
        budget = reserved < budget ? budget-reserved : 0;
        typedef struct {
            Instruction *inst;
            uint64_t id, skip, rows;
        } VisibleInstruction;
        VisibleInstruction *visible = calloc(budget+1, sizeof(*visible));
        uint64_t used = 0, count = 0;
        uint64_t index = win_data->first_instruction;
        uint64_t earliest = UINT64_MAX;
        bool have_stage = false;
        if (win_data->reveal_jump_row && win_data->revealed_instruction != index)
            win_data->reveal_jump_row = false;
        while (used < budget) {
            bool reveal = count == 0 && win_data->reveal_jump_row;
            if (win_data->filtered_ids != NULL) {
                if (!filtered_instruction(win_data, &index, true)) break;
            } else if (!app_data->config.show_empty_rows &&
                       !reveal && !visible_instruction(win_data, &index, true)) break;
            if (count == 0 && index != win_data->first_instruction) {
                win_data->first_instruction = index;
                win_data->first_subrow = 0;
            }
            Instruction *inst = instruction_at(win_data, index);
            uint64_t height = instruction_height(win_data, inst);
            uint64_t skip = count == 0 ? win_data->first_subrow : 0;
            if (skip >= height) skip = win_data->first_subrow = 0;
            uint64_t rows = height-skip;
            if (rows > budget-used) rows = budget-used;
            visible[count++] = (VisibleInstruction){inst, index, skip, rows};
            used += rows;
            if (!aligned && !win_data->cycle_pinned && inst != NULL && inst->valid) {
                for (uint64_t i = 0; i < inst->qtty_stages; ++i) {
                    if (!source_visible(win_data, inst->stages[i].source)) continue;
                    if (inst->stages[i].cycle < earliest) earliest = inst->stages[i].cycle;
                    have_stage = true;
                }
            }
            if (index == UINT64_MAX) break;
            ++index;
        }
        // Pick the shared cycle origin before painting any lane. Otherwise a
        // later lane/instruction with an earlier stage shifts only part of the view.
        if (have_stage) win_data->first_cycle = earliest;
        uint64_t y = 1;
        const SearchData *search = &win_data->last_search;
        uint64_t searched_table = UINT64_MAX;
        FindResult match = {0};
        for (uint64_t i = 0; i < count; ++i) {
            uint64_t id = visible[i].id;
            int highlight = 0;
            if (search->highlight && visible[i].inst != NULL && visible[i].inst->valid) {
                uint64_t table = id/256;
                uint64_t offset = id%256;
                if (table != searched_table || (match.valid && match.position < offset)) {
                    // Bound the normal finder to this table. It returns an
                    // offset within the table; reuse that result for later rows.
                    InstructionTableArray view = {
                        .tables = &win_data->tables_array->tables[table], .qtty_tables = 1
                    };
                    match = find(&view, search->pattern, search->data_kind, DOWN, offset);
                    searched_table = table;
                }
                if (match.valid && match.position == offset)
                    highlight = id == search->position ? A_REVERSE : A_UNDERLINE;
            }
            print_instruction_rows(app_data, win_data, &app_data->config,
                visible[i].inst, y, win_data->first_cycle, id,
                visible[i].skip, visible[i].rows, highlight);
            y += visible[i].rows;
        }
        free(visible);
    }

    if (shown_timelines != 0) {
        for (uint64_t i = 1; i < win_data->width - 1; ++i) {
            mvwaddch(win_data->win, win_data->height - 2 - shown_timelines, i, ACS_HLINE);
        }
    }

    for (uint64_t i = 1; i < win_data->height - 1; ++i) {
        mvwaddch(win_data->win, i, app_data->config.bar_offset, ACS_VLINE);
    }

    enable_colors_win(app_data, win_data, COLOR_BOX);
    box(win_data->win, 0, 0);

    if (win_data->filename != NULL) {
        if (win_data->index == app_data->window_focused) {
            wattron(win_data->win, A_BOLD);
        }

        /* Keep the name left of the vertical bar, where the cycle labels
         * start, and inside the panel border. */
        uint64_t limit = app_data->config.bar_offset;
        if (limit > win_data->width - 1) limit = win_data->width - 1;
        print_truncated(win_data->win, 0, 1, win_data->filename, (int) limit - 1);

        if (win_data->index == app_data->window_focused) {
            wattroff(win_data->win, A_BOLD);
        }
    }

    disable_colors_win(app_data, win_data, COLOR_BOX);
    
    uint64_t init_line_timelines = win_data->height - 1 - shown_timelines;
    uint64_t sidebar = app_data->config.bar_offset;
    uint64_t stage_width = app_data->config.stage_width;
    uint64_t columns = visible_cycle_columns(win_data, &app_data->config);

    for (uint64_t i = 0; i < shown_timelines; ++i) {
        const Marker *marker = &win_data->markers[i];
        uint64_t cycle_timeline = marker->cycle;

        char label[128];
        if (aligned) {
            bool before = cycle_timeline < win_data->first_cycle;
            uint64_t distance = before ? win_data->first_cycle-cycle_timeline :
                                         cycle_timeline-win_data->first_cycle;
            snprintf(label, sizeof(label), _("%c%lu: Marker %lu at cycle %lu"),
                     before ? '-' : '+', distance, i, cycle_timeline);
        } else {
            snprintf(label, sizeof(label), _("Marker %lu at cycle %lu"), i, cycle_timeline);
        }
        mvwaddstr(win_data->win, init_line_timelines + i, 1, label);
        size_t label_end = 1 + text_chars(label);
        uint64_t label_limit = app_data->config.bar_offset < win_data->width - 1 ?
            app_data->config.bar_offset : win_data->width - 1;
        if (marker->name != NULL && label_end + 2 < label_limit) {
            mvwaddstr(win_data->win, init_line_timelines + i, label_end, ": ");
            print_truncated(win_data->win, init_line_timelines + i, label_end + 2,
                            marker->name, label_limit - label_end - 2);
        }

        if (columns > 0 && cycle_timeline >= win_data->first_cycle &&
            cycle_timeline-win_data->first_cycle < columns) {
            uint64_t left = sidebar + 1;
            uint64_t offset = (cycle_timeline-win_data->first_cycle)*(stage_width+1);
            if (stage_width/2 >= win_data->width-1-left-offset) continue;
            uint64_t bar_pos = left + offset + stage_width/2;
            enable_colors_win(app_data, win_data, COLOR_TIMELINE);
    
            for (uint64_t j = 1; j < init_line_timelines + i + 1; ++j) {
                mvwaddch(win_data->win, j, bar_pos, ACS_VLINE);
            }

            for (uint64_t j = left; j < bar_pos; j++) {
                mvwaddch(win_data->win, init_line_timelines + i, j, ACS_HLINE);
            }
            
            mvwaddch(win_data->win, init_line_timelines + i, bar_pos, ACS_LRCORNER);
            
            disable_colors_win(app_data, win_data, COLOR_TIMELINE);
        }

    }

    if (columns > 0) {
        uint64_t left = sidebar + 1;
        uint64_t stride = stage_width + 1;
        uint64_t cycles = columns-1;
        if (cycles > UINT64_MAX - win_data->first_cycle)
            cycles = UINT64_MAX - win_data->first_cycle;
        uint64_t right = left + cycles * stride;

        char first[24], last[24];
        uint64_t first_length = aligned ? snprintf(first, sizeof(first), "v +0") :
            snprintf(first, sizeof(first), "v %lu", win_data->first_cycle);
        uint64_t last_length = snprintf(last, sizeof(last), aligned ? "+%lu" : "%lu",
                                        aligned ? cycles : win_data->first_cycle + cycles);
        enable_colors_win(app_data, win_data, COLOR_TEXT_BOLD);
        mvwaddnstr(win_data->win, 0, left, first, win_data->width - 1 - left);
        if (cycles > 0 && right >= left + first_length) {
            mvwaddch(win_data->win, 0, right, 'v');
            if (right - (left + first_length) >= last_length + 1)
                mvwprintw(win_data->win, 0, right - last_length - 1, "%s ", last);
            else if (win_data->width - right >= last_length + 3)
                mvwprintw(win_data->win, 0, right + 1, " %s", last);
        }
        disable_colors_win(app_data, win_data, COLOR_TEXT_BOLD);
    }

    wnoutrefresh(win_data->win);
}

void render_status_bar(ApplicationData *app_data) {
    const char *mode;
    switch (app_data->mode) {
        case NORMAL:
            /* TRANSLATORS: name of the mode shown in the status bar. */
            mode = _("NORMAL");
            break;
        case COMMAND:
            /* TRANSLATORS: name of the mode shown in the status bar. */
            mode = _("COMMAND");
            break;
        case SOURCES:
            return; // The source view draws its own footer.
    }

    // TODO: find a better way
    char clear_status_bar[getmaxx(stdscr) + 1];

    for (int i = 0; i < getmaxx(stdscr); ++i) {
        clear_status_bar[i] = ' ';
    }

    clear_status_bar[getmaxx(stdscr)] = '\0';

    enable_colors_app(app_data, COLOR_TEXT);
    mvprintw(getmaxy(stdscr)-1, 0, "%s", clear_status_bar);
    disable_colors_app(app_data, COLOR_TEXT);

    char *version = VERSION;

    uint64_t length = strlen(version);

    enable_colors_app(app_data, COLOR_BOX);
    mvprintw(getmaxy(stdscr)-1, getmaxx(stdscr) - 7 - length, "Izumi v%s", version);
    disable_colors_app(app_data, COLOR_BOX);

    /* The command line and errors start after " <mode> " plus two spaces;
     * measure in characters so translated mode names may be non-ASCII. */
    size_t mode_width = mbstowcs(NULL, mode, 0);
    if (mode_width == (size_t) -1) mode_width = strlen(mode);
    int command_col = mode_width + 4;

    enable_colors_app(app_data, COLOR_STATUS);
    mvprintw(getmaxy(stdscr)-1, 0, " %s ", mode);
    /* The error message is printed over this, so skip it then. */
    if (app_data->mode == NORMAL && app_data->error == NO_ERROR &&
        !app_data->show_marker_delta && !app_data->show_clip_exported) {
        printw(" ");
        const char *notice = app_data->copy_notice != NULL ? app_data->copy_notice : app_data->status_notice;
        if (notice != NULL) {
            print_truncated(stdscr, getmaxy(stdscr)-1, command_col, _(notice),
                            getmaxx(stdscr) - 7 - (int)length - command_col);
        } else {
            printw(_("Empty rows: %s"), app_data->config.show_empty_rows ? _("on") : _("off"));
            if (app_data->windows_qtty != 0 &&
                app_data->windows[app_data->window_focused]->filtered_ids != NULL)
                printw(" | %s", _("Filtered (Esc to clear)"));
        }
    }
    app_data->copy_notice = NULL;
    app_data->status_notice = NULL;
    disable_colors_app(app_data, COLOR_STATUS);

    if (app_data->mode == COMMAND) {
        enable_colors_app(app_data, COLOR_COMMANDS);
        mvprintw(getmaxy(stdscr)-1, command_col, ":%s", app_data->command);
        /* show inline suggestion in dim color */
        char *suggestion = compute_autocomplete_suggestion(app_data);
        if (suggestion != NULL) {
            int col = command_col + 1 + strlen(app_data->command);
            attron(A_DIM);
            mvprintw(getmaxy(stdscr)-1, col, "%s", suggestion);
            attroff(A_DIM);
            free(suggestion);
        }
        disable_colors_app(app_data, COLOR_COMMANDS);
    }

    if (app_data->show_marker_delta) {
        enable_colors_app(app_data, COLOR_STATUS);
        mvprintw(getmaxy(stdscr)-1, command_col, _("Delta: %lu cycles"),
                 app_data->marker_delta);
        disable_colors_app(app_data, COLOR_STATUS);
        app_data->show_marker_delta = false;
    }

    if (app_data->show_clip_exported) {
        enable_colors_app(app_data, COLOR_STATUS);
        mvprintw(getmaxy(stdscr)-1, command_col, _("Exported instructions: %lu"),
                 app_data->clip_instructions);
        disable_colors_app(app_data, COLOR_STATUS);
        app_data->show_clip_exported = false;
    }

    if (app_data->error != NO_ERROR) {
        enable_colors_app(app_data, COLOR_ERROR_TEXT);
        mvprintw(getmaxy(stdscr)-1, command_col, "%s", _(error_msg[app_data->error]));
        disable_colors_app(app_data, COLOR_ERROR_TEXT);
        

        app_data->error = NO_ERROR;
    }

}

static void render_reload_dialog(WindowData *pending) {
    char message[128];
    snprintf(message, sizeof(message), _("Panel %lu: trace changed. Reload? [y/N]"), pending->index);
    int rows = getmaxy(stdscr), columns = getmaxx(stdscr);
    int width = (int)strlen(message) + 4;
    if (width > columns) width = columns;
    if (rows < 4 || width < 5) {
        mvaddnstr(rows-1, 0, _("Reload? [y/N]"), columns-1);
        wnoutrefresh(stdscr);
        return;
    }

    WINDOW *dialog = newwin(3, width, (rows-3)/2, (columns-width)/2);
    if (dialog == NULL) return;
    box(dialog, 0, 0);
    if ((int)strlen(message) > width-4)
        mvwaddnstr(dialog, 1, 2, _("Reload? [y/N]"), width-4);
    else
        mvwaddnstr(dialog, 1, 2, message, width-4);
    wnoutrefresh(dialog);
    delwin(dialog);
}

static void render_sources(ApplicationData *app_data) {
    WindowData *window = app_data->windows[app_data->window_focused];
    int height = getmaxy(stdscr);
    int width = getmaxx(stdscr);
    int row = 0;
    werase(stdscr);

    if (height >= 2) {
        print_truncated(stdscr, row++, 0, _("Trace sources"), width);
    }
    int rows = height - row - (height >= 3);
    uint64_t first = app_data->source_selected / rows * rows;
    for (int i = 0; i < rows && first+i <= window->lane_sources_amount; ++i) {
        uint64_t id = first+i;
        const char *name = id == 0 ? window->filename : window->lane_sources[id-1].name;
        const char *status = _("primary");
        if (id > 0) status = window->lane_sources[id-1].hidden ? _("hidden") : _("shown");
        bool selected = id == app_data->source_selected;
        char prefix[strlen(status) + 32];
        snprintf(prefix, sizeof(prefix), "%c %lu [%s] ", selected ? '>' : ' ', id, status);
        int col = text_chars(prefix);
        if (selected) attron(A_REVERSE);
        print_truncated(stdscr, row+i, 0, prefix, width);
        if (col < width) print_truncated(stdscr, row+i, col, name, width-col);
        if (selected) attroff(A_REVERSE);
    }
    if (height >= 3)
        print_truncated(stdscr, height-1, 0, _("Up/Down: select   Space: toggle   Esc: close"), width);

    wnoutrefresh(stdscr);
    doupdate();
}

void render(ApplicationData *app_data) {
    if (app_data->comparison.active) {
        render_comparison(app_data);
        return;
    }
    if (app_data->active_ids != NULL) {
        render_active_at(app_data);
        return;
    }
    if (app_data->showing_recent) {
        render_recent_traces(app_data);
        return;
    }
    if (app_data->mode == HELP) {
        render_help(app_data);
        return;
    }
    if (app_data->mode == DETAILS) {
        render_details(app_data);
        return;
    }
    if (app_data->mode == SOURCES) {
        render_sources(app_data);
        return;
    }
    // Clear areas vacated by panels before staging the new layout.
    werase(stdscr);
    render_status_bar(app_data);
    wnoutrefresh(stdscr);

    for (uint64_t i = 0; i < app_data->windows_qtty; i++) {
        if (app_data->windows[i] != NULL && app_data->windows[i]->win != NULL) {
            render_window(app_data, app_data->windows[i]);
        }
    }

    WindowData *pending = pending_reload(app_data);
    if (pending != NULL) render_reload_dialog(pending);
    doupdate();
}

void set_color(ApplicationData *app_data, uint64_t index, short fg, short bg, bool bold) {
    ColorData *colors = app_data->config.colors;

    colors[index].fg = fg;
    colors[index].bg = bg;
    colors[index].bold = bold;
}

void apply_colors(ApplicationData *app_data) {
    ColorData *colors = app_data->config.colors;

    for (uint64_t i = 0; i < COLORS_AMOUNT; ++i) {
        init_pair(i+1, colors[i].fg, colors[i].bg);
    }
}

void enable_colors_app(ApplicationData *app_data, uint64_t index) {
    attron(COLOR_PAIR(index+1));

    ColorData *colors = app_data->config.colors;

    if (colors[index].bold) {
        attron(A_BOLD);
    }
}

void disable_colors_app(ApplicationData *app_data, uint64_t index) {
    attroff(COLOR_PAIR(index+1));

    ColorData *colors = app_data->config.colors;

    if (colors[index].bold) {
        attroff(A_BOLD);
    }
}

void enable_colors_win(ApplicationData *app_data, WindowData *win_data, uint64_t index) {
    wattron(win_data->win, COLOR_PAIR(index+1));

    ColorData *colors = app_data->config.colors;

    if (colors[index].bold) {
        wattron(win_data->win, A_BOLD);
    }
}

void disable_colors_win(ApplicationData *app_data, WindowData *win_data, uint64_t index) {
    wattroff(win_data->win, COLOR_PAIR(index+1));

    ColorData *colors = app_data->config.colors;

    if (colors[index].bold) {
        wattroff(win_data->win, A_BOLD);
    }
}
