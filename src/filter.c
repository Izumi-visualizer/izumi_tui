/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "window.h"
#include "utils.h"

#include <stdlib.h>
#include <string.h>

bool filtered_instruction(WindowData *win, uint64_t *index, bool forward) {
    size_t lo = 0, hi = win->filtered_count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        uint64_t id = win->filtered_ids[mid];
        if (id == *index) return true;
        if (id < *index) lo = mid + 1;
        else hi = mid;
    }
    if (forward && lo < win->filtered_count) *index = win->filtered_ids[lo];
    else if (!forward && lo > 0) *index = win->filtered_ids[lo - 1];
    else return false;
    return true;
}

void clear_instruction_filter(WindowData *win) {
    if (win->filtered_ids == NULL) return;
    free(win->filtered_ids);
    win->filtered_ids = NULL;
    win->first_instruction = win->unfiltered_instruction;
    win->first_subrow = win->unfiltered_subrow;
    win->first_cycle = win->unfiltered_cycle;
}

static bool collect_ids(InstructionTableArray *tables, uint64_t **ids, size_t *count) {
    size_t capacity = 0;
    for (uint64_t t = 0; t < tables->qtty_tables; ++t) {
        if (tables->tables[t] == NULL) continue;
        for (size_t j = 0; j < 256; ++j) {
            Instruction *inst = &tables->tables[t]->content[j];
            if (!inst->valid) continue;
            if (*count == capacity) {
                capacity = capacity == 0 ? 256 : capacity * 2;
                uint64_t *grown = capacity > SIZE_MAX / sizeof(**ids) ? NULL :
                    realloc(*ids, capacity * sizeof(**ids));
                if (grown == NULL) return false;
                *ids = grown;
            }
            (*ids)[(*count)++] = t * 256 + j;
        }
    }
    return true;
}

/* Merge overlapping context ranges and compact their IDs into the same array. */
static size_t keep_matches(WindowData *win, uint64_t *ids, size_t count,
                           const char *pattern, uint64_t context) {
    size_t begin = 0, end = 0, kept = 0;
    for (size_t i = 0; i < count; ++i) {
        const char *text = instruction_at(win, ids[i])->instruction;
        if (text == NULL || strstr(text, pattern) == NULL) continue;
        size_t left = context > i ? 0 : i - context;
        if (left > end) {
            memmove(ids + kept, ids + begin, (end - begin) * sizeof(*ids));
            kept += end - begin;
            begin = left;
        }
        end = context >= count - i - 1 ? count : i + context + 1;
    }
    if (end > begin)
        memmove(ids + kept, ids + begin, (end - begin) * sizeof(*ids));
    return kept + end - begin;
}

ErrorKind filterinst_cb(ApplicationData *app, int argc, const char *argv[]) {
    if (argc < 1 || argc > 2) return ERROR_WRONG_AMOUNT_ARGS;
    uint64_t context = 0;
    if (argc == 2 && !parse_u64(argv[1], &context)) return ERROR_WRONG_ARGS;
    if (app->windows == NULL) return ERROR_NO_WINDOW;
    WindowData *win = app->windows[app->window_focused];
    if (win->tables_array == NULL || win->tables_array->tables == NULL)
        return ERROR_NO_TRACE_OPEN;

    uint64_t *ids = NULL;
    size_t count = 0;
    if (!collect_ids(win->tables_array, &ids, &count)) {
        free(ids);
        return ERROR_ON_EXE;
    }
    count = keep_matches(win, ids, count, argv[0], context);
    if (count == 0) {
        free(ids);
        return ERROR_NO_RESULT;
    }

    if (win->filtered_ids == NULL) {
        win->unfiltered_instruction = win->first_instruction;
        win->unfiltered_subrow = win->first_subrow;
        win->unfiltered_cycle = win->first_cycle;
    }
    free(win->filtered_ids);
    win->filtered_ids = ids;
    win->filtered_count = count;
    if (!filtered_instruction(win, &win->first_instruction, true))
        win->first_instruction = ids[count - 1];
    win->first_subrow = 0;
    return NO_ERROR;
}
