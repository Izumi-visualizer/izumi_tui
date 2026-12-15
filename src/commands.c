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
#include "clip.h"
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

ErrorKind maximize_cb(ApplicationData *app_data) {
    if (app_data->windows_qtty == 0) return ERROR_NO_WINDOW;
    if (app_data->windows_qtty > 1)
        app_data->panel_maximized = !app_data->panel_maximized;
    return NO_ERROR;
}

ErrorKind resizepanel_cb(ApplicationData *app_data, const char *argv[]) {
    if (app_data->windows_qtty == 0) return ERROR_NO_WINDOW;
    if (strcmp(argv[0], "equal") == 0) {
        app_data->sized_panel = NULL;
        return NO_ERROR;
    }

    uint64_t percent;
    if (!parse_u64(argv[0], &percent) || percent == 0 || percent >= 100)
        return ERROR_WRONG_ARGS;
    if (app_data->windows_qtty > 1) {
        app_data->sized_panel = app_data->windows[app_data->window_focused];
        app_data->panel_percent = percent;
    }
    return NO_ERROR;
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
    if (filename == NULL) { free(expanded); free(path); return ERROR_TRACE_READ; }
    free(filename);

    // Keep the name the user typed even when a symlink or tilde was resolved.
    free(window->filename);
    window->filename = file_basename(file_name);
    clear_instruction_filter(window);
    unalign_window(window);
    clear_lane_sources(window);
    watch_trace(&window->trace_watch, expanded);
    window->reload_pending = false;
    free(window->last_search.pattern);
    window->last_search = (SearchData){0};
    window->first_subrow = 0;
    window->first_instruction = 0;
    window->first_cycle = 0;
    window->cycle_pinned = false;
    window->reveal_jump_row = false;
    window->back.count = 0;
    window->forward.count = 0;
    record_recent_trace(app_data, path);
    free(path);
    return NO_ERROR;
}

ErrorKind attach_cb(ApplicationData *app_data, const char * argv[]) {
    if (app_data->windows == NULL) return ERROR_NO_WINDOW;

    WindowData *win_data = app_data->windows[app_data->window_focused];
    if (win_data->tables_array == NULL || win_data->tables_array->tables == NULL)
        return ERROR_NO_TRACE_OPEN;

    char *expanded = expand_path(argv[0]);
    if (expanded == NULL) return ERROR_FILE_NOT_EXISTS;
    char *path = realpath(expanded, NULL);
    FileData file_data = check_file(path);
    if (!file_data.exists) { free(expanded); free(path); return ERROR_FILE_NOT_EXISTS; }
    if (!file_data.is_file) { free(expanded); free(path); return ERROR_NOT_A_FILE; }

    uint64_t count = win_data->lane_sources_amount + 1;
    char *name = file_basename(argv[0]);
    if (name == NULL || count > UINT32_MAX || count > SIZE_MAX / sizeof(TraceSource) ||
        count > SIZE_MAX / sizeof(TraceWatch)) {
        free(name);
        free(path);
        free(expanded);
        return ERROR_ON_EXE;
    }
    TraceSource *sources = realloc(win_data->lane_sources, count * sizeof(*sources));
    if (sources != NULL) win_data->lane_sources = sources;
    TraceWatch *watches = sources == NULL ? NULL :
        realloc(win_data->attached_watches, count * sizeof(*watches));
    if (watches != NULL) win_data->attached_watches = watches;
    bool attached = watches != NULL && attach_trace(path, win_data->tables_array, count);
    free(path);
    if (!attached) {
        free(name);
        free(expanded);
        return watches == NULL ? ERROR_ON_EXE : ERROR_TRACE_READ;
    }
    clear_instruction_filter(win_data);
    watches[count-1] = (TraceWatch){0};
    watch_trace(&watches[count-1], expanded);
    sources[count-1] = (TraceSource){.name = name};
    win_data->lane_sources_amount = count;

    return NO_ERROR;
}

ErrorKind sources_cb(ApplicationData *app_data) {
    if (app_data->windows_qtty == 0) return ERROR_NO_WINDOW;
    WindowData *window = app_data->windows[app_data->window_focused];
    if (window->filename == NULL) return ERROR_NO_TRACE_OPEN;

    app_data->source_selected = 0;
    app_data->mode = SOURCES;
    return NO_ERROR;
}

ErrorKind panelcmd_j_cb(ApplicationData *app_data) {
    if (app_data->windows_qtty == 0) return ERROR_NO_WINDOW;
    if (app_data->window_focused < app_data->windows_qtty - 1) {
        app_data->window_focused++;
    }

    return NO_ERROR;
}

