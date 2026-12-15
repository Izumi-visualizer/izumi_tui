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

#ifndef WINDOW_H
#define WINDOW_H

#include <izumi/finder.h>
#include "system_curses.h"
#include <stdint.h>
#include <unistd.h>
#include <stdint.h>

#include "error.h"
#include "files.h"

#include <izumi/data_structs.h>

struct ColorData_s {
    short fg;
    short bg;
    bool bold;
};

typedef struct ColorData_s ColorData;

enum Color_e {
    COLOR_COMMANDS = 0,
    COLOR_BOX,
    COLOR_TEXT,
    COLOR_TEXT_BOLD,
    COLOR_STATUS,
    COLOR_STAGES,
    COLOR_STAGES_2,
    COLOR_STAGES_3,
    COLOR_STAGES_4,
    COLOR_STAGES_5,
    COLOR_STAGES_6,
    COLOR_ERROR_TEXT,
    COLOR_TIMELINE,
    COLOR_STALL,
    COLORS_AMOUNT
};

static char *colors_names[COLORS_AMOUNT] = {
    "commands",
    "box",
    "text",
    "text_bold",
    "status",
    "stage_1",
    "stage_2",
    "stage_3",
    "stage_4",
    "stage_5",
    "stage_6",
    "error_text",
    "timeline",
    "stall"
};

typedef enum Color_e Color;

struct Configuration_s {
    uint64_t bar_offset;
    uint64_t stage_width;
    bool show_empty_rows;
    bool watch_files;

    // 0: commands, 1: box, 2: text, 3: status, 4-9: stages
    ColorData colors[COLORS_AMOUNT];
};

typedef struct Configuration_s Configuration;

enum Mode_e {
    NORMAL,
    COMMAND,
    SOURCES,
    DETAILS,
    HELP
};

typedef enum Mode_e Mode;

struct SearchData_s {
    char *pattern;
    FindDataKind data_kind;
    uint64_t position;
    bool highlight;
};

typedef struct SearchData_s SearchData;

typedef struct {
    uint64_t cycle;
    char *name;
} Marker;
enum { JUMP_HISTORY_LIMIT = 100 };

typedef struct {
    uint64_t instruction;
    uint64_t subrow;
    uint64_t cycle;
} TracePosition;

typedef struct {
    TracePosition positions[JUMP_HISTORY_LIMIT];
    size_t count;
} JumpHistory;

typedef struct {
    char *name;
    bool hidden;
} TraceSource;

struct WindowData_s {
    uint64_t x;
    uint64_t y;
    uint64_t width;
    uint64_t height;

    WINDOW *win;
    uint64_t index;

    InstructionTableArray *tables_array;

    uint64_t first_instruction;
    uint64_t first_subrow; // Vertical offset inside a tall multi-lane instruction.
    bool hide_stalls;
    uint64_t first_cycle;
    bool cycle_pinned; // Keep a marker or restored cycle across redraws.
    JumpHistory back;
    JumpHistory forward;
    struct WindowData_s *alignment_peer;
    uint64_t alignment_cycle;
    bool reveal_jump_row;
    uint64_t revealed_instruction;
    uint64_t *filtered_ids;
    size_t filtered_count;
    uint64_t unfiltered_instruction;
    uint64_t unfiltered_subrow;
    uint64_t unfiltered_cycle;

    char *filename;
    TraceWatch trace_watch;
    TraceWatch *attached_watches;
    bool reload_pending;

    SearchData last_search; // used for next appearance of searched element
    
    size_t marker_count;
    Marker *markers;

    // Source 0 is the primary file. Attachments start at source 1.
    uint64_t lane_sources_amount;
    TraceSource *lane_sources;
};

typedef struct WindowData_s WindowData;

#define COMMAND_HISTORY_LIMIT 100

typedef struct {
    char *entries[COMMAND_HISTORY_LIMIT];
    size_t count;
    size_t position;
    char *draft;
} CommandHistory;
#define RECENT_LIMIT 10
typedef struct {
    bool active;
    uint64_t panels[2];
    size_t offset;
    size_t max_offset;
} InstructionComparison;

struct ApplicationData_s {
    WindowData **windows;
    uint64_t windows_qtty;
    uint64_t window_focused;
    bool panel_maximized;
    WindowData *sized_panel;
    uint64_t panel_percent;

    Configuration config;

    Mode mode;
    uint64_t source_selected;
    size_t details_offset;
    size_t details_max_offset;

    char *command;
    CommandHistory history;
    uint64_t number;
    char help_query[96];
    size_t help_selection;

    bool windows_synced;

    bool quit_requested;

    bool show_marker_delta;
    uint64_t marker_delta;
    bool show_clip_exported;
    uint64_t clip_instructions;
    ErrorKind error;
    const char *copy_notice;
    char *recent_paths[RECENT_LIMIT];
    size_t recent_count;
    size_t recent_selected;
    bool showing_recent;
    bool persist_recent;
    uint64_t *active_ids;
    size_t active_count;
    size_t active_selected;
    uint64_t active_cycle;
    const char *status_notice;
    InstructionComparison comparison;
};

typedef struct ApplicationData_s ApplicationData;

ErrorKind open_instruction_comparison(ApplicationData *app, uint64_t other);
bool new_window(ApplicationData *app_data);

void init_application(ApplicationData *app_data);

void main_loop(ApplicationData *app_data);

void render_status_bar(ApplicationData *app_data);

void render(ApplicationData *app_data);

void render_window(ApplicationData *app_data, WindowData *win_data);

ErrorKind open_instruction_details(ApplicationData *app_data);
void load_recent_traces(ApplicationData *app_data);
void record_recent_trace(ApplicationData *app_data, const char *path);
void free_recent_traces(ApplicationData *app_data);
void render_recent_traces(ApplicationData *app_data);
void recent_trace_input(ApplicationData *app_data, int ch);
Instruction *instruction_at(WindowData *win_data, uint64_t index);
bool filtered_instruction(WindowData *win_data, uint64_t *index, bool forward);
void clear_instruction_filter(WindowData *win);
void render_active_at(ApplicationData *app_data);
void active_at_input(ApplicationData *app_data, int ch);

void move_visible_instruction(WindowData *win_data, bool forward, uint64_t count);
bool jump_flush_burst(WindowData *win_data, bool forward);

void scroll_instruction_rows(WindowData *win_data, bool forward, uint64_t count,
                             bool show_empty_rows);

void align_windows(WindowData *first, uint64_t first_cycle,
                   WindowData *second, uint64_t second_cycle);
void unalign_window(WindowData *window);

void clear_lane_sources(WindowData *win_data);

void print_instruction(ApplicationData *app_data, WindowData *win_data, Configuration *config, Instruction *inst, uint64_t y, uint64_t *first_cycle, uint64_t index);

void get_window_data(WindowData *win_data, ApplicationData *app_data);
uint64_t visible_cycle_columns(const WindowData *win_data, const Configuration *config);

void open_menu(ApplicationData *app_data);

void close_window(WindowData *win_data);

void close_application(ApplicationData *app_data);

void close_panel(ApplicationData *app_data, uint64_t panel_id);

void close_all_panels(ApplicationData *app_data);

void set_color(ApplicationData *app_data, uint64_t index, short fg, short bg, bool bold);

void apply_colors(ApplicationData *app_data);

void enable_colors_app(ApplicationData *app_data, uint64_t index);

void disable_colors_app(ApplicationData *app_data, uint64_t index);

void enable_colors_win(ApplicationData *app_data, WindowData *win_data, uint64_t index);

void disable_colors_win(ApplicationData *app_data, WindowData *win_data, uint64_t index);

#endif
