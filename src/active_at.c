/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "window.h"
#include "utils.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

static bool active_at(Instruction *inst, uint64_t cycle) {
    if (!inst->valid) return false;
    for (uint64_t i = 0; i < inst->qtty_stages; ++i) {
        Stage *stage = &inst->stages[i];
        if (cycle >= stage->cycle &&
            (stage->open || cycle - stage->cycle < stage->duration))
            return true;
    }
    return false;
}

ErrorKind activeat_cb(ApplicationData *app, const char *argv[]) {
    uint64_t cycle;
    if (!parse_u64(argv[0], &cycle)) return ERROR_WRONG_ARGS;
    if (app->windows == NULL) return ERROR_NO_WINDOW;
    InstructionTableArray *tables = app->windows[app->window_focused]->tables_array;
    if (tables == NULL || tables->tables == NULL) return ERROR_NO_TRACE_OPEN;

    uint64_t *ids = NULL;
    size_t count = 0, capacity = 0;
    for (uint64_t i = 0; i < tables->qtty_tables; ++i) {
        if (tables->tables[i] == NULL) continue;
        for (size_t j = 0; j < 256; ++j) {
            if (!active_at(&tables->tables[i]->content[j], cycle)) continue;
            if (count == capacity) {
                capacity = capacity == 0 ? 32 : capacity * 2;
                uint64_t *grown = capacity > SIZE_MAX / sizeof(*ids) ? NULL :
                    realloc(ids, capacity * sizeof(*ids));
                if (grown == NULL) {
                    free(ids);
                    return ERROR_ON_EXE;
                }
                ids = grown;
            }
            ids[count++] = i * 256 + j;
        }
    }
    if (count == 0) return ERROR_NO_RESULT;
    free(app->active_ids);
    app->active_ids = ids;
    app->active_cycle = cycle;
    app->active_count = count;
    app->active_selected = 0;
    return NO_ERROR;
}

void active_at_input(ApplicationData *app, int ch) {
    switch (ch) {
        case KEY_UP:
        case 'k':
            if (app->active_selected > 0) --app->active_selected;
            return;
        case KEY_DOWN:
        case 'j':
            if (app->active_selected + 1 < app->active_count) ++app->active_selected;
            return;
        case '\n':
        case KEY_ENTER: {
            WindowData *win = app->windows[app->window_focused];
            win->first_instruction = app->active_ids[app->active_selected];
            win->first_subrow = 0;
            break;
        }
        case 27:
            break;
        default:
            return;
    }
    free(app->active_ids);
    app->active_ids = NULL;
}

void render_active_at(ApplicationData *app) {
    WindowData *win = app->windows[app->window_focused];
    int rows = getmaxy(stdscr), columns = getmaxx(stdscr);
    char title[256];
    snprintf(title, sizeof(title), _("Active at cycle %" PRIu64 " | Instructions: %zu"),
             app->active_cycle, app->active_count);
    werase(stdscr);
    mvwaddnstr(stdscr, 0, 0, title, columns - 1);
    size_t page = rows > 2 ? (size_t)(rows - 2) : 1;
    size_t start = app->active_selected / page * page;
    for (size_t i = start; i < app->active_count && i - start < page && rows > 2; ++i) {
        uint64_t id = app->active_ids[i];
        Instruction *inst = instruction_at(win, id);
        char label[256];
        snprintf(label, sizeof(label), "%s %" PRIu64 " %s %s",
                 i == app->active_selected ? ">" : " ", id,
                 inst->mem_addr ? inst->mem_addr : "",
                 inst->instruction ? inst->instruction : "");
        mvwaddnstr(stdscr, 1 + (int)(i - start), 0, label, columns - 1);
    }
    if (rows > 1)
        mvwaddnstr(stdscr, rows - 1, 0, _("Up/Down: select   Enter: jump   Esc: close"),
                   columns - 1);
    wnoutrefresh(stdscr);
    doupdate();
}