ErrorKind panelcmd_k_cb(ApplicationData *app_data) {
    if (app_data->windows_qtty == 0) return ERROR_NO_WINDOW;
    if (app_data->window_focused > 0) {
        app_data->window_focused--;
    }

    return NO_ERROR;
}

ErrorKind set_cb(ApplicationData *app_data, const int argc, const char *argv[]) {
    if (argc == 0) return ERROR_WRONG_AMOUNT_ARGS;
    const char *config = argv[0];

    if (strcmp(config, "bar_offset") == 0) { // :set bar_offset (number)
        if (argc != 2) return ERROR_WRONG_AMOUNT_ARGS;
        const char *value = argv[1];

        if (!parse_u64(value, &app_data->config.bar_offset)) return ERROR_WRONG_ARGS;
    }
    else if (strcmp(config, "stage_width") == 0) { // :set stage_width (number)
        if (argc != 2) return ERROR_WRONG_AMOUNT_ARGS;
        const char* value = argv[1];
        if (!parse_u64(value, &app_data->config.stage_width)) return ERROR_WRONG_ARGS;
    }
    else if (strcmp(config, "show_stalls") == 0) {
        if (argc != 2) return ERROR_WRONG_AMOUNT_ARGS;
        if (strcmp(argv[1], "on") != 0 && strcmp(argv[1], "off") != 0)
            return ERROR_WRONG_ARGS;
        if (app_data->windows_qtty == 0) return ERROR_NO_WINDOW;
        WindowData *window = app_data->windows[app_data->window_focused];
        bool hide = strcmp(argv[1], "off") == 0;
        if (window->hide_stalls != hide) {
            window->hide_stalls = hide;
            window->first_subrow = 0;
        }
    }
    else if (strcmp(config, "show_empty_rows") == 0 || strcmp(config, "watch_files") == 0) {
        if (argc != 2) return ERROR_WRONG_AMOUNT_ARGS;
        bool *setting = strcmp(config, "show_empty_rows") == 0 ?
            &app_data->config.show_empty_rows : &app_data->config.watch_files;
        if (strcmp(argv[1], "on") == 0)
            *setting = true;
        else if (strcmp(argv[1], "off") == 0)
            *setting = false;
        else
            return ERROR_WRONG_ARGS;
    }
    else if (strcmp(config, "color") == 0) { // :set color (element) blue|red|yellow|green|white|black|cyan|magenta blue|red|yellow|green|white|black|cyan|magenta <bold>
        if (argc != 4 && argc != 5) return ERROR_WRONG_AMOUNT_ARGS;

        const char* element = argv[1];
        const char* fg = argv[2];
        const char* bg = argv[3];

        bool set_bold = false;

        if (argc == 5) {
            const char* bold = argv[4];

            if (strcmp(bold, "bold") == 0) {
                set_bold = true;
            }
            else return ERROR_WRONG_ARGS;
        }

        int color_idx = 0;
        uint64_t i;
        for (i = 0; i < COLORS_AMOUNT; i++) {
            if (strcmp(element, colors_names[i]) == 0) {
                color_idx = i;
                break;
            }
        }

        if (i == COLORS_AMOUNT) return ERROR_WRONG_ARGS;

        short set_fg = COLOR_BLACK;

        if (strcmp(fg, "black")        == 0) set_fg = COLOR_BLACK;
        else if (strcmp(fg, "white")   == 0) set_fg = COLOR_WHITE;
        else if (strcmp(fg, "red")     == 0) set_fg = COLOR_RED;
        else if (strcmp(fg, "green")   == 0) set_fg = COLOR_GREEN;
        else if (strcmp(fg, "yellow")  == 0) set_fg = COLOR_YELLOW;
        else if (strcmp(fg, "blue")    == 0) set_fg = COLOR_BLUE;
        else if (strcmp(fg, "cyan")    == 0) set_fg = COLOR_CYAN;
        else if (strcmp(fg, "magenta") == 0) set_fg = COLOR_MAGENTA;
        else return ERROR_WRONG_ARGS;

        short set_bg = COLOR_BLACK;

        if (strcmp(bg, "black")        == 0) set_bg = COLOR_BLACK;
        else if (strcmp(bg, "white")   == 0) set_bg = COLOR_WHITE;
        else if (strcmp(bg, "red")     == 0) set_bg = COLOR_RED;
        else if (strcmp(bg, "green")   == 0) set_bg = COLOR_GREEN;
        else if (strcmp(bg, "yellow")  == 0) set_bg = COLOR_YELLOW;
        else if (strcmp(bg, "blue")    == 0) set_bg = COLOR_BLUE;
        else if (strcmp(bg, "cyan")    == 0) set_bg = COLOR_CYAN;
        else if (strcmp(bg, "magenta") == 0) set_bg = COLOR_MAGENTA;
        else return ERROR_WRONG_ARGS;

        set_color(app_data, color_idx, set_fg, set_bg, set_bold);
        apply_colors(app_data);
    }
    else return ERROR_WRONG_ARGS;

    return NO_ERROR;
}

ErrorKind panelsync_cb(ApplicationData *app_data) {
    app_data->windows_synced = true;
    return NO_ERROR;
}

ErrorKind toggleemptyrows_cb(ApplicationData *app_data) {
    app_data->config.show_empty_rows = !app_data->config.show_empty_rows;
    return NO_ERROR;
}

ErrorKind gotocycle_cb(ApplicationData *app_data, const char *argv[]) {
    if (app_data->windows == NULL) return ERROR_NO_WINDOW;
    uint64_t cycle;
    if (!parse_u64(argv[0], &cycle)) return ERROR_WRONG_ARGS;
    WindowData *window = app_data->windows[app_data->window_focused];
    unalign_window(window);
    window->first_cycle = cycle;
    window->cycle_pinned = true;
    return NO_ERROR;
}

ErrorKind autocycle_cb(ApplicationData *app_data) {
    if (app_data->windows == NULL) return ERROR_NO_WINDOW;
    WindowData *window = app_data->windows[app_data->window_focused];
    unalign_window(window);
    window->cycle_pinned = false;
    return NO_ERROR;
}

ErrorKind paneldesync_cb(ApplicationData *app_data) {
    app_data->windows_synced = false;
    return NO_ERROR;
}

static void save_position(JumpHistory *history, const WindowData *window) {
    if (history->count == JUMP_HISTORY_LIMIT) {
        memmove(history->positions, history->positions + 1,
                (JUMP_HISTORY_LIMIT - 1) * sizeof(history->positions[0]));
        --history->count;
    }
    history->positions[history->count++] = (TracePosition){
        window->first_instruction, window->first_subrow, window->first_cycle
    };
}

static ErrorKind navigate_history(ApplicationData *app_data, bool forward) {
    if (app_data->windows == NULL) return ERROR_NO_WINDOW;
    WindowData *window = app_data->windows[app_data->window_focused];
    JumpHistory *from = forward ? &window->forward : &window->back;
    JumpHistory *to = forward ? &window->back : &window->forward;
    if (from->count == 0) return ERROR_NO_JUMP;
    unalign_window(window);
    save_position(to, window);
    TracePosition position = from->positions[--from->count];
    window->first_instruction = position.instruction;
    window->first_subrow = position.subrow;
    window->first_cycle = position.cycle;
    window->cycle_pinned = true;
    return NO_ERROR;
}

ErrorKind back_cb(ApplicationData *app_data) {
    return navigate_history(app_data, false);
}

ErrorKind forward_cb(ApplicationData *app_data) {
    return navigate_history(app_data, true);
}

static void start_jump(WindowData *window) {
    save_position(&window->back, window);
    window->forward.count = 0;
}

ErrorKind jumpmarker_cb(ApplicationData *app_data, const char *argv[]) {
    if (app_data->windows == NULL) return ERROR_NO_WINDOW;
    WindowData *window = app_data->windows[app_data->window_focused];
    uint64_t index;
    if (!parse_u64(argv[0], &index)) return ERROR_WRONG_ARGS;
    if (index >= window->marker_count) return ERROR_IDX_BIGGER;

    uint64_t cycle = window->markers[index].cycle;
    unalign_window(window);
    if (cycle != window->first_cycle) {
        start_jump(window);
        window->first_cycle = cycle;
    }
    window->cycle_pinned = true;
    return NO_ERROR;
}

static void jump_to_instruction(WindowData *window, uint64_t instruction) {
    if (window->first_instruction == instruction && window->first_subrow == 0) return;
    start_jump(window);
    window->first_instruction = instruction;
    window->first_subrow = 0;
    window->cycle_pinned = false;
}

/* Return the next labelled instruction, skipping unused slots and whole
 * unallocated tables. Leave its ID in *position for the paired jump. */
static const Instruction *next_pc(const InstructionTableArray *tables, uint64_t *position) {
    uint64_t start = *position / 256;
    for (uint64_t t = start; t < tables->qtty_tables; ++t) {
        const InstructionTable *table = tables->tables[t];
        if (table == NULL) continue;
        for (size_t i = t == start ? *position % 256 : 0; i < 256; ++i) {
            const Instruction *inst = &table->content[i];
            if (inst->valid && inst->mem_addr != NULL) {
                *position = t * 256 + i;
                return inst;
            }
        }
    }
    return NULL;
}

static void show_divergence_row(WindowData *win, uint64_t id) {
    clear_instruction_filter(win);
    if (win->first_instruction != id || win->first_subrow != 0)
        start_jump(win);
    win->first_instruction = id;
    win->first_subrow = 0;
    win->cycle_pinned = false;
    win->revealed_instruction = id;
    win->reveal_jump_row = true;
}

static ErrorKind comparison_panel(ApplicationData *app, int argc, const char *argv[],
                                  uint64_t *other) {
    if (argc > 1) return ERROR_WRONG_AMOUNT_ARGS;
    if (argc == 1) {
        if (!parse_u64(argv[0], other)) return ERROR_WRONG_ARGS;
        if (*other >= app->windows_qtty) return ERROR_IDX_BIGGER;
    } else {
        if (app->windows_qtty != 2) return ERROR_DIVERGENCE_PANEL;
        *other = 1 - app->window_focused;
    }
    if (*other == app->window_focused) return ERROR_DIVERGENCE_PANEL;

    WindowData *left = app->windows[app->window_focused];
    WindowData *right = app->windows[*other];
    if (left->tables_array->tables == NULL || right->tables_array->tables == NULL)
        return ERROR_DIVERGENCE_TRACE;
    return NO_ERROR;
}

ErrorKind compareinst_cb(ApplicationData *app, int argc, const char *argv[]) {
    uint64_t other;
    ErrorKind error = comparison_panel(app, argc, argv, &other);
    if (error != NO_ERROR) return error;
    return open_instruction_comparison(app, other);
}

ErrorKind finddivergence_cb(ApplicationData *app, int argc, const char *argv[]) {
    uint64_t other;
    ErrorKind error = comparison_panel(app, argc, argv, &other);
    if (error != NO_ERROR) return error;
    WindowData *left = app->windows[app->window_focused];
    WindowData *right = app->windows[other];

    uint64_t a = left->first_instruction, b = right->first_instruction;
    const Instruction *x = next_pc(left->tables_array, &a);
    const Instruction *y = next_pc(right->tables_array, &b);
    if (x == NULL || y == NULL) return ERROR_DIVERGENCE_PC;

    while (x != NULL && y != NULL && strcmp(x->mem_addr, y->mem_addr) == 0) {
        /* When only one side ends, keep its last matching ID as an anchor. */
        uint64_t next_a = a + 1, next_b = b + 1;
        x = a == UINT64_MAX ? NULL : next_pc(left->tables_array, &next_a);
        y = b == UINT64_MAX ? NULL : next_pc(right->tables_array, &next_b);
        if (x != NULL) a = next_a;
        if (y != NULL) b = next_b;
    }
    if (x == NULL && y == NULL) {
        app->status_notice = N_("PC sequences match to the end");
        return NO_ERROR;
    }
    show_divergence_row(left, a);
    show_divergence_row(right, b);
    app->status_notice = x == NULL || y == NULL ? N_("One PC sequence ends here") :
        N_("First PC divergence");
    return NO_ERROR;
}

/* Keep ordinary search navigation inside the filtered result, if present. */
static FindResult find_visible(WindowData *win, const char *pattern,
                               FindDataKind kind, SearchDirection direction, uint64_t start) {
    if (win->filtered_ids == NULL)
        return find(win->tables_array, pattern, kind, direction, start);
    bool forward = direction == DOWN;
    while (filtered_instruction(win, &start, forward)) {
        FindResult result = find(win->tables_array, pattern, kind, direction, start);
        if (!result.valid) break;
        uint64_t candidate = result.position;
        if (!filtered_instruction(win, &candidate, forward)) break;
        if (candidate == result.position) return result;
        start = candidate;
    }
    return (FindResult){0};
}

static ErrorKind find_and_select(ApplicationData *app_data, const char *pattern, FindDataKind kind) {
    if (app_data->windows == NULL) return ERROR_NO_WINDOW;
    WindowData *window = app_data->windows[app_data->window_focused];
    FindResult result = find_visible(window, pattern, kind, DOWN, window->first_instruction);
    if (!result.valid) return ERROR_NO_RESULT;

    char *copy = strdup(pattern);
    if (copy == NULL) return ERROR_ON_EXE;
    free(window->last_search.pattern);
    window->last_search = (SearchData){
        .pattern = copy, .data_kind = kind, .position = result.position, .highlight = true
    };
    jump_to_instruction(window, result.position);
    return NO_ERROR;
}

ErrorKind findpc_cb(ApplicationData *app_data, const char * argv[]) {
    return find_and_select(app_data, argv[0], PC);
}

ErrorKind findinst_cb(ApplicationData *app_data, const char * argv[]) {
    return find_and_select(app_data, argv[0], INST);
}

static ErrorKind repeat_search(ApplicationData *app_data, SearchDirection direction) {
    if (app_data->windows == NULL) return ERROR_NO_WINDOW;
    WindowData *window = app_data->windows[app_data->window_focused];
    SearchData *search = &window->last_search;
    uint64_t start = window->first_instruction;
    if (search->pattern == NULL ||
        (direction == UP ? start == 0 : start == UINT64_MAX)) return ERROR_NO_RESULT;

    FindResult result = find_visible(window, search->pattern, search->data_kind,
                             direction, direction == UP ? start - 1 : start + 1);
    if (!result.valid) return ERROR_NO_RESULT;

    search->position = result.position;
    jump_to_instruction(window, result.position);
    return NO_ERROR;
}

ErrorKind next_cb(ApplicationData *app_data) {
    return repeat_search(app_data, DOWN);
}

ErrorKind prev_cb(ApplicationData *app_data) {
    return repeat_search(app_data, UP);
}

ErrorKind nohighlight_cb(ApplicationData *app_data) {
    if (app_data->windows == NULL) return ERROR_NO_WINDOW;
    app_data->windows[app_data->window_focused]->last_search.highlight = false;
    return NO_ERROR;
}

static ErrorKind navigate_flush(ApplicationData *app, bool forward) {
    if (app->windows == NULL) return ERROR_NO_WINDOW;
    WindowData *win = app->windows[app->window_focused];
    if (win->tables_array->tables == NULL && win->filename == NULL)
        return ERROR_NO_TRACE_OPEN;
    if (!jump_flush_burst(win, forward)) return ERROR_NO_FLUSH_BURST;
    return NO_ERROR;
}

ErrorKind nextflush_cb(ApplicationData *app_data) {
    return navigate_flush(app_data, true);
}

ErrorKind prevflush_cb(ApplicationData *app_data) {
    return navigate_flush(app_data, false);
}

ErrorKind quit_cb(ApplicationData *app_data) {
    app_data->quit_requested = true;
    return NO_ERROR;
}

ErrorKind createmarker_cb(ApplicationData *app_data, const int argc, const char *argv[]) {
    if (argc > 2) return ERROR_WRONG_AMOUNT_ARGS;

    if (app_data->windows == NULL) return ERROR_NO_WINDOW;

    WindowData *win_data = app_data->windows[app_data->window_focused];

    uint64_t cycle = win_data->first_cycle;

    if (argc > 0 && !parse_u64(argv[0], &cycle)) return ERROR_WRONG_ARGS;
    if (argc == 2 && (*argv[1] == '\0' || strpbrk(argv[1], "\r\n\t") != NULL))
        return ERROR_WRONG_ARGS;
    char *name = argc == 2 ? strdup(argv[1]) : NULL;
    if (argc == 2 && name == NULL) return ERROR_ON_EXE;
    Marker *markers = realloc(win_data->markers, (win_data->marker_count + 1) * sizeof(*markers));
    if (markers == NULL) {
        free(name);
        return ERROR_ON_EXE;
    }
    win_data->markers = markers;
    size_t index = win_data->marker_count++;
    while (index > 0 && markers[index - 1].cycle > cycle) {
        markers[index] = markers[index - 1];
        --index;
    }
    markers[index] = (Marker){cycle, name};
    return NO_ERROR;
}


ErrorKind removemarker_cb(ApplicationData *app_data, const char *argv[]) {
    if (app_data->windows == NULL) return ERROR_NO_WINDOW;
    WindowData *win_data = app_data->windows[app_data->window_focused];

    uint64_t timeline_idx;
    if (!parse_u64(argv[0], &timeline_idx)) return ERROR_WRONG_ARGS;

    if (timeline_idx >= win_data->marker_count) return ERROR_IDX_BIGGER;
    Marker *marker = &win_data->markers[timeline_idx];
    free(marker->name);
    --win_data->marker_count;
    memmove(marker, marker + 1, (win_data->marker_count - timeline_idx) * sizeof(*marker));

    return NO_ERROR;
}

ErrorKind movemarker_cb(ApplicationData *app_data, const char *argv[]) {
    if (app_data->windows == NULL) return ERROR_NO_WINDOW;

    WindowData *win_data = app_data->windows[app_data->window_focused];

    uint64_t timeline_idx;
    if (!parse_u64(argv[0], &timeline_idx)) return ERROR_WRONG_ARGS;

    if (timeline_idx >= win_data->marker_count) return ERROR_IDX_BIGGER;

    uint64_t new_cycle;
    if (!parse_u64(argv[1], &new_cycle)) return ERROR_WRONG_ARGS;

    Marker *markers = win_data->markers;
    size_t index = timeline_idx;
    Marker marker = markers[index];
    marker.cycle = new_cycle;
    while (index > 0 && markers[index - 1].cycle > new_cycle) {
        markers[index] = markers[index - 1];
        --index;
    }
    while (index + 1 < win_data->marker_count && markers[index + 1].cycle < new_cycle) {
        markers[index] = markers[index + 1];
        ++index;
    }
    markers[index] = marker;

    return NO_ERROR;
}

ErrorKind markerdelta_cb(ApplicationData *app_data, const char *argv[]) {
    if (app_data->windows == NULL) return ERROR_NO_WINDOW;
    WindowData *win = app_data->windows[app_data->window_focused];

    uint64_t a, b;
    if (!parse_u64(argv[0], &a) || !parse_u64(argv[1], &b)) return ERROR_WRONG_ARGS;
    if (a >= win->marker_count || b >= win->marker_count) return ERROR_IDX_BIGGER;

    uint64_t first = win->markers[a].cycle, second = win->markers[b].cycle;
    app_data->marker_delta = first < second ? second - first : first - second;
    app_data->show_marker_delta = true;
    return NO_ERROR;
}

ErrorKind alignmarkers_cb(ApplicationData *app_data, const char *argv[]) {
    if (app_data->windows == NULL) return ERROR_NO_WINDOW;
    uint64_t marker, panel, other_marker;
    if (!parse_u64(argv[0], &marker) || !parse_u64(argv[1], &panel) ||
        !parse_u64(argv[2], &other_marker) || panel == app_data->window_focused)
        return ERROR_WRONG_ARGS;
    if (panel >= app_data->windows_qtty) return ERROR_IDX_BIGGER;

    WindowData *first = app_data->windows[app_data->window_focused];
    WindowData *second = app_data->windows[panel];
    if (marker >= first->marker_count || other_marker >= second->marker_count)
        return ERROR_IDX_BIGGER;
    align_windows(first, first->markers[marker].cycle, second, second->markers[other_marker].cycle);
    return NO_ERROR;
}

ErrorKind unalignmarkers_cb(ApplicationData *app_data) {
    if (app_data->windows == NULL) return ERROR_NO_WINDOW;
    unalign_window(app_data->windows[app_data->window_focused]);
    return NO_ERROR;
}

ErrorKind exportclip_cb(ApplicationData *app_data, const int argc, const char *argv[]) {
    if (argc < 3 || argc > 5) return ERROR_WRONG_AMOUNT_ARGS;
    if (app_data->windows == NULL) return ERROR_NO_WINDOW;
    WindowData *win = app_data->windows[app_data->window_focused];
    if (win->filename == NULL) return ERROR_NO_TRACE_OPEN;

    uint64_t first, second, before = 0, after = 0;
    if (!parse_u64(argv[0], &first) || !parse_u64(argv[1], &second) ||
        (argc >= 4 && !parse_u64(argv[3], &before)) ||
        (argc == 5 && !parse_u64(argv[4], &after))) return ERROR_WRONG_ARGS;
    if (first >= win->marker_count || second >= win->marker_count) return ERROR_IDX_BIGGER;

    char *path = expand_path(argv[2]);
    if (path == NULL) return ERROR_CLIP_WRITE;
    uint64_t a = win->markers[first].cycle, b = win->markers[second].cycle;
    ErrorKind result = export_clip(win->tables_array, a < b ? a : b, a < b ? b : a,
                                   before, after, win->lane_sources_amount != 0, path,
                                   &app_data->clip_instructions);
    free(path);
    app_data->show_clip_exported = result == NO_ERROR;
    return result;
}

// -------------------- Autocomplete implementation --------------------

// Helper: check if 's' starts with prefix 'prefix'
static bool starts_with(const char *s, const char *prefix) {
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

// Tokenize a command string into tokens (returns count, tokens stored in
// provided argv array which must be large enough). Does not modify input.
// Works similarly to split_command_arguments but without destruction.
static int tokenize_command(const char *command, char **tokens, int max_tokens) {
    int argc = 0;
    const char *p = command;

    while (*p != '\0' && argc < max_tokens) {
        while (isspace((unsigned char)*p)) p++;
        if (*p == '\0') break;
        const char *start = p;
        while (*p != '\0' && !isspace((unsigned char)*p)) p++;
        int len = p - start;
        tokens[argc] = malloc(len + 1);
        memcpy(tokens[argc], start, len);
        tokens[argc][len] = '\0';
        argc++;
    }

    return argc;
}

static void free_tokens(char **tokens, int argc) {
    for (int i = 0; i < argc; ++i) free(tokens[i]);
}

// Filesystem completion: given token, return malloc'd remainder (or NULL)
// The remainder is what should be appended to the token to complete the match.
static char *complete_filesystem(const char *token) {
    char *expanded = expand_path(token);
    if (expanded == NULL) return NULL;

    const char *dir = NULL;
    const char *base = NULL;
    char dirbuf[PATH_MAX];

    char *slash = strrchr(expanded, '/');
    if (slash != NULL) {
        size_t dlen = slash - expanded + 1; // include '/'
        if (dlen >= sizeof(dirbuf)) { free(expanded); return NULL; }
        memcpy(dirbuf, expanded, dlen);
        dirbuf[dlen] = '\0';
        dir = dirbuf;
        base = slash + 1;
    } else {
        dir = "./";
        base = expanded;
    }

    DIR *d = opendir(dir[0] == '\0' ? "." : dir);
    if (!d) { free(expanded); return NULL; }

    struct dirent *ent;
    char *chosen = NULL;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue; // ignore hidden files/directories (., .., .git, ...)
        if (starts_with(ent->d_name, base)) {
            // pick the first match in directory iteration order
            chosen = strdup(ent->d_name);
            break;
        }
    }
    closedir(d);

    if (!chosen) { free(expanded); return NULL; }

    // If chosen is a directory, append '/'
    char fullpath[PATH_MAX];
    snprintf(fullpath, sizeof(fullpath), "%s%s", dir, chosen);
    struct stat st;
    bool is_dir = (stat(fullpath, &st) == 0) && S_ISDIR(st.st_mode);

    size_t baselen = strlen(base);
    size_t textlen = strlen(chosen) - baselen;
    char *remainder = malloc(textlen + (is_dir ? 1 : 0) + 1);
    memcpy(remainder, chosen + baselen, textlen);
    size_t pos = textlen;
    if (is_dir) remainder[pos++] = '/';
    remainder[pos] = '\0';

    free(chosen);
    free(expanded);
    return remainder;
}

// Given a set of candidate strings, return the first that starts with partial
// and return malloc'd remainder or NULL.
static char *complete_from_list(const char *partial, const char * const candidates[], size_t n) {
    size_t plen = strlen(partial);
    for (size_t i = 0; i < n; ++i) {
        if (starts_with(candidates[i], partial)) {
            const char *cand = candidates[i];
            size_t clen = strlen(cand);
            char *rem = malloc(clen - plen + 1);
            memcpy(rem, cand + plen, clen - plen);
            rem[clen - plen] = '\0';
            return rem;
        }
    }
    return NULL;
}

// Main compute function. Returns malloc'd remainder or NULL.
char *compute_autocomplete_suggestion(ApplicationData *app_data) {
    if (app_data->mode != COMMAND) return NULL;
    const char *cmd = app_data->command ? app_data->command : "";

    // Determine if trailing whitespace
    size_t len = strlen(cmd);
    bool trailing_ws = (len > 0) && isspace((unsigned char)cmd[len - 1]);

    // Tokenize into small array
    char *tokens[32];
    int argc = tokenize_command(cmd, tokens, 32);

    // If the command is empty and no trailing space, suggest top-level
    size_t current_len = 0;
    const Command *current_commands = get_root_commands(&current_len);

    int idx = 0;
    // traverse full tokens except possibly last
    while (idx < argc) {
        // if this is the last token and user hasn't finished it, break to complete it
        if (idx == argc - 1 && !trailing_ws) break;

        // match tokens[idx]
        bool matched = false;
        for (size_t i = 0; i < current_len; ++i) {
            if (strcmp(tokens[idx], current_commands[i].cmd) != 0) continue;
            matched = true;
            // descend for subcommand
            if (current_commands[i].type == COMMAND_TYPE_SUBCOMMAND) {
                const Command *node = &current_commands[i];
                current_commands = node->subcommand.subcommands;
                current_len = node->subcommand.subcommands_length;
                break;
            } else {
                // leaf command (no subcommands): remaining tokens are arguments
                current_commands = NULL;
                current_len = 0;
                break;
            }
        }
        if (!matched) {
            free_tokens(tokens, argc);
            return NULL;
        }
        idx++;
        if (current_commands == NULL) break;
    }

    // cursor position: the token being typed (last token) or a new argument after trailing whitespace
    if (argc > 0) idx = trailing_ws ? argc : argc - 1;

    // now we want to complete the token at position idx (either an empty token if trailing_ws or a partial token)
    const char *partial = "";
    if (idx < argc && !trailing_ws) partial = tokens[idx];

    char *result = NULL;

    // Determine the command name (first token)
    const char *command_name = (argc > 0) ? tokens[0] : "";

    // If idx == 0, completing command name among current_commands
    if (idx == 0) {
        // complete from COMMANDS list
        for (size_t i = 0; i < current_len; ++i) {
            if (starts_with(current_commands[i].cmd, partial)) {
                result = malloc(strlen(current_commands[i].cmd) - strlen(partial) + 1);
                strcpy(result, current_commands[i].cmd + strlen(partial));
                free_tokens(tokens, argc);
                return result;
            }
        }
        free_tokens(tokens, argc);
        return NULL;
    }

    // Handle panelcmd subcommands
    if (strcmp(command_name, "panelcmd") == 0) {
        size_t pcnt = 0;
        const Command *pcmds = get_panel_commands(&pcnt);
        if (idx == 1) {
            // complete second token
            for (size_t i = 0; i < pcnt; ++i) {
                if (starts_with(pcmds[i].cmd, partial)) {
                    result = malloc(strlen(pcmds[i].cmd) - strlen(partial) + 1);
                    strcpy(result, pcmds[i].cmd + strlen(partial));
                    free_tokens(tokens, argc);
                    return result;
                }
            }
            free_tokens(tokens, argc);
            return NULL;
        }
    }

    // Handle open (filesystem completion) when command is "open" (or alias "o") and idx==1
    if (((strcmp(command_name, "open") == 0 || strcmp(command_name, "o") == 0 ||
         strcmp(command_name, "attach") == 0 || strcmp(command_name, "at") == 0 ||
         strcmp(command_name, "opensession") == 0 || strcmp(command_name, "savesession") == 0) &&
        idx == 1) || (strcmp(command_name, "exportclip") == 0 && idx == 3)) {
        // token may be empty
        result = complete_filesystem(partial);
        free_tokens(tokens, argc);
        return result;
    }

    // Handle set command
    if (strcmp(command_name, "set") == 0) {
        // idx 1: first arg options
        if (idx == 1) {
            const char *opts[] = {
                "bar_offset", "stage_width", "color", "show_empty_rows", "show_stalls", "watch_files"
            };
            result = complete_from_list(partial, opts, sizeof(opts)/sizeof(opts[0]));
            free_tokens(tokens, argc);
            return result;
        }
        if (argc >= 2 && idx == 2 &&
            (strcmp(tokens[1], "show_empty_rows") == 0 ||
             strcmp(tokens[1], "show_stalls") == 0 || strcmp(tokens[1], "watch_files") == 0)) {
            const char *opts[] = {"on", "off"};
            result = complete_from_list(partial, opts, 2);
            free_tokens(tokens, argc);
            return result;
        }
        // If first arg is "color", suggest element names, then fg/bg, then bold
        if (argc >= 2 && strcmp(tokens[1], "color") == 0) {
            if (idx == 2) {
                // element names from colors_names
                result = complete_from_list(partial, (const char * const *)colors_names, COLORS_AMOUNT);
                free_tokens(tokens, argc);
                return result;
            }
            if (idx == 3) {
                const char *cols[] = {"black","white","red","green","yellow","blue","cyan","magenta"};
                result = complete_from_list(partial, cols, 8);
                free_tokens(tokens, argc);
                return result;
            }
            if (idx == 4) {
                const char *cols[] = {"black","white","red","green","yellow","blue","cyan","magenta"};
                result = complete_from_list(partial, cols, 8);
                free_tokens(tokens, argc);
                return result;
            }
            if (idx == 5) {
                const char *opt[] = {"bold"};
                result = complete_from_list(partial, opt, 1);
                free_tokens(tokens, argc);
                return result;
            }
        }
        free_tokens(tokens, argc);
        return NULL;
    }

    // All command positions have been handled above. Extra arguments to a
    // leaf command must not be completed as another panel subcommand.
    free_tokens(tokens, argc);
    return NULL;
}

// Accept the suggestion by appending it to the command buffer
bool accept_autocomplete_suggestion(ApplicationData *app_data) {
    char *sugg = compute_autocomplete_suggestion(app_data);
    if (sugg == NULL) return false;

    size_t cur = app_data->command ? strlen(app_data->command) : 0;
    size_t add = strlen(sugg);
    app_data->command = realloc(app_data->command, cur + add + 1);
    memcpy(app_data->command + cur, sugg, add + 1);
    free(sugg);
    return true;
}
