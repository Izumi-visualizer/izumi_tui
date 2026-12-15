#include <locale.h>
#include <izumi/parser.h>
#include <limits.h>

#include "test.h"
#include "window.h"
#include "interact.h"
#include "autocomplete.h"
#include "clip.h"

static FILE *input, *output;
static SCREEN *screen;

static void begin_screen(void) {
    input = tmpfile();
    output = tmpfile();
    CHECK(input != NULL && output != NULL);
    screen = newterm("xterm", output, input);
    CHECK(screen != NULL);
    set_term(screen);
    CHECK(resizeterm(30, 100) == OK);
    start_color();
}

static void cleanup_app(ApplicationData *app) {
    close_all_panels(app);
    free(app->command);
    app->command = NULL;
    free_command_history(&app->history);
}

static void type_command(ApplicationData *app, const char *text) {
    parse_input(app, ':');
    for (const char *ch = text; *ch != '\0'; ++ch) parse_input(app, *ch);
}

static void command_history(void) {
    ApplicationData app = {0};
    type_command(&app, "");
    parse_input(&app, KEY_UP);
    parse_input(&app, KEY_DOWN);
    parse_input(&app, '\n');
    type_command(&app, "  ");
    parse_input(&app, '\n');
    CHECK(app.history.count == 0);

    type_command(&app, "set stage_width 2");
    parse_input(&app, '\n');
    type_command(&app, "set stage_width 3");
    parse_input(&app, '\n');
    type_command(&app, "set stage_width 3");
    parse_input(&app, '\n');
    CHECK(app.history.count == 2 && app.config.stage_width == 3);

    type_command(&app, "draft");
    parse_input(&app, KEY_UP);
    CHECK(strcmp(app.command, "set stage_width 3") == 0);
    parse_input(&app, KEY_UP);
    parse_input(&app, KEY_UP);
    CHECK(strcmp(app.command, "set stage_width 2") == 0);
    parse_input(&app, KEY_BACKSPACE);
    parse_input(&app, '9');
    parse_input(&app, KEY_DOWN);
    CHECK(strcmp(app.command, "set stage_width 3") == 0);
    parse_input(&app, KEY_DOWN);
    parse_input(&app, KEY_DOWN);
    CHECK(strcmp(app.command, "draft") == 0);
    parse_input(&app, KEY_UP);
    parse_input(&app, KEY_UP);
    CHECK(strcmp(app.command, "set stage_width 2") == 0);
    parse_input(&app, KEY_ENTER);
    CHECK(app.config.stage_width == 2 && app.history.count == 3);

    type_command(&app, "cancelled");
    parse_input(&app, KEY_UP);
    parse_input(&app, 27);
    CHECK(app.mode == NORMAL && app.history.count == 3 && app.history.draft == NULL);
    for (unsigned i = 0; i <= COMMAND_HISTORY_LIMIT; ++i) {
        char text[32];
        snprintf(text, sizeof(text), "set stage_width %u", i);
        type_command(&app, text);
        parse_input(&app, '\n');
    }
    CHECK(app.history.count == COMMAND_HISTORY_LIMIT);
    CHECK(strcmp(app.history.entries[0], "set stage_width 1") == 0);
    cleanup_app(&app);
}

static void panel_lifecycle(void) {
    ApplicationData app = {0};
    new_window(&app);
    new_window(&app);
    CHECK(app.windows_qtty == 2 && app.window_focused == 1);
    CHECK(app.windows[0]->height == 29 && app.windows[1]->height == 15);
    close_panel(&app, 0);
    CHECK(app.windows_qtty == 1 && app.window_focused == 0 && app.windows[0]->index == 0);
    new_window(&app);
    app.window_focused = 0;
    close_panel(&app, 0);
    CHECK(app.windows_qtty == 1 && app.window_focused == 0);
    CHECK(command(&app, "closepanel 9") == ERROR_IDX_BIGGER);
    CHECK(command(&app, "closepanel 0 1") == ERROR_WRONG_AMOUNT_ARGS);
    CHECK(command(&app, "closepanel") == NO_ERROR);
    CHECK(app.windows_qtty == 0 && app.windows == NULL && app.window_focused == 0);
    CHECK(command(&app, "closepanel") == ERROR_NO_WINDOW);
    new_window(&app);
    new_window(&app);
    // Close the focused last panel while an earlier panel remains.
    close_panel(&app, 1);
    CHECK(app.windows_qtty == 1 && app.window_focused == 0);
    close_all_panels(&app);
    new_window(&app);
    new_window(&app);
    close_all_panels(&app);
    CHECK(app.window_focused == 0 && app.windows_qtty == 0);
    cleanup_app(&app);
}

static void populate(WindowData *win) {
    get_instruction(win->tables_array, 0);
    line_of_data(win->tables_array, "L\t0\t0\t0x10: add a0");
    new_stage(win->tables_array, 10, "S\t0\t0\tF");
    new_stage(win->tables_array, 10, "S\t0\t7\tstall");
    retire_instruction(win->tables_array, 13, "R\t0\t0\t0");
    get_instruction(win->tables_array, 256);
    line_of_data(win->tables_array, "L\t256\t0\t0x20: add a1");
    new_stage(win->tables_array, 12, "S\t256\t0\tX");
    retire_instruction(win->tables_array, 14, "R\t256\t0\t1");
    get_instruction(win->tables_array, 1025);
    new_stage(win->tables_array, 14, "S\t1025\t0\tExecute");
}

static void stall_stage_colors(void) {
    ApplicationData app = {.config = {.bar_offset = 32, .stage_width = 3}};
    new_window(&app);
    WindowData *win = app.windows[0];
    Instruction *inst = get_instruction(win->tables_array, 0);
    CHECK(command(&app, "set color stall black white") == NO_ERROR);
    CHECK(command(&app, "set color stage_1 black blue") == NO_ERROR);
    new_stage(win->tables_array, 10, "S\t0\t0\tF");
    new_stage(win->tables_array, 10, "S\t0\t7\tWait");
    new_stage(win->tables_array, 15, "S\t0\t0\tStL: memory");
    retire_instruction(win->tables_array, 18, "R\t0\t0\t0");
    uint64_t cycle = 10;
    print_instruction(&app, win, &app.config, inst, 1, &cycle, 0);
    CHECK(PAIR_NUMBER(mvwinch(win->win, 2, 33)) == COLOR_STAGES + 1);
    CHECK(PAIR_NUMBER(mvwinch(win->win, 3, 33)) == COLOR_STALL + 1);
    CHECK(PAIR_NUMBER(mvwinch(win->win, 3, 35)) == COLOR_STALL + 1);
    CHECK(PAIR_NUMBER(mvwinch(win->win, 2, 53)) == COLOR_STAGES + 3);

    win->first_subrow = 2;
    CHECK(command(&app, "set show_stalls off") == NO_ERROR);
    CHECK(win->first_subrow == 0 && win->first_instruction == 0);
    render_window(&app, win);
    CHECK((mvwinch(win->win, 2, 33) & A_CHARTEXT) == 'F');
    CHECK((mvwinch(win->win, 3, 33) & A_CHARTEXT) == ' ');
    CHECK(inst->qtty_stages == 3);
    CHECK(new_window(&app));
    CHECK(!app.windows[1]->hide_stalls && win->hide_stalls);
    app.window_focused = 0;
    CHECK(command(&app, "set show_stalls on") == NO_ERROR);
    render_window(&app, win);
    CHECK((mvwinch(win->win, 3, 33) & A_CHARTEXT) == 'W');
    win->first_subrow = 1;
    CHECK(command(&app, "set show_stalls on") == NO_ERROR && win->first_subrow == 1);
    cleanup_app(&app);
}

static void navigation_and_input(void) {
    ApplicationData app = {.config = {.show_empty_rows = false}};
    new_window(&app);
    WindowData *win = app.windows[0];
    populate(win);
    move_visible_instruction(win, true, 1);
    CHECK(win->first_instruction == 256);
    move_visible_instruction(win, true, UINT64_MAX);
    CHECK(win->first_instruction == 1025);
    move_visible_instruction(win, false, 1);
    CHECK(win->first_instruction == 256);
    move_visible_instruction(win, false, UINT64_MAX);
    CHECK(win->first_instruction == 0);
    scroll_instruction_rows(win, true, 1, false);
    CHECK(win->first_instruction == 0 && win->first_subrow == 1);
    scroll_instruction_rows(win, true, 2, false);
    CHECK(win->first_instruction == 256 && win->first_subrow == 0);
    scroll_instruction_rows(win, false, 1, false);
    CHECK(win->first_instruction == 0 && win->first_subrow == 2);
    win->first_instruction = 0;
    win->first_subrow = 0;
    CHECK(parse_input(&app, '2') && parse_input(&app, 'j'));
    CHECK(win->first_instruction == 1025 && app.number == 0);
    parse_input(&app, 'k');
    CHECK(win->first_instruction == 256);
    app.config.show_empty_rows = true;
    win->first_instruction = UINT64_MAX - 1;
    app.number = 10;
    parse_input(&app, 'j');
    CHECK(win->first_instruction == UINT64_MAX);
    app.number = UINT64_MAX;
    parse_input(&app, 'k');
    CHECK(win->first_instruction == 0);
    app.number = UINT64_MAX / 10;
    parse_input(&app, '9');
    CHECK(app.number == UINT64_MAX);
    parse_input(&app, ':');
    CHECK(app.mode == COMMAND && strcmp(app.command, "") == 0);
    parse_input(&app, 'q');
    parse_input(&app, KEY_LEFT);
    parse_input(&app, ERR);
    CHECK(strcmp(app.command, "q") == 0);
    parse_input(&app, 127);
    CHECK(strcmp(app.command, "") == 0);
    parse_input(&app, KEY_BACKSPACE);
    parse_input(&app, 'q');
    parse_input(&app, '\n');
    CHECK(app.quit_requested && app.mode == NORMAL && app.error == NO_ERROR);
    parse_input(&app, ':');
    parse_input(&app, 27);
    CHECK(app.mode == NORMAL);
    win->first_instruction = 0;
    app.config.show_empty_rows = false;
    parse_input(&app, 'J');
    CHECK(win->first_subrow == 1);
    parse_input(&app, 'K');
    CHECK(win->first_subrow == 0);
    parse_input(&app, KEY_NPAGE);
    parse_input(&app, KEY_PPAGE);
    parse_input(&app, KEY_UP);
    parse_input(&app, KEY_DOWN);
    parse_input(&app, 'n');
    CHECK(app.error == ERROR_NO_RESULT);
    parse_input(&app, 'N');
    CHECK(app.error == ERROR_NO_RESULT);
    parse_input(&app, ':');
    const char *partial = "set show_empty_rows of";
    for (const char *p = partial; *p; ++p) parse_input(&app, *p);
    parse_input(&app, '\t');
    CHECK(strcmp(app.command, "set show_empty_rows off") == 0);
    parse_input(&app, KEY_ENTER);
    CHECK(app.mode == NORMAL && !app.config.show_empty_rows);
    new_window(&app);
    app.window_focused = 0;
    app.windows_synced = true;
    app.config.show_empty_rows = true;
    win->first_instruction = 0;
    parse_input(&app, 'j');
    CHECK(win->first_instruction == 1 && app.windows[1]->first_instruction == 1);
    uint64_t before = win->first_instruction;
    parse_input(&app, KEY_RESIZE);
    CHECK(win->first_instruction == before);
    cleanup_app(&app);
}

static void searches_and_trace_commands(void) {
    ApplicationData app = {0};
    new_window(&app);
    WindowData *win = app.windows[0];
    CHECK(command(&app, "attach missing") == ERROR_NO_TRACE_OPEN);
    CHECK(command(&app, "next") == ERROR_NO_RESULT);
    CHECK(command(&app, "prev") == ERROR_NO_RESULT);
    populate(win);
    CHECK(command(&app, "findinst add") == NO_ERROR && win->first_instruction == 0);
    CHECK(command(&app, "findinst add") == NO_ERROR);
    CHECK(command(&app, "next") == NO_ERROR && win->first_instruction == 256);
    CHECK(command(&app, "next") == ERROR_NO_RESULT);
    CHECK(command(&app, "prev") == NO_ERROR && win->first_instruction == 0);
    CHECK(command(&app, "prev") == ERROR_NO_RESULT);
    CHECK(command(&app, "findpc 0x0000000000000020") == NO_ERROR && win->first_instruction == 256);
    CHECK(command(&app, "findinst absent") == ERROR_NO_RESULT);
    new_window(&app);
    CHECK(command(&app, "panelcmd k") == NO_ERROR && app.window_focused == 0);
    CHECK(command(&app, "panelcmd j") == NO_ERROR && app.window_focused == 1);
    char *path = trace_file("Kanata\t0004\nI\t0\t0\t0\nS\t0\t1\tF\nC\t1\nR\t0\t0\t0\n");
    char text[256];
    snprintf(text, sizeof(text), "open %s", path);
    CHECK(command(&app, text) == NO_ERROR && app.windows[1]->filename != NULL);
    snprintf(text, sizeof(text), "attach %s", path);
    CHECK(command(&app, text) == NO_ERROR && app.windows[1]->lane_sources_amount == 1);
    CHECK(get_instruction(app.windows[1]->tables_array, 0)->qtty_stages == 2);
    WindowData *focused = app.windows[1];
    char *bad = trace_file("I\t0\t0\t0\nC\tbroken\n");
    focused->first_subrow = 1;
    focused->first_instruction = 1025;
    focused->first_cycle = 100;
    focused->last_search.pattern = strdup("old search");
    char *filename = focused->filename;
    snprintf(text, sizeof(text), "open %s", bad);
    CHECK(command(&app, text) == ERROR_TRACE_READ);
    snprintf(text, sizeof(text), "attach %s", bad);
    CHECK(command(&app, text) == ERROR_TRACE_READ);
    CHECK(focused->filename == filename && focused->lane_sources_amount == 1);
    CHECK(focused->first_subrow == 1 && focused->first_instruction == 1025);
    CHECK(focused->first_cycle == 100 && strcmp(focused->last_search.pattern, "old search") == 0);
    CHECK(get_instruction(focused->tables_array, 0)->qtty_stages == 2);
    remove_trace(bad);
    snprintf(text, sizeof(text), "open %s", path);
    CHECK(command(&app, text) == NO_ERROR && app.windows[1]->lane_sources_amount == 0);
    CHECK(focused->first_subrow == 0 && focused->first_instruction == 0);
    CHECK(focused->first_cycle == 0 && focused->last_search.pattern == NULL);
    CHECK(command(&app, "open /izumi-missing-test-path") == ERROR_FILE_NOT_EXISTS);
    CHECK(command(&app, "open .") == ERROR_NOT_A_FILE);
    CHECK(command(&app, "attach .") == ERROR_NOT_A_FILE);
    CHECK(command(&app, "attach /izumi-missing-test-path") == ERROR_FILE_NOT_EXISTS);
    app.windows[1]->first_instruction = 1025;
    CHECK(command(&app, "gotocycle 100") == NO_ERROR);
    app.windows[1]->last_search.pattern = strdup("old search");
    snprintf(text, sizeof(text), "open %s", path);
    CHECK(command(&app, text) == NO_ERROR && app.windows[1]->first_instruction == 0);
    CHECK(app.windows[1]->first_cycle == 0 && !app.windows[1]->cycle_pinned &&
          app.windows[1]->last_search.pattern == NULL);
    CHECK(command(&app, "set color text red blue bold") == NO_ERROR);
    short fg, bg;
    CHECK(pair_content(COLOR_TEXT + 1, &fg, &bg) == OK && fg == COLOR_RED && bg == COLOR_BLUE);
    CHECK(app.config.colors[COLOR_TEXT].fg == COLOR_RED && app.config.colors[COLOR_TEXT].bg == COLOR_BLUE);
    CHECK(command(&app, "set color text bogus blue") == ERROR_WRONG_ARGS);
    CHECK(command(&app, "set color unknown red blue") == ERROR_WRONG_ARGS);
    CHECK(command(&app, "set color text red blue invalid") == ERROR_WRONG_ARGS);
    CHECK(command(&app, "set color text red cyan") == NO_ERROR);
    CHECK(pair_content(COLOR_TEXT + 1, &fg, &bg) == OK && bg == COLOR_CYAN);
    CHECK(command(&app, "set color text red magenta") == NO_ERROR);
    CHECK(pair_content(COLOR_TEXT + 1, &fg, &bg) == OK && bg == COLOR_MAGENTA);
    CHECK(command(&app, "set color text red bogus") == ERROR_WRONG_ARGS);
    remove_trace(path);
    cleanup_app(&app);
}

static char cell(WindowData *win, int y, int x) {
    return (char)(mvwinch(win->win, y, x) & A_CHARTEXT);
}

static void horizontal_navigation(void) {
    ApplicationData app = {.config = {.bar_offset = 32, .stage_width = 3,
                                      .show_empty_rows = false}};
    CHECK(command(&app, "gotocycle 10") == ERROR_NO_WINDOW);
    CHECK(command(&app, "autocycle") == ERROR_NO_WINDOW);
    new_window(&app);
    WindowData *win = app.windows[0];
    populate(win);
    render(&app);
    CHECK(win->first_cycle == 10 && !win->cycle_pinned);

    win->first_subrow = 1;
    CHECK(parse_input(&app, KEY_RIGHT));
    render(&app);
    CHECK(win->cycle_pinned && win->first_cycle == 11);
    CHECK(win->first_instruction == 0 && win->first_subrow == 1);
    CHECK(cell(win, 1, 33) == 'F');  // Stage began at 10 and extends into the view.
    CHECK(cell(win, 4, 37) == 'X' && cell(win, 4, 43) == 'X'); // Name and flush.
    CHECK(resizeterm(30, 60) == OK);
    render(&app);
    CHECK(win->first_cycle == 11);
    CHECK(parse_input(&app, KEY_LEFT));
    CHECK(win->first_cycle == 10);
    CHECK(parse_input(&app, 'H'));
    CHECK(win->first_cycle == 3); // Seven cycle columns at this width.
    CHECK(parse_input(&app, '2') && parse_input(&app, 'L'));
    CHECK(win->first_cycle == 17);
    CHECK(parse_input(&app, '5') && parse_input(&app, '0') && parse_input(&app, 'l'));
    CHECK(win->first_cycle == 67 && app.number == 0);
    CHECK(parse_input(&app, 'k'));
    CHECK(win->first_cycle == 67 && win->first_subrow == 0);

    CHECK(command(&app, "gotocycle -1") == ERROR_WRONG_ARGS && win->first_cycle == 67);
    CHECK(command(&app, "gotocycle 18446744073709551614") == NO_ERROR);
    CHECK(parse_input(&app, '2') && parse_input(&app, 'l'));
    CHECK(win->first_cycle == UINT64_MAX);
    CHECK(command(&app, "ctime 18446744073709551615") == NO_ERROR);
    Instruction *inst = get_instruction(win->tables_array, 0);
    inst->stages[0].cycle = UINT64_MAX;
    render(&app);
    CHECK(win->first_cycle == UINT64_MAX && cell(win, 2, 33) == 'F');
    inst->stages[0].cycle = 10;
    CHECK(parse_input(&app, 'h') && win->first_cycle == UINT64_MAX-1);
    CHECK(command(&app, "autocycle") == NO_ERROR);
    render(&app);
    CHECK(win->first_cycle == 10 && !win->cycle_pinned);

    new_window(&app);
    WindowData *other = app.windows[1];
    CHECK(command(&app, "gotocycle 0") == NO_ERROR && win->first_cycle == 10);
    CHECK(parse_input(&app, 'h') && other->first_cycle == 0);
    CHECK(parse_input(&app, 'l') && other->first_cycle == 1 && win->first_cycle == 10);
    CHECK(command(&app, "panelsync") == NO_ERROR);
    CHECK(parse_input(&app, 'l') && other->first_cycle == 2 && win->first_cycle == 11);
    app.config.bar_offset = 100;
    CHECK(parse_input(&app, 'L') && other->first_cycle == 2 && win->first_cycle == 11);

    CHECK(resizeterm(30, 100) == OK);
    cleanup_app(&app);
}

static void check_source_line(int row, const char *expected) {
    char text[100];
    CHECK(mvinnstr(row, 0, text, (int)strlen(expected)) != ERR);
    CHECK(strcmp(text, expected) == 0);
}

static void trace_sources(void) {
    ApplicationData app = {.config = {.bar_offset = 32, .stage_width = 3,
                                      .show_empty_rows = true}, .error = NO_ERROR};
    CHECK(command(&app, "sources") == ERROR_NO_WINDOW);
    new_window(&app);
    CHECK(command(&app, "sources") == ERROR_NO_TRACE_OPEN);
    WindowData *win = app.windows[0];
    char *primary = trace_file("Kanata\t0004\nC\t10\nI\t0\t0\t0\nL\t0\t0\t0x10: nop\n"
                               "S\t0\t0\tF\nC\t2\nR\t0\t0\t0\n");
    char *attachment = trace_file("Kanata\t0004\nI\t0\t0\t0\nS\t0\t0\tM\nS\t0\t2\tB\n"
                                  "C\t2\nR\t0\t0\t0\nI\t256\t256\t0\nL\t256\t0\t0x20: other\n"
                                  "S\t256\t0\tM\nC\t2\nR\t256\t256\t0\n");
    char text[256];
    snprintf(text, sizeof(text), "open %s", primary);
    CHECK(command(&app, text) == NO_ERROR);
    snprintf(text, sizeof(text), "attach %s", attachment);
    CHECK(command(&app, text) == NO_ERROR);
    CHECK(command(&app, text) == NO_ERROR);
    render(&app);
    CHECK(win->first_cycle == 0 && cell(win, 3, 33) == 'M');
    CHECK(cell(win, 5, 33) == 'M');
    CHECK(parse_input(&app, ':'));
    for (const char *key = "sources"; *key; ++key) CHECK(parse_input(&app, *key));
    CHECK(parse_input(&app, '\n') && app.mode == SOURCES);
    render(&app);
    check_source_line(0, "Trace sources");
    check_source_line(1, "> 0 [primary]");
    check_source_line(2, "  1 [shown]");
    render_status_bar(&app);
    check_source_line(29, "Up/Down: select");
    CHECK(parse_input(&app, KEY_UP) && app.source_selected == 0);
    CHECK(parse_input(&app, ' ') && !win->lane_sources[0].hidden);
    CHECK(parse_input(&app, KEY_DOWN) && app.source_selected == 1);
    CHECK(parse_input(&app, ' ') && win->lane_sources[0].hidden);
    render(&app);
    check_source_line(2, "> 1 [hidden]");
    CHECK(parse_input(&app, KEY_DOWN) && app.source_selected == 2);
    CHECK(parse_input(&app, KEY_DOWN) && app.source_selected == 2);
    CHECK(resizeterm(2, 45) == OK);
    render(&app);
    check_source_line(1, "> 2 [shown]");
    CHECK(resizeterm(1, 45) == OK);
    render(&app);
    check_source_line(0, "> 2 [shown]");
    CHECK(resizeterm(30, 100) == OK);
    CHECK(parse_input(&app, 27) && app.mode == NORMAL);
    render(&app);
    CHECK(win->first_instruction == 0 && win->first_cycle == 0);
    CHECK(cell(win, 3, 33) == 'M' && cell(win, 5, 33) != 'M');

    CHECK(command(&app, "sources") == NO_ERROR);
    CHECK(parse_input(&app, KEY_DOWN) && parse_input(&app, KEY_DOWN));
    CHECK(parse_input(&app, ' ') && parse_input(&app, 27));
    win->first_subrow = 3; // This offset was valid before the lane rows collapsed.
    render(&app);
    CHECK(win->first_instruction == 0 && win->first_subrow == 0 && win->first_cycle == 10);
    CHECK(cell(win, 2, 33) == 'F');
    uint64_t cycle = UINT64_MAX;
    print_instruction(&app, win, &app.config, get_instruction(win->tables_array, 0), 1, &cycle, 0);
    CHECK(cycle == 10);
    CHECK(parse_input(&app, 'J') && win->first_subrow == 1);
    CHECK(parse_input(&app, 'J') && win->first_instruction == 1);
    CHECK(command(&app, "set show_empty_rows off") == NO_ERROR);
    CHECK(command(&app, "findinst other") == NO_ERROR && win->first_instruction == 256);
    render(&app);
    CHECK(win->first_instruction == 256 && cell(win, 2, 33) == ' ');
    CHECK(parse_input(&app, 'k') && win->first_instruction == 0);
    CHECK(command(&app, "findinst nop") == NO_ERROR);

    new_window(&app);
    snprintf(text, sizeof(text), "open %s", primary);
    CHECK(command(&app, text) == NO_ERROR);
    snprintf(text, sizeof(text), "attach %s", attachment);
    CHECK(command(&app, text) == NO_ERROR && !app.windows[1]->lane_sources[0].hidden);
    CHECK(command(&app, "sources") == NO_ERROR);
    CHECK(command(&app, "closepanel") == NO_ERROR && app.mode == NORMAL);
    CHECK(win->lane_sources[0].hidden && win->lane_sources[1].hidden);
    CHECK(command(&app, "sources") == NO_ERROR);
    CHECK(parse_input(&app, KEY_DOWN) && parse_input(&app, ' ') && parse_input(&app, 27));
    render(&app);
    CHECK(cell(win, 3, 33) == 'M');
    snprintf(text, sizeof(text), "open %s", primary);
    CHECK(command(&app, text) == NO_ERROR && win->lane_sources_amount == 0);
    CHECK(command(&app, "sources") == NO_ERROR);
    render(&app);
    check_source_line(1, "> 0 [primary]");
    CHECK(parse_input(&app, KEY_DOWN) && app.source_selected == 0);
    cleanup_app(&app);
    CHECK(app.mode == NORMAL);
    remove_trace(attachment);
    remove_trace(primary);
}

static chtype highlight_at(WindowData *win, int row, int col) {
    return mvwinch(win->win, row, col) & (A_UNDERLINE | A_REVERSE);
}

static void search_highlights(void) {
    ApplicationData app = {.config = {.bar_offset = 32, .stage_width = 3}, .error = NO_ERROR};
    CHECK(command(&app, "nohighlight") == ERROR_NO_WINDOW);
    new_window(&app);
    WindowData *win = app.windows[0];
    populate(win);
    get_instruction(win->tables_array, 1);
    line_of_data(win->tables_array, "L\t1\t0\t0x11: sub a1");
    new_stage(win->tables_array, 10, "S\t1\t0\tF");
    get_instruction(win->tables_array, 2);
    line_of_data(win->tables_array, "L\t2\t0\t0x10: sub a2");
    new_stage(win->tables_array, 11, "S\t2\t0\tF");
    get_instruction(win->tables_array, 3);
    line_of_data(win->tables_array, "L\t3\t0\t0x13: add a3");
    new_stage(win->tables_array, 12, "S\t3\t0\tF");
    CHECK(command(&app, "findinst add") == NO_ERROR);
    render(&app);
    CHECK(highlight_at(win, 1, 1) == A_REVERSE);
    CHECK(highlight_at(win, 3, 10) == A_REVERSE); // The last lane subrow.
    CHECK(highlight_at(win, 2, 33) == 0); // Stage styling is unchanged.
    CHECK(highlight_at(win, 4, 1) == 0 && highlight_at(win, 6, 1) == 0);
    CHECK(highlight_at(win, 8, 1) == A_UNDERLINE && highlight_at(win, 10, 1) == A_UNDERLINE);
    CHECK(highlight_at(win, 12, 1) == 0); // No label/match in the last table.
    CHECK(parse_input(&app, 'J') && win->first_subrow == 1);
    render(&app);
    CHECK(highlight_at(win, 1, 1) == A_REVERSE);
    CHECK(parse_input(&app, 'n') && win->first_instruction == 3 && win->first_subrow == 0);
    render(&app);
    CHECK(highlight_at(win, 1, 1) == A_REVERSE && highlight_at(win, 3, 1) == A_UNDERLINE);
    CHECK(parse_input(&app, 'N') && win->first_instruction == 0);
    CHECK(command(&app, "findinst absent") == ERROR_NO_RESULT);
    render(&app);
    CHECK(highlight_at(win, 1, 1) == A_REVERSE && highlight_at(win, 8, 1) == A_UNDERLINE);

    new_window(&app);
    populate(app.windows[1]);
    CHECK(command(&app, "findinst add") == NO_ERROR);
    render(&app);
    CHECK(highlight_at(app.windows[1], 1, 1) == A_REVERSE);
    CHECK(command(&app, "panelcmd k") == NO_ERROR);
    CHECK(command(&app, "nohighlight") == NO_ERROR);
    CHECK(parse_input(&app, 'n') && win->first_instruction == 3);
    render(&app);
    CHECK(highlight_at(win, 1, 1) == A_REVERSE && highlight_at(win, 3, 1) == 0);
    CHECK(highlight_at(app.windows[1], 1, 1) == A_REVERSE);
    CHECK(parse_input(&app, 'N') && win->first_instruction == 0);
    CHECK(command(&app, "findpc 0x0000000000000010") == NO_ERROR);
    render(&app);
    CHECK(highlight_at(win, 1, 1) == A_REVERSE && highlight_at(win, 6, 1) == A_UNDERLINE);
    CHECK(highlight_at(win, 8, 1) == 0 && highlight_at(win, 10, 1) == 0);

    char *path = trace_file("Kanata\t0004\nI\t0\t0\t0\nL\t0\t0\t0x10: add a0\n"
                            "S\t0\t0\tF\nC\t2\nR\t0\t0\t0\n");
    char text[256];
    snprintf(text, sizeof(text), "open %s", path);
    CHECK(command(&app, text) == NO_ERROR);
    render(&app);
    CHECK(highlight_at(win, 1, 1) == A_REVERSE && command(&app, "next") == ERROR_NO_RESULT);
    cleanup_app(&app);
    remove_trace(path);
}

static void rendering_and_resize(void) {
    ApplicationData app = {.config = {.bar_offset = 32, .stage_width = 3, .show_empty_rows = false},
                           .error = NO_ERROR};
    new_window(&app);
    WindowData *win = app.windows[0];
    populate(win);
    win->filename = strdup("primary.log");
    render(&app);
    CHECK(win->first_cycle == 10);
    CHECK(cell(win, 2, 33) == 'F');
    CHECK(cell(win, 3, 33) == 's');
    CHECK(cell(win, 5, 41) == 'X');
    /* Attached traces sharing a numeric lane retain their own labelled row. */
    Instruction *inst = get_instruction(win->tables_array, 0);
    inst->stages[1].source = 1;
    win->lane_sources = malloc(sizeof(*win->lane_sources));
    win->lane_sources[0] = (TraceSource){.name = strdup("fpu.log")};
    win->lane_sources_amount = 1;
    render(&app);
    char label[32];
    CHECK(mvwinnstr(win->win, 3, 1, label, 20) != ERR);
    CHECK(strstr(label, "fpu.log:7") != NULL);
    inst->stages[1].source = 3;
    render(&app);
    CHECK(mvwinnstr(win->win, 3, 1, label, 20) != ERR);
    CHECK(strstr(label, "src3:7") != NULL);
    inst->stages[1].source = 0;
    CHECK(command(&app, "ctime 12") == NO_ERROR);
    render(&app);
    app.mode = COMMAND;
    free(app.command);
    app.command = strdup("panelcmd ");
    render_status_bar(&app);
    CHECK(resizeterm(12, 60) == OK);
    render(&app);
    CHECK(win->height == 11 && win->width == 60);
    CHECK(cell(win, 2, 33) == 'F');
    /* A stage starting before the horizontal viewport still intersects it. */
    uint64_t origin = 11;
    werase(win->win);
    print_instruction(&app, win, &app.config, NULL, 1, &origin, 0);
    CHECK(origin == 11);
    print_instruction(&app, win, &app.config, inst, 1, &origin, 0);
    CHECK(origin == 10);
    app.config.bar_offset = UINT64_MAX;
    app.config.stage_width = UINT64_MAX;
    render(&app);
    CHECK(resizeterm(2, 10) == OK);
    render(&app);
    for (unsigned i = 0; i < 5; ++i) new_window(&app);
    render(&app);
    for (uint64_t i = 0; i < app.windows_qtty; ++i) {
        CHECK(app.windows[i]->win != NULL);
        CHECK(app.windows[i]->height == (i == app.window_focused ? 1 : 0));
    }
    CHECK(resizeterm(30, 100) == OK);
    cleanup_app(&app);
}

static void rendering_and_navigation_edges(void) {
    ApplicationData app = {.config = {.bar_offset = 32, .stage_width = 3,
                                       .show_empty_rows = false}, .error = NO_ERROR};
    new_window(&app);
    WindowData *win = app.windows[0];
    move_visible_instruction(win, true, 1);
    CHECK(win->first_instruction == 0);
    populate(win);
    win->first_instruction = UINT64_MAX;
    move_visible_instruction(win, false, 0);
    CHECK(win->first_instruction == 1025);
    win->first_instruction = 1;
    win->first_subrow = 1;
    render_window(&app, win);
    CHECK(win->first_instruction == 256 && win->first_subrow == 0);
    app.error = ERROR_NO_RESULT;
    render_status_bar(&app);
    CHECK(app.error == NO_ERROR);
    char text[40];
    CHECK(mvinnstr(getmaxy(stdscr)-1, 10, text, 30) != ERR);
    CHECK(strstr(text, "No result") != NULL);

    Instruction *inst = get_instruction(win->tables_array, 0);
    free(inst->instruction);
    inst->instruction = NULL;
    win->first_instruction = 0;
    render_window(&app, win);
    CHECK(mvwinnstr(win->win, 1, 1, text, 30) != ERR);
    CHECK(strstr(text, "0x0000000000000010") != NULL);
    free(inst->mem_addr);
    inst->mem_addr = NULL;
    inst->instruction = strdup("label without PC");
    render_window(&app, win);
    CHECK(mvwinnstr(win->win, 1, 1, text, 30) != ERR);
    CHECK(strstr(text, "label without PC") != NULL);
    win->first_subrow = 2;
    render_window(&app, win);
    CHECK(cell(win, 1, 33) == 's');
    win->first_subrow = 0;
    // Stages outside the panel's horizontal range must not paint any cells.
    inst->stages[1].cycle = 1000;
    render_window(&app, win);
    CHECK(cell(win, 3, 33) == ' ');
    cleanup_app(&app);
}

static void title(WindowData *win, char *text, int length) {
    CHECK(mvwinnstr(win->win, 0, 1, text, length) != ERR);
}

static void marker_delta(void) {
    ApplicationData app = {.error = NO_ERROR};
    CHECK(command(&app, "markerdelta 0 1") == ERROR_NO_WINDOW);
    new_window(&app);
    new_window(&app);
    CHECK(command(&app, "createmarker 0") == NO_ERROR);
    CHECK(command(&app, "cmark 18446744073709551615") == NO_ERROR);
    CHECK(command(&app, "markerdelta 0") == ERROR_WRONG_AMOUNT_ARGS);
    CHECK(command(&app, "markerdelta -1 0") == ERROR_WRONG_ARGS);
    CHECK(command(&app, "markerdelta 0 x") == ERROR_WRONG_ARGS);
    CHECK(command(&app, "markerdelta 2 0") == ERROR_IDX_BIGGER);
    CHECK(command(&app, "markerdelta 0 2") == ERROR_IDX_BIGGER);
    CHECK(command(&app, "markerdelta 0 1") == NO_ERROR && app.marker_delta == UINT64_MAX);
    CHECK(command(&app, "markerdelta 1 0") == NO_ERROR && app.marker_delta == UINT64_MAX);
    render_status_bar(&app);
    char text[48];
    CHECK(mvinnstr(getmaxy(stdscr)-1, 10, text, 40) != ERR);
    CHECK(strstr(text, "Delta: 18446744073709551615 cycles") != NULL);
    CHECK(!app.show_marker_delta);
    CHECK(command(&app, "markerdelta 1 1") == NO_ERROR && app.marker_delta == 0);
    app.window_focused = 0;
    CHECK(command(&app, "markerdelta 0 1") == ERROR_IDX_BIGGER);
    cleanup_app(&app);
}

static void saved_sessions(void) {
    char tmp[] = "izumi-session-test-XXXXXX";
    CHECK(mkdtemp(tmp) != NULL);
    char primary[128], attached[128], session[128], subdir[128], text[350];
    snprintf(subdir, sizeof(subdir), "%s/workspace", tmp);
    CHECK(mkdir(subdir, 0700) == 0);
    snprintf(primary, sizeof(primary), "%s/workspace/core trace", tmp);
    snprintf(attached, sizeof(attached), "%s/workspace/attached trace", tmp);
    snprintf(session, sizeof(session), "%s/workspace/view session", tmp);
    char *source = trace_file("Kanata\t0004\nI\t0\t0\t0\nL\t0\t0\t0x10: nop\nS\t0\t0\tFetch\nC\t2\nR\t0\t0\t0\n");
    char *lane = trace_file("Kanata\t0004\nI\t0\t0\t0\nS\t0\t1\tstall\nC\t2\nR\t0\t0\t0\n");
    CHECK(rename(source, primary) == 0 && rename(lane, attached) == 0);
    free(source);
    free(lane);

    ApplicationData app = {.config = {.bar_offset = 40, .stage_width = 3,
                                       .show_empty_rows = false}};
    snprintf(text, sizeof(text), "open \"%s\"", primary);
    CHECK(command(&app, text) == NO_ERROR);
    snprintf(text, sizeof(text), "attach \"%s\"", attached);
    CHECK(command(&app, text) == NO_ERROR);
    CHECK(command(&app, "createmarker 0 \"stall start\"") == NO_ERROR);
    CHECK(command(&app, "createmarker 20") == NO_ERROR);
    CHECK(command(&app, "newpanel") == NO_ERROR);
    CHECK(command(&app, "panelcmd k") == NO_ERROR);
    CHECK(command(&app, "panelsync") == NO_ERROR);
    app.windows[0]->first_subrow = 1;
    app.windows[1]->first_instruction = 23;
    app.windows[1]->first_cycle = UINT64_MAX;
    snprintf(text, sizeof(text), "savesession \"%s\"", primary);
    CHECK(command(&app, text) == ERROR_ON_EXE);
    snprintf(text, sizeof(text), "savesession \"%s\"", attached);
    CHECK(command(&app, text) == ERROR_ON_EXE);
    snprintf(text, sizeof(text), "savesession \"%s\"", session);
    CHECK(command(&app, text) == NO_ERROR);

    char moved[128];
    snprintf(moved, sizeof(moved), "%s/moved", tmp);
    CHECK(rename(subdir, moved) == 0);
    snprintf(attached, sizeof(attached), "%s/moved/attached trace", tmp);
    snprintf(session, sizeof(session), "%s/moved/view session", tmp);
    snprintf(primary, sizeof(primary), "%s/moved/core trace", tmp);
    snprintf(text, sizeof(text), "opensession \"%s\"", session);
    char missing[128];
    snprintf(missing, sizeof(missing), "%s/moved/hidden", tmp);
    CHECK(rename(attached, missing) == 0);
    WindowData *original = app.windows[0];
    CHECK(command(&app, text) == ERROR_ON_EXE && app.windows[0] == original);
    FILE *invalid = fopen(attached, "w");
    CHECK(invalid != NULL && fputs("Kanata\t0004\n!\nI invalid\n", invalid) >= 0);
    CHECK(fclose(invalid) == 0);
    CHECK(command(&app, text) == ERROR_ON_EXE && app.windows[0] == original);
    CHECK(rename(missing, attached) == 0);
    CHECK(command(&app, "closeallpanels") == NO_ERROR);
    app.config.show_empty_rows = true;
    app.windows_synced = false;
    CHECK(command(&app, text) == NO_ERROR);
    CHECK(app.windows_qtty == 2 && app.window_focused == 0 && app.windows_synced);
    CHECK(!app.config.show_empty_rows);
    WindowData *win = app.windows[0];
    CHECK(win->first_subrow == 1 && app.windows[1]->first_instruction == 23);
    CHECK(app.windows[1]->first_cycle == UINT64_MAX && app.windows[1]->filename == NULL);
    CHECK(strcmp(win->filename, "core trace") == 0 && win->lane_sources_amount == 1);
    CHECK(strcmp(win->lane_sources[0].name, "attached trace") == 0);
    Instruction *inst = get_instruction(win->tables_array, 0);
    CHECK(inst->qtty_stages == 2 && inst->stages[1].source == 1);
    CHECK(win->marker_count == 2 && strcmp(win->markers[0].name, "stall start") == 0);
    CHECK(win->markers[1].cycle == 20 && win->markers[1].name == NULL);
    render(&app);
    CHECK(mvwinnstr(win->win, win->height - 3, 1, text, 39) != ERR);
    CHECK(strstr(text, "stall start") != NULL);

    FILE *extra = fopen(session, "a");
    CHECK(extra != NULL && fputs("junk", extra) >= 0 && fclose(extra) == 0);
    snprintf(text, sizeof(text), "opensession \"%s\"", session);
    CHECK(command(&app, text) == ERROR_ON_EXE && app.windows[0] == win);

    const char *malformed[] = {
        "IZUMI-SESSION 1\n1 0 0 0\ninvalid\n",
        "IZUMI-SESSION 1\n1 0 0 0\n0 0 0 0 0\n1\nx!\n0\n\n",
        "IZUMI-SESSION 1\n1 0 0 0\n0 0 0 0 1\n0\n\n0\n\n2\n3\na\tb\n",
    };
    for (size_t i = 0; i < sizeof(malformed) / sizeof(*malformed); ++i) {
        FILE *file = fopen(session, "w");
        CHECK(file != NULL && fputs(malformed[i], file) >= 0 && fclose(file) == 0);
        CHECK(command(&app, text) == ERROR_ON_EXE && app.windows[0] == win);
    }
    snprintf(text, sizeof(text), "opensession \"%s\"", moved);
    CHECK(command(&app, text) == ERROR_ON_EXE && app.windows[0] == win);

    ApplicationData empty = {0};
    snprintf(text, sizeof(text), "savesession \"%s\"", session);
    CHECK(command(&empty, text) == NO_ERROR);
    snprintf(text, sizeof(text), "opensession \"%s\"", session);
    CHECK(command(&app, text) == NO_ERROR && app.windows_qtty == 0);
    render(&app);
    CHECK((mvwinch(newscr, 0, 1) & A_CHARTEXT) == ' ');
    cleanup_app(&empty);
    cleanup_app(&app);
    CHECK(unlink(primary) == 0 && unlink(attached) == 0 && unlink(session) == 0);
    CHECK(rmdir(moved) == 0 && rmdir(tmp) == 0);
}

static void reload_dialog_on_small_terminals(void) {
    ApplicationData app = {.config = {.watch_files = true}, .error = NO_ERROR};
    new_window(&app);
    app.windows[0]->reload_pending = true;
    char text[20];
    CHECK(resizeterm(2, 20) == OK);
    render(&app);
    CHECK(mvinnstr(1, 0, text, 13) != ERR && strcmp(text, "Reload? [y/N]") == 0);
    CHECK(resizeterm(10, 20) == OK);
    render(&app);
    // newscr is the composed virtual screen, including the overlay.
    CHECK(mvwinnstr(newscr, 4, 2, text, 14) != ERR);
    CHECK(strncmp(text, "Reload? [y/N]", 13) == 0);
    CHECK(resizeterm(30, 100) == OK);
    cleanup_app(&app);
}

static void long_file_names(void) {
    ApplicationData app = {.config = {.bar_offset = 32, .stage_width = 3,
                                       .show_empty_rows = false}, .error = NO_ERROR};
    new_window(&app);
    WindowData *win = app.windows[0];
    populate(win);
    char text[128];

    /* Short names are printed as they are. */
    win->filename = strdup("short.log");
    render_window(&app, win);
    title(win, text, 9);
    CHECK(strcmp(text, "short.log") == 0);

    /* Long names are shortened in the middle to end before the vertical bar,
     * keeping the cycle label next to it intact. */
    free(win->filename);
    win->filename = strdup("sargantana_vector_benchmark_matmul_run_2026_11_05_konata_core0.kanata");
    render_window(&app, win);
    title(win, text, 31);
    CHECK(strcmp(text, "sargantana_vec...a_core0.kanata") == 0);
    CHECK(cell(win, 0, 33) == 'v');

    /* Too narrow for an ellipsis: plain cut. */
    app.config.bar_offset = 3;
    render_window(&app, win);
    title(win, text, 2);
    CHECK(strcmp(text, "sa") == 0);
    CHECK(cell(win, 0, 4) == 'v');

    /* No room at all: nothing is printed over the border. */
    app.config.bar_offset = 0;
    render_window(&app, win);
    CHECK(cell(win, 0, 1) != 's');

    /* A bar past the panel edge limits the name to the panel width. */
    app.config.bar_offset = 500;
    free(win->filename);
    win->filename = malloc(201);
    CHECK(win->filename != NULL);
    memset(win->filename, 'x', 200);
    win->filename[0] = 'a';
    win->filename[199] = 'z';
    win->filename[200] = '\0';
    render_window(&app, win);
    title(win, text, 60);
    CHECK(text[0] == 'a' && strstr(text, "...") != NULL);

    /* In a UTF-8 locale, bytes that are not valid characters count one
     * column each and the name still ends before the bar. */
    CHECK(setlocale(LC_CTYPE, "C.UTF-8") != NULL);
    app.config.bar_offset = 12;
    free(win->filename);
    win->filename = strdup("ab\xff\xfe" "cdefghijklmnop");
    render_window(&app, win);
    title(win, text, 2);
    CHECK(strcmp(text, "ab") == 0);
    CHECK(cell(win, 0, 13) == 'v');
    CHECK(setlocale(LC_CTYPE, "C") != NULL);
    cleanup_app(&app);
}

static void last_visible_cycle(void) {
    ApplicationData app = {.config = {.bar_offset = 32, .stage_width = 3,
                                       .show_empty_rows = false}};
    new_window(&app);
    WindowData *win = app.windows[0];
    populate(win);
    char text[16];

    // At width 60, the last grid cell starts at 57, before the border at 59.
    CHECK(resizeterm(30, 60) == OK);
    render_window(&app, win);
    CHECK(mvwinnstr(win->win, 0, 54, text, 4) != ERR);
    CHECK(strcmp(text, "16 v") == 0);
    // An extra separator column does not introduce another cycle.
    CHECK(resizeterm(30, 62) == OK);
    render_window(&app, win);
    CHECK(cell(win, 0, 57) == 'v' && cell(win, 0, 61) != 'v');
    // At the next width the first cell of cycle 17 is visible.
    CHECK(resizeterm(30, 63) == OK);
    render_window(&app, win);
    CHECK(mvwinnstr(win->win, 0, 58, text, 4) != ERR);
    CHECK(strcmp(text, "17 v") == 0);

    // Only one cycle fits; the first label serves both ends.
    CHECK(resizeterm(30, 38) == OK);
    render_window(&app, win);
    CHECK(mvwinnstr(win->win, 0, 33, text, 4) != ERR);
    CHECK(strcmp(text, "v 10") == 0);
    // When the two markers are close, the last label fits to its right.
    app.config.stage_width = 4;
    CHECK(resizeterm(30, 43) == OK);
    render_window(&app, win);
    CHECK(mvwinnstr(win->win, 0, 38, text, 4) != ERR);
    CHECK(strcmp(text, "v 11") == 0);
    // When the first cycle is near the numeric limit, the last can't wrap.
    close_all_panels(&app);
    new_window(&app);
    win = app.windows[0];
    win->first_cycle = UINT64_MAX - 1;
    CHECK(resizeterm(30, 100) == OK);
    render_window(&app, win);
    CHECK(cell(win, 0, 38) != 'v');
    CHECK(resizeterm(30, 100) == OK);
    cleanup_app(&app);
}

static void jump_history(void) {
    ApplicationData app = {.config = {.bar_offset = 32, .stage_width = 3}, .error = NO_ERROR};
    new_window(&app);
    WindowData *win = app.windows[0];
    populate(win);
    render(&app);
    CHECK(command(&app, "jumpmarker -1") == ERROR_WRONG_ARGS);
    CHECK(command(&app, "jumpmarker 0") == ERROR_IDX_BIGGER);
    CHECK(command(&app, "findinst add") == NO_ERROR);
    CHECK(parse_input(&app, 'J'));
    CHECK(command(&app, "back") == ERROR_NO_JUMP);
    CHECK(command(&app, "forward") == ERROR_NO_JUMP);
    CHECK(win->first_subrow == 1 && win->first_cycle == 10);
    CHECK(command(&app, "next") == NO_ERROR);
    render(&app);
    CHECK(win->first_instruction == 256 && win->first_subrow == 0 && win->first_cycle == 12);
    CHECK(command(&app, "back") == NO_ERROR);
    render(&app);
    CHECK(win->first_instruction == 0 && win->first_subrow == 1 && win->first_cycle == 10);
    CHECK(command(&app, "findinst absent") == ERROR_NO_RESULT);
    CHECK(command(&app, "forward") == NO_ERROR);
    render(&app);
    CHECK(win->first_instruction == 256 && win->first_cycle == 12);
    CHECK(command(&app, "back") == NO_ERROR);
    CHECK(command(&app, "ctime 10") == NO_ERROR);
    CHECK(command(&app, "ctime 11") == NO_ERROR);
    CHECK(command(&app, "ctime 13") == NO_ERROR);
    CHECK(command(&app, "ctime 18446744073709551615") == NO_ERROR);
    CHECK(command(&app, "jumpmarker 0") == NO_ERROR); // Same cycle leaves forward intact.
    CHECK(win->forward.count == 1);
    CHECK(command(&app, "jumpmarker 1") == NO_ERROR);
    CHECK(command(&app, "forward") == ERROR_NO_JUMP);
    render(&app);
    CHECK(win->first_instruction == 0 && win->first_subrow == 1 && win->first_cycle == 11);
    // The marker crosses column 34; the stage begun at cycle 10 continues at column 33.
    CHECK(cell(win, 2, 33) == 's');
    CHECK(resizeterm(20, 70) == OK);
    render(&app);
    CHECK(win->first_cycle == 11);
    CHECK(command(&app, "jumpmarker 2") == NO_ERROR);
    render(&app);
    CHECK(win->first_cycle == 13 && cell(win, 2, 33) == ' ');
    CHECK(command(&app, "jumpmarker 3") == NO_ERROR);
    render(&app);
    CHECK(win->first_cycle == UINT64_MAX);
    CHECK(command(&app, "back") == NO_ERROR);
    CHECK(win->first_cycle == 13);
    CHECK(command(&app, "forward") == NO_ERROR);
    CHECK(win->first_cycle == UINT64_MAX);
    CHECK(command(&app, "jumpmarker 1") == NO_ERROR);
    new_window(&app);
    CHECK(command(&app, "back") == ERROR_NO_JUMP);
    CHECK(command(&app, "closepanel") == NO_ERROR);
    CHECK(parse_input(&app, 'j'));
    render(&app);
    CHECK(win->first_instruction == 256 && win->first_cycle == 12);
    for (unsigned i = 0; i <= JUMP_HISTORY_LIMIT; ++i)
        CHECK(command(&app, i % 2 == 0 ? "jumpmarker 1" : "jumpmarker 2") == NO_ERROR);
    CHECK(win->back.count == JUMP_HISTORY_LIMIT);
    for (unsigned i = 0; i < JUMP_HISTORY_LIMIT; ++i)
        CHECK(command(&app, "back") == NO_ERROR);
    CHECK(win->first_cycle == 11 && command(&app, "back") == ERROR_NO_JUMP);

    char *path = trace_file("Kanata\t0004\nI\t0\t0\t0\nS\t0\t1\tF\nC\t1\nR\t0\t0\t0\n");
    char text[256];
    CHECK(command(&app, "open /izumi-missing-test-path") == ERROR_FILE_NOT_EXISTS);
    CHECK(win->forward.count == JUMP_HISTORY_LIMIT);
    snprintf(text, sizeof(text), "open %s", path);
    CHECK(command(&app, text) == NO_ERROR);
    CHECK(command(&app, "back") == ERROR_NO_JUMP);
    CHECK(command(&app, "forward") == ERROR_NO_JUMP);
    CHECK(!win->cycle_pinned);
    remove_trace(path);
    CHECK(resizeterm(30, 100) == OK);
    cleanup_app(&app);
}

static void marker_alignment(void) {
    ApplicationData app = {.config = {.bar_offset = 32, .stage_width = 3,
                                       .show_empty_rows = false}};
    CHECK(command(&app, "alignmarkers 0 1 0") == ERROR_NO_WINDOW);
    CHECK(command(&app, "unalignmarkers") == ERROR_NO_WINDOW);
    new_window(&app);
    WindowData *first = app.windows[0];
    populate(first);
    CHECK(command(&app, "cmark 0") == NO_ERROR);
    CHECK(command(&app, "cmark 11") == NO_ERROR);
    new_window(&app);
    WindowData *second = app.windows[1];
    get_instruction(second->tables_array, 256);
    new_stage(second->tables_array, 100, "S\t256\t0\tX");
    retire_instruction(second->tables_array, 105, "R\t256\t0\t0");
    get_instruction(second->tables_array, 257);
    new_stage(second->tables_array, 105, "S\t257\t0\tY");
    CHECK(command(&app, "cmark 103") == NO_ERROR);
    CHECK(command(&app, "cmark 105") == NO_ERROR);
    CHECK(command(&app, "alignmarkers 0 0") == ERROR_WRONG_AMOUNT_ARGS);
    CHECK(command(&app, "alignmarkers -1 0 1") == ERROR_WRONG_ARGS);
    CHECK(command(&app, "alignmarkers 0 1 0") == ERROR_WRONG_ARGS);
    CHECK(command(&app, "alignmarkers 0 2 0") == ERROR_IDX_BIGGER);
    CHECK(command(&app, "alignmarkers 2 0 1") == ERROR_IDX_BIGGER);
    CHECK(command(&app, "alignmarkers 0 0 2") == ERROR_IDX_BIGGER);
    CHECK(command(&app, "alignmarkers 0 0 1") == NO_ERROR);
    CHECK(second->first_instruction == 256 && second->first_subrow == 0);

    char text[64];
    render_window(&app, first);
    render_window(&app, second);
    for (uint64_t i = 0; i < 2; ++i) {
        CHECK(mvwinnstr(app.windows[i]->win, 0, 33, text, 4) != ERR);
        CHECK(strcmp(text, "v +0") == 0);
    }
    CHECK(cell(first, 2, 33) == 'F');  // Stage started before zero but overlaps it.
    CHECK(cell(second, 2, 33) == 'X');
    CHECK(cell(second, 4, 41) == 'Y'); // Stage at +2.
    CHECK(mvwinnstr(first->win, first->height - 3, 1, text, 25) != ERR);
    CHECK(strncmp(text, "-11: Marker 0 at cycle 0", 24) == 0);
    CHECK(mvwinnstr(second->win, second->height - 2, 1, text, 25) != ERR);
    CHECK(strcmp(text, "+2: Marker 1 at cycle 105") == 0);

    move_visible_instruction(second, true, 1);
    render_window(&app, second);
    CHECK(second->first_instruction == 257 && second->first_cycle == 103);
    CHECK(command(&app, "mvmark 0 104") == NO_ERROR);
    CHECK(command(&app, "rmmark 0") == NO_ERROR);
    render_window(&app, second);
    CHECK(second->first_cycle == 103); // Alignment snapshots the selected cycles.

    new_window(&app);
    WindowData *third = app.windows[2];
    CHECK(command(&app, "cmark 18446744073709551615") == NO_ERROR);
    CHECK(command(&app, "alignmarkers 0 1 0") == NO_ERROR);
    CHECK(first->alignment_peer == NULL && second->alignment_peer == third);
    render_window(&app, third);
    CHECK(third->first_cycle == UINT64_MAX);
    CHECK(command(&app, "unalignmarkers") == NO_ERROR);
    CHECK(second->alignment_peer == NULL && third->alignment_peer == NULL);
    CHECK(command(&app, "alignmarkers 0 1 0") == NO_ERROR);
    close_panel(&app, 2);
    CHECK(second->alignment_peer == NULL);
    CHECK(command(&app, "alignmarkers 0 0 0") == NO_ERROR);
    CHECK(first->first_instruction == 0);
    CHECK(command(&app, "open /izumi-missing-test-path") == ERROR_FILE_NOT_EXISTS);
    CHECK(second->alignment_peer == first);
    char path[] = "/tmp/izumi-alignment-XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    FILE *trace = fdopen(fd, "w");
    CHECK(trace != NULL);
    CHECK(fputs("Kanata\t0004\nI\t0\t0\t0\nS\t0\t0\tF\nC\t1\nR\t0\t0\t0\n", trace) >= 0);
    CHECK(fclose(trace) == 0);
    snprintf(text, sizeof(text), "open %s", path);
    CHECK(command(&app, text) == NO_ERROR);
    CHECK(second->alignment_peer == NULL && first->alignment_peer == NULL);
    CHECK(unlink(path) == 0);
    CHECK(command(&app, "alignmarkers 0 0 0") == NO_ERROR);
    cleanup_app(&app);
}

static void trace_clips(void) {
    ApplicationData app = {.error = NO_ERROR};
    CHECK(command(&app, "exportclip 0 1") == ERROR_WRONG_AMOUNT_ARGS);
    CHECK(command(&app, "exportclip 0 1 out 1 1 1") == ERROR_WRONG_AMOUNT_ARGS);
    CHECK(command(&app, "exportclip 0 1 out") == ERROR_NO_WINDOW);
    new_window(&app);
    CHECK(command(&app, "exportclip 0 1 out") == ERROR_NO_TRACE_OPEN);

    char *primary = trace_file(
        "Kanata\t0004\nC=\t90\nI\t0\t0\t0\nL\t0\t0\tearlier\nS\t0\t0\tF\n"
        "C\t1\nR\t0\t0\t0\n"
        "C\t9\nI\t768\t1\t0\nL\t768\t0\t0x20: target\nS\t768\t0\tX\n"
        "C\t1\nS\t768\t0\tM\nC\t3\nR\t768\t1\t1\n"
        "C\t1\nI\t257\t2\t0\nS\t257\t0\tF\nC\t1\nR\t257\t1\t0\n"
        "C\t4\nI\t1024\t3\t0\nS\t1024\t0\tF\n");
    char *attachment = trace_file(
        "Kanata\t0004\nC=\t102\nI\t768\t0\t0\nS\t768\t0\tstall\n"
        "C\t1\nR\t768\t0\t0\n");
    char text[256];
    snprintf(text, sizeof(text), "open %s", primary);
    CHECK(command(&app, text) == NO_ERROR);
    CHECK(command(&app, "exportclip 0 0 out") == ERROR_IDX_BIGGER);
    CHECK(command(&app, "exportclip a 0 out") == ERROR_WRONG_ARGS);
    CHECK(command(&app, "exportclip 0 0 out -1") == ERROR_WRONG_ARGS);
    CHECK(command(&app, "exportclip 0 0 out 0 nope") == ERROR_WRONG_ARGS);
    CHECK(command(&app, "cmark 0") == NO_ERROR);
    CHECK(command(&app, "cmark 102") == NO_ERROR);
    CHECK(command(&app, "cmark 103") == NO_ERROR);
    CHECK(command(&app, "exportclip 0 0 out") == ERROR_CLIP_EMPTY);
    CHECK(command(&app, "exportclip 1 1 /izumi-missing-test-dir/clip") == ERROR_CLIP_WRITE);
    CHECK(command(&app, "exportclip 1 1 ~fffffffffffffffffffffffffffffff/clip") == ERROR_CLIP_WRITE);

    char directory[] = "izumi-clip-test-XXXXXX";
    CHECK(mkdtemp(directory) != NULL);
    char clip[128];
    snprintf(clip, sizeof(clip), "%s/basic.kanata", directory);
    snprintf(text, sizeof(text), "exportclip 2 1 %s", clip);
    CHECK(command(&app, text) == NO_ERROR && app.clip_instructions == 1);
    render_status_bar(&app);
    CHECK(mvinnstr(getmaxy(stdscr)-1, 10, text, 30) != ERR);
    CHECK(strstr(text, "Exported instructions: 1") != NULL);
    CHECK(!app.show_clip_exported);
    InstructionTableArray reopened = parse_file(clip);
    Instruction *inst = &reopened.tables[0]->content[0];
    CHECK(inst->valid && inst->finished && inst->flushed && inst->qtty_stages == 2);
    CHECK(strcmp(inst->mem_addr, "0x0000000000000020") == 0);
    CHECK(strcmp(inst->instruction, "target") == 0);
    CHECK(inst->stages[0].cycle == 100 && inst->stages[0].duration == 1);
    CHECK(inst->stages[1].cycle == 101 && inst->stages[1].duration == 3);
    CHECK(!reopened.tables[0]->content[1].valid);
    free_InstructionTableArray(&reopened);
    snprintf(text, sizeof(text), "exportclip 1 1 %s 1 1", clip);
    CHECK(command(&app, text) == ERROR_CLIP_EXISTS);
    reopened = parse_file(clip);
    CHECK(!reopened.tables[0]->content[1].valid);
    free_InstructionTableArray(&reopened);
    snprintf(text, sizeof(text), "exportclip 1 1 %s/bas", directory);
    // Filesystem completion uses the destination argument, before padding.
    free(app.command);
    app.command = strdup(text);
    CHECK(app.command != NULL);
    app.mode = COMMAND;
    char *completion = compute_autocomplete_suggestion(&app);
    CHECK(completion != NULL && strcmp(completion, "ic.kanata") == 0);
    free(completion);
    app.mode = NORMAL;
    CHECK(unlink(clip) == 0);

    snprintf(text, sizeof(text), "attach %s", attachment);
    CHECK(command(&app, text) == NO_ERROR);
    snprintf(clip, sizeof(clip), "%s/padded.kanata", directory);
    snprintf(text, sizeof(text), "exportclip 1 2 %s 1 1", clip);
    CHECK(command(&app, text) == NO_ERROR && app.clip_instructions == 3);
    reopened = parse_file(clip);
    CHECK(reopened.tables[0]->content[0].stages[0].cycle == 105);
    inst = &reopened.tables[0]->content[1];
    CHECK(inst->qtty_stages == 3 && inst->flushed);
    CHECK(inst->stages[1].lane != inst->stages[2].lane);
    CHECK(inst->stages[2].cycle == 102 && inst->stages[2].duration == 1);
    CHECK(reopened.tables[0]->content[2].stages[0].cycle == 110);
    CHECK(reopened.tables[0]->content[2].stages[0].open);
    free_InstructionTableArray(&reopened);
    CHECK(unlink(clip) == 0);
    snprintf(text, sizeof(text), "exportclip 1 1 %s 18446744073709551615 0", clip);
    CHECK(command(&app, text) == NO_ERROR && app.clip_instructions == 3);
    CHECK(unlink(clip) == 0 && rmdir(directory) == 0);
    remove_trace(primary);
    remove_trace(attachment);
    cleanup_app(&app);
}

static void trace_clip_many_events(void) {
    InstructionTableArray tables;
    init_InstructionTableArray(&tables);
    for (uint64_t i = 0; i < 40; ++i) {
        char line[64];
        get_instruction(&tables, i);
        snprintf(line, sizeof(line), "S\t%lu\t7\tF", i);
        new_stage(&tables, UINT64_MAX - 100 + i, line);
        snprintf(line, sizeof(line), "R\t%lu\t%lu\t0", i, i);
        retire_instruction(&tables, UINT64_MAX, line);
    }
    char *path = trace_file("");
    CHECK(unlink(path) == 0);
    uint64_t count = 0;
    CHECK(export_clip(&tables, UINT64_MAX, UINT64_MAX, 0, 0, false, path, &count) == NO_ERROR);
    CHECK(count == 40);
    InstructionTableArray reopened = parse_file(path);
    const Stage *last = &reopened.tables[0]->content[39].stages[0];
    CHECK(last->cycle == UINT64_MAX - 61 && last->duration == 61 && last->lane == 7);
    free_InstructionTableArray(&reopened);
    free_InstructionTableArray(&tables);
    remove_trace(path);
}

static void panel_sizes(void) {
    ApplicationData app = {.config = {.bar_offset = 32, .stage_width = 3,
                                      .show_empty_rows = true}, .error = NO_ERROR};
    CHECK(command(&app, "maximize") == ERROR_NO_WINDOW);
    CHECK(command(&app, "resizepanel 60") == ERROR_NO_WINDOW);
    CHECK(command(&app, "newpanel") == NO_ERROR);
    WindowData *top = app.windows[0];
    top->filename = strdup("reference");
    render(&app);
    CHECK(top->height == 29);
    CHECK(command(&app, "maximize") == NO_ERROR && !app.panel_maximized);
    CHECK(command(&app, "resizepanel 60") == NO_ERROR && app.sized_panel == NULL);
    CHECK(command(&app, "newpanel") == NO_ERROR);
    WindowData *second = app.windows[1];
    second->filename = strdup("comparison");
    top->first_instruction = 100;
    second->first_instruction = 200;
    CHECK(command(&app, "maximize junk") == ERROR_WRONG_AMOUNT_ARGS);
    CHECK(command(&app, "resizepanel") == ERROR_WRONG_AMOUNT_ARGS);
    CHECK(command(&app, "resizepanel 0") == ERROR_WRONG_ARGS);
    CHECK(command(&app, "resizepanel 100") == ERROR_WRONG_ARGS);
    CHECK(command(&app, "resizepanel abc") == ERROR_WRONG_ARGS);
    CHECK(command(&app, "resizepanel 70") == NO_ERROR);
    render(&app);
    CHECK(top->height == 9 && second->height == 20 && second->y == 9);
    CHECK(getbegy(second->win) == 9 && getmaxy(second->win) == 20);
    CHECK((mvwinch(curscr, 0, 1) & A_CHARTEXT) == 'r');
    CHECK((mvwinch(curscr, 9, 1) & A_CHARTEXT) == 'c');

    CHECK(command(&app, "maximize") == NO_ERROR);
    render(&app);
    CHECK(top->height == 0 && second->height == 29 && second->y == 0);
    CHECK((mvwinch(curscr, 0, 1) & A_CHARTEXT) == 'c');
    CHECK((mvwinch(curscr, 9, 1) & A_CHARTEXT) != 'c');
    CHECK((mvwinch(curscr, 29, 1) & A_CHARTEXT) == 'N');
    CHECK(top->first_instruction == 100 && second->first_instruction == 200);
    CHECK(command(&app, "panelsync") == NO_ERROR);
    parse_input(&app, KEY_NPAGE);
    CHECK(top->first_instruction == 113 && second->first_instruction == 213);
    parse_input(&app, KEY_PPAGE);
    CHECK(top->first_instruction == 100 && second->first_instruction == 200);

    CHECK(command(&app, "panelcmd k") == NO_ERROR);
    render(&app);
    CHECK(top->height == 29 && second->height == 0);
    CHECK((mvwinch(curscr, 0, 1) & A_CHARTEXT) == 'r');
    CHECK(resizeterm(21, 100) == OK);
    render(&app);
    CHECK(top->height == 20);
    CHECK(command(&app, "maximize") == NO_ERROR);
    render(&app);
    CHECK(top->height == 6 && second->height == 14 && second->y == 6);
    CHECK(top->first_instruction == 100 && second->first_instruction == 200);

    new_window(&app);
    WindowData *third = app.windows[2];
    render(&app);
    CHECK(top->height == 4 && second->height == 12 && third->y == 16 && third->height == 4);
    CHECK(command(&app, "resizepanel 1") == NO_ERROR);
    render(&app);
    CHECK(third->height == 4 && third->y == 16 && top->height == 8);
    CHECK(command(&app, "resizepanel equal") == NO_ERROR);
    render(&app);
    CHECK(top->height == 6 && second->height == 7 && third->height == 7);
    CHECK(command(&app, "resizepanel 60") == NO_ERROR);
    CHECK(command(&app, "maximize") == NO_ERROR);
    CHECK(command(&app, "closepanel") == NO_ERROR && app.sized_panel == NULL);
    render(&app);
    CHECK(second->height == 20 && top->height == 0);
    CHECK(command(&app, "resizepanel 30") == NO_ERROR);
    CHECK(command(&app, "closepanel 0") == NO_ERROR);
    CHECK(!app.panel_maximized && app.sized_panel == NULL);
    CHECK(command(&app, "closeallpanels") == NO_ERROR);
    render(&app);
    CHECK((mvwinch(curscr, 0, 1) & A_CHARTEXT) == ' ');
    CHECK(resizeterm(30, 100) == OK);
    cleanup_app(&app);
}

static void check_details_row(int row, const char *expected) {
    char text[128];
    CHECK(mvinnstr(row, 0, text, sizeof(text)-1) != ERR);
    CHECK(strncmp(text, expected, strlen(expected)) == 0);
}

static void instruction_details(void) {
    ApplicationData app = {.config = {.bar_offset = 32, .stage_width = 3,
                                       .show_empty_rows = true}, .error = NO_ERROR};
    parse_input(&app, '\n');
    CHECK(app.mode == NORMAL && app.error == ERROR_NO_WINDOW);
    new_window(&app);
    parse_input(&app, '\n');
    CHECK(app.mode == NORMAL && app.error == ERROR_NO_INSTRUCTION);
    new_window(&app);
    WindowData *win = app.windows[1];
    populate(win);
    Instruction *inst = get_instruction(win->tables_array, 0);
    free(inst->instruction);
    inst->instruction = strdup("add a0, a1, a2 -- operands and metadata beyond the sidebar \001\xff");
    inst->stages[1].source = 1;
    win->lane_sources = malloc(sizeof(*win->lane_sources));
    win->lane_sources[0] = (TraceSource){.name = strdup("fpu.log")};
    win->lane_sources_amount = 1;
    win->first_subrow = 1;
    render(&app);
    CHECK(mvwinch(win->win, 1, 1) & A_REVERSE);
    CHECK(parse_input(&app, KEY_ENTER));
    CHECK(app.mode == DETAILS && app.error == NO_ERROR);
    render(&app);
    check_details_row(0, "Instruction details");
    check_details_row(1, "Instruction ID: 0");
    check_details_row(3, "0x0000000000000010");
    check_details_row(5, "add a0, a1, a2 -- operands and metadata beyond the sidebar ??");
    check_details_row(9, "Start: 10  Duration: 3 cycles");
    check_details_row(11, "fpu.log:7");
    CHECK(app.details_max_offset == 0);
    parse_input(&app, KEY_DOWN);
    CHECK(app.details_offset == 0);

    CHECK(resizeterm(8, 24) == OK);
    parse_input(&app, KEY_RESIZE);
    render(&app);
    check_details_row(5, "add a0, a1, a2 -- opera");
    check_details_row(6, "nds and metadata beyond");
    parse_input(&app, KEY_UP);
    CHECK(app.details_offset == 0);
    parse_input(&app, KEY_DOWN);
    CHECK(app.details_offset == 1);
    parse_input(&app, 'k');
    CHECK(app.details_offset == 0);
    parse_input(&app, KEY_NPAGE);
    CHECK(app.details_offset == 6);
    parse_input(&app, KEY_PPAGE);
    CHECK(app.details_offset == 0);
    parse_input(&app, 'j');
    parse_input(&app, KEY_NPAGE);
    parse_input(&app, KEY_PPAGE);
    CHECK(app.details_offset == 1);
    for (int i = 0; i < 3; ++i) parse_input(&app, KEY_NPAGE);
    CHECK(app.details_offset == app.details_max_offset);

    CHECK(resizeterm(2, 10) == OK);
    render(&app);
    CHECK(app.mode == DETAILS);
    CHECK(resizeterm(30, 100) == OK);
    render(&app);
    CHECK(app.details_offset == 0);
    check_details_row(5, "add a0, a1, a2 -- operands and metadata beyond the sidebar ??");
    parse_input(&app, ':');
    CHECK(app.mode == DETAILS);
    CHECK(win->first_instruction == 0 && win->first_subrow == 1 && win->first_cycle == 10);
    parse_input(&app, 27);
    render(&app);
    CHECK(app.mode == NORMAL && app.window_focused == 1);
    CHECK(win->first_instruction == 0 && win->first_subrow == 1 && win->first_cycle == 10);
    CHECK(cell(win, 1, 33) == 'F');

    win->first_instruction = 1025;
    win->first_subrow = 0;
    parse_input(&app, '\n');
    render(&app);
    check_details_row(3, "Unavailable");
    check_details_row(5, "Unavailable");
    check_details_row(9, "Start: 14  Duration: open");
    parse_input(&app, 27);
    get_instruction(win->tables_array, 31);
    win->first_instruction = 31;
    parse_input(&app, '\n');
    render(&app);
    check_details_row(6, "No stages recorded");
    parse_input(&app, 27);
    cleanup_app(&app);
}

static void type_keys(ApplicationData *app, const char *keys) {
    for (; *keys; ++keys) CHECK(parse_input(app, (unsigned char)*keys));
}

static void screen_contains(int row, const char *expected) {
    char text[101];
    CHECK(mvinnstr(row, 0, text, sizeof(text) - 1) != ERR);
    CHECK(strstr(text, expected) != NULL);
}

static void searchable_help(void) {
    ApplicationData app = {.config = {.bar_offset = 32, .stage_width = 3,
                                      .show_empty_rows = true}, .error = NO_ERROR};
    new_window(&app);
    WindowData *win = app.windows[0];
    populate(win);
    win->first_instruction = 256;
    render(&app);
    uint64_t cycle = win->first_cycle;

    type_keys(&app, ":he\t\n");
    CHECK(app.mode == HELP);
    render(&app);
    render_status_bar(&app);
    screen_contains(0, "Izumi help");
    screen_contains(7, "> :help");

    type_keys(&app, "TIMELINE");
    render(&app);
    screen_contains(5, ":createmarker 120");
    screen_contains(8, ":movemarker / :mvmark");
    parse_input(&app, KEY_DOWN);
    parse_input(&app, KEY_DOWN);
    parse_input(&app, KEY_DOWN); // Stop at the last of three matches.
    CHECK(app.help_selection == 2);
    CHECK(resizeterm(5, 28) == OK);
    CHECK(parse_input(&app, KEY_RESIZE));
    render(&app);
    screen_contains(3, "> :removemarker");
    parse_input(&app, KEY_UP);
    CHECK(resizeterm(30, 100) == OK);
    render(&app);
    screen_contains(4, ":movemarker <index> <cycle>");

    parse_input(&app, '!');
    render(&app);
    screen_contains(3, "No matching commands or shortcuts");
    parse_input(&app, '\n');
    CHECK(app.mode == HELP);
    parse_input(&app, KEY_BACKSPACE);
    render(&app);
    screen_contains(7, "> :createmarker");
    parse_input(&app, 27);
    render(&app);
    CHECK(app.mode == NORMAL && win->first_instruction == 256 && win->first_cycle == cycle);
    CHECK((mvinch(0, 0) & A_CHARTEXT) == ' ');

    type_keys(&app, ":help\n:at");
    parse_input(&app, KEY_UP);
    render(&app);
    screen_contains(7, "> :attach / :at");
    parse_input(&app, KEY_ENTER);
    CHECK(app.mode == COMMAND && strcmp(app.command, "attach ") == 0);
    CHECK(win->lane_sources_amount == 0);
    parse_input(&app, 27);

    type_keys(&app, ":help\ntall instructions");
    render(&app);
    screen_contains(7, "> J / K");
    parse_input(&app, '\n');
    CHECK(app.mode == HELP && win->first_instruction == 256);
    app.error = ERROR_ON_EXE;
    render(&app);
    screen_contains(2, "Error on execution of command");
    CHECK(app.error == NO_ERROR);
    parse_input(&app, 27);
    cleanup_app(&app);
}

static void instruction_summary_file(void) {
    ApplicationData app = {.error = NO_ERROR};
    CHECK(command(&app, "copyinst") == ERROR_NO_WINDOW);
    new_window(&app);
    WindowData *win = app.windows[0];
    CHECK(command(&app, "copyinst") == ERROR_NO_RESULT);
    CHECK(command(&app, "copyinst one two") == ERROR_WRONG_AMOUNT_ARGS);
    populate(win);
    Instruction *inst = instruction_at(win, 0);
    free(inst->instruction);
    inst->instruction = strdup("add\tvery-long operand\033[2J\nnext");
    inst->stages[1].source = 1;
    win->first_subrow = 2;
    char *path = trace_file("keep me");
    char cmd[100], summary[512];
    snprintf(cmd, sizeof(cmd), "copyinst %s", path);
    CHECK(command(&app, cmd) == ERROR_ON_EXE);
    CHECK(unlink(path) == 0);
    CHECK(command(&app, cmd) == NO_ERROR && win->first_subrow == 2);
    render_status_bar(&app);
    CHECK(mvinnstr(getmaxy(stdscr)-1, 0, summary, 80) != ERR);
    CHECK(strstr(summary, "Instruction summary saved") != NULL);
    FILE *file = fopen(path, "r");
    CHECK(file != NULL);
    size_t read = fread(summary, 1, sizeof(summary) - 1, file);
    summary[read] = '\0';
    CHECK(fclose(file) == 0);
    CHECK(strcmp(summary, "Instruction 0\nPC: 0x0000000000000010\nDisassembly: add very-long operand [2J next\n"
                         "Stages:\n  F | source 0, lane 0 | start 10 | duration 3\n"
                         "  stall | source 1, lane 7 | start 10 | duration 3\n") == 0);
    CHECK(unlink(path) == 0);
    win->first_instruction = 1025;
    CHECK(command(&app, cmd) == NO_ERROR);
    file = fopen(path, "r");
    CHECK(file != NULL);
    read = fread(summary, 1, sizeof(summary) - 1, file);
    summary[read] = '\0';
    CHECK(fclose(file) == 0);
    CHECK(strstr(summary, "Execute | source 0, lane 0 | start 14 | open") != NULL);
    remove_trace(path);
    cleanup_app(&app);
    cleanup_app(&app);
}

static void recent_traces(void) {
    char *old_home = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
    char *old_state = getenv("XDG_STATE_HOME") ? strdup(getenv("XDG_STATE_HOME")) : NULL;
    char root[] = "izumi-recent-XXXXXX";
    CHECK(mkdtemp(root) != NULL);
    char *absolute = realpath(root, NULL);
    CHECK(absolute != NULL && setenv("XDG_STATE_HOME", absolute, 1) == 0);

    ApplicationData app = {.persist_recent = true, .error = NO_ERROR};
    CHECK(command(&app, "recent") == NO_ERROR);
    parse_input(&app, KEY_ENTER);
    render(&app);
    char text[100];
    CHECK(mvinnstr(1, 0, text, 80) != ERR && strstr(text, "No recent traces") != NULL);
    parse_input(&app, 27);
    char *file = trace_file("Kanata\t0004\nI\t0\t0\t0\nL\t0\t0\t0x10: nop\n");
    char cmd[100];
    snprintf(cmd, sizeof(cmd), "open %s", file);
    CHECK(command(&app, cmd) == NO_ERROR && app.recent_count == 1);
    char *first = realpath(file, NULL);
    CHECK(first != NULL && strcmp(app.recent_paths[0], first) == 0);
    CHECK(command(&app, cmd) == NO_ERROR && app.recent_count == 1);
    for (unsigned i = 0; i < RECENT_LIMIT + 2; ++i) {
        char path[PATH_MAX];
        snprintf(path, sizeof(path), "%s/trace-%u\nlane", absolute, i);
        record_recent_trace(&app, path);
    }
    CHECK(app.recent_count == RECENT_LIMIT && strstr(app.recent_paths[0], "11\nlane") != NULL);
    record_recent_trace(&app, first);
    CHECK(strcmp(app.recent_paths[0], first) == 0 && app.recent_count == RECENT_LIMIT);

    ApplicationData restored = {.persist_recent = true};
    load_recent_traces(&restored);
    CHECK(restored.recent_count == RECENT_LIMIT);
    CHECK(strcmp(restored.recent_paths[0], first) == 0);
    CHECK(strstr(restored.recent_paths[1], "11\nlane") != NULL);
    CHECK(command(&restored, "recent") == NO_ERROR);
    CHECK(parse_input(&restored, KEY_UP) && restored.recent_selected == 0);
    CHECK(parse_input(&restored, KEY_DOWN) && restored.recent_selected == 1);
    CHECK(parse_input(&restored, 'x') && restored.recent_selected == 1);
    render(&restored);
    CHECK(mvinnstr(2, 0, text, 99) != ERR && strstr(text, "11?lane") != NULL);
    CHECK(resizeterm(6, 14) == OK);
    render(&restored);
    CHECK((mvinch(2, 0) & A_CHARTEXT) == '>' && (mvinch(2, 1) & A_CHARTEXT) == '~');
    CHECK(resizeterm(2, 5) == OK);
    render(&restored);
    CHECK(resizeterm(30, 100) == OK);
    CHECK(parse_input(&restored, KEY_RESIZE) && restored.recent_selected == 1);
    CHECK(parse_input(&restored, '\n') && restored.error == ERROR_FILE_NOT_EXISTS);
    CHECK(command(&restored, "recent") == NO_ERROR);
    CHECK(parse_input(&restored, '\n') && restored.error == NO_ERROR);
    CHECK(strcmp(restored.windows[0]->trace_watch.path, first) == 0);

    unsetenv("XDG_STATE_HOME");
    unsetenv("HOME");
    record_recent_trace(&restored, "/memory-only");
    CHECK(strcmp(restored.recent_paths[0], "/memory-only") == 0);
    CHECK(setenv("HOME", absolute, 1) == 0);
    load_recent_traces(&restored);  // Default directory is not present.
    CHECK(setenv("XDG_STATE_HOME", "/dev/null", 1) == 0);
    record_recent_trace(&restored, "/unavailable-state");
    CHECK(strcmp(restored.recent_paths[0], "/unavailable-state") == 0);

    if (old_home) { CHECK(setenv("HOME", old_home, 1) == 0); free(old_home); }
    else CHECK(unsetenv("HOME") == 0);
    if (old_state) { CHECK(setenv("XDG_STATE_HOME", old_state, 1) == 0); free(old_state); }
    else CHECK(unsetenv("XDG_STATE_HOME") == 0);
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/izumi/recent", absolute);
    CHECK(unlink(path) == 0);
    snprintf(path, sizeof(path), "%s/izumi", absolute);
    CHECK(rmdir(path) == 0 && rmdir(root) == 0);
    free(first);
    free(absolute);
    free_recent_traces(&app);
    free_recent_traces(&restored);
    cleanup_app(&app);
    cleanup_app(&restored);
    remove_trace(file);
    cleanup_app(&app);
}

static void active_cycle_picker(void) {
    ApplicationData app = {.config = {.show_empty_rows = false, .bar_offset = 32,
                                      .stage_width = 3}, .error = NO_ERROR};
    CHECK(command(&app, "activeat 10") == ERROR_NO_WINDOW);
    CHECK(command(&app, "activeat -1") == ERROR_WRONG_ARGS);
    new_window(&app);
    WindowData *win = app.windows[0];
    CHECK(command(&app, "activeat 10") == ERROR_NO_TRACE_OPEN);
    populate(win);
    get_instruction(win->tables_array, 10);  // Valid but without stages.
    get_instruction(win->tables_array, 12);
    new_stage(win->tables_array, 12, "S\t12\t0\tZ");
    end_stage(win->tables_array, 12, "E\t12\t0\tZ");
    get_instruction(win->tables_array, 1026);
    new_stage(win->tables_array, 12, "S\t1026\t7\tAttach");
    get_instruction(win->tables_array, 1026)->stages[0].source = 1;
    end_stage(win->tables_array, 13, "E\t1026\t7\tAttach");
    CHECK(command(&app, "activeat 9") == ERROR_NO_RESULT);
    CHECK(command(&app, "activeat 10") == NO_ERROR);
    CHECK(app.active_count == 1 && app.active_ids[0] == 0);
    CHECK(command(&app, "activeat 12") == NO_ERROR);
    CHECK(app.active_count == 3 && app.active_ids[0] == 0 &&
          app.active_ids[1] == 256 && app.active_ids[2] == 1026);
    CHECK(parse_input(&app, KEY_UP) && app.active_selected == 0);
    CHECK(parse_input(&app, KEY_DOWN) && app.active_selected == 1);
    render(&app);
    char text[100];
    CHECK(mvinnstr(0, 0, text, 80) != ERR);
    CHECK(strstr(text, "Active at cycle 12 | Instructions: 3") != NULL);
    CHECK(mvinnstr(2, 0, text, 80) != ERR);
    CHECK(strstr(text, "> 256 0x0000000000000020") != NULL);
    CHECK(resizeterm(2, 12) == OK);
    render(&app);
    CHECK(resizeterm(30, 100) == OK);
    CHECK(parse_input(&app, KEY_RESIZE) && app.active_selected == 1);
    CHECK(parse_input(&app, 'x') && app.active_selected == 1);
    CHECK(parse_input(&app, '\n') && win->first_instruction == 256 && app.active_ids == NULL);
    render(&app);
    CHECK(command(&app, "activeat 13") == NO_ERROR);
    CHECK(app.active_count == 1 && app.active_ids[0] == 256);
    CHECK(parse_input(&app, KEY_DOWN) && app.active_selected == 0);
    CHECK(parse_input(&app, 27) && win->first_instruction == 256);
    CHECK(command(&app, "activeat 18446744073709551615") == NO_ERROR);
    CHECK(app.active_count == 1 && app.active_ids[0] == 1025);
    parse_input(&app, 27);
    cleanup_app(&app);
}

static void flush_navigation(void) {
    ApplicationData app = {.config = {.bar_offset = 28, .stage_width = 3},
                           .error = NO_ERROR};
    CHECK(command(&app, "nextflush") == ERROR_NO_WINDOW);
    new_window(&app);
    new_window(&app);
    WindowData *win = app.windows[1];
    CHECK(command(&app, "nextflush") == ERROR_NO_TRACE_OPEN);
    get_instruction(win->tables_array, 0);
    line_of_data(win->tables_array, "L\t0\t0\t0x10: nop");
    retire_instruction(win->tables_array, 10, "R\t0\t0\t1");
    get_instruction(win->tables_array, 800);
    new_stage(win->tables_array, 11, "S\t800\t0\tF");
    retire_instruction(win->tables_array, 12, "R\t800\t0\t1");
    get_instruction(win->tables_array, 801);
    retire_instruction(win->tables_array, 13, "R\t801\t1\t0");
    get_instruction(win->tables_array, 1024);
    new_stage(win->tables_array, 13, "S\t1024\t0\tF");
    retire_instruction(win->tables_array, 14, "R\t1024\t0\t1");
    get_instruction(win->tables_array, 1025);
    new_stage(win->tables_array, 14, "S\t1025\t0\tF");
    retire_instruction(win->tables_array, 15, "R\t1025\t2\t0");
    get_instruction(win->tables_array, 1026);
    retire_instruction(win->tables_array, 16, "R\t1026\t0\t1");

    win->first_subrow = 1;
    CHECK(command(&app, "prevflush") == ERROR_NO_FLUSH_BURST && win->first_subrow == 1);
    app.windows_synced = true;
    CHECK(command(&app, "nextflush") == NO_ERROR);
    CHECK(win->first_instruction == 1024 && win->first_subrow == 0);
    CHECK(app.windows[0]->first_instruction == 0 && app.window_focused == 1);
    render_window(&app, win);
    CHECK(cell(win, 1, 1) == '!' && cell(win, 2, 1) == '!');
    CHECK(cell(win, 3, 1) == '1');
    CHECK(command(&app, "nextflush") == NO_ERROR && win->first_instruction == 1026);
    CHECK(command(&app, "nextflush") == ERROR_NO_FLUSH_BURST);
    render_window(&app, win);
    CHECK(win->first_instruction == 1026 && cell(win, 1, 1) == '!');
    CHECK(command(&app, "prevflush") == NO_ERROR && win->first_instruction == 1024);
    CHECK(command(&app, "prevflush") == NO_ERROR && win->first_instruction == 0);
    render_window(&app, win);
    CHECK(win->first_instruction == 0 && cell(win, 1, 1) == '!');

    win->first_instruction = 200;
    CHECK(command(&app, "nextflush") == NO_ERROR && win->first_instruction == 1024);
    win->first_instruction = 800;
    CHECK(command(&app, "prevflush") == NO_ERROR && win->first_instruction == 0);
    win->first_instruction = UINT64_MAX;
    CHECK(command(&app, "nextflush") == ERROR_NO_FLUSH_BURST);
    CHECK(command(&app, "prevflush") == NO_ERROR && win->first_instruction == 1026);
    cleanup_app(&app);
}

static void divergence(void) {
    ApplicationData app = {.config = {.bar_offset = 32, .stage_width = 3},
                           .error = NO_ERROR};
    CHECK(command(&app, "finddivergence") == ERROR_DIVERGENCE_PANEL);
    CHECK(command(&app, "finddivergence 0 1") == ERROR_WRONG_AMOUNT_ARGS);
    CHECK(command(&app, "finddivergence -1") == ERROR_WRONG_ARGS);
    new_window(&app);
    new_window(&app);
    CHECK(command(&app, "finddivergence 1") == ERROR_DIVERGENCE_PANEL);
    CHECK(command(&app, "finddivergence 2") == ERROR_IDX_BIGGER);
    CHECK(command(&app, "finddivergence") == ERROR_DIVERGENCE_TRACE);
    WindowData *a = app.windows[0], *b = app.windows[1];

    get_instruction(a->tables_array, 0);
    line_of_data(a->tables_array, "L\t0\t0\t0xdead: start");
    get_instruction(a->tables_array, 256);
    line_of_data(a->tables_array, "L\t256\t0\t0x10: nop");
    get_instruction(a->tables_array, 257);
    line_of_data(a->tables_array, "L\t257\t0\tlabel without PC");
    get_instruction(a->tables_array, 1024);
    line_of_data(a->tables_array, "L\t1024\t0\t0x20: add");
    new_stage(a->tables_array, 10, "S\t1024\t0\tF");

    get_instruction(b->tables_array, 4);
    CHECK(command(&app, "finddivergence") == ERROR_DIVERGENCE_PC);
    line_of_data(b->tables_array, "L\t4\t0\t0x10: other disassembly");
    get_instruction(b->tables_array, 6);
    line_of_data(b->tables_array, "L\t6\t0\t0x20: add");
    new_stage(b->tables_array, 40, "S\t6\t0\tF");

    a->first_instruction = 200;
    a->first_subrow = 1;
    CHECK(command(&app, "finddivergence") == NO_ERROR);
    CHECK(a->first_instruction == 200 && a->first_subrow == 1 && b->first_instruction == 0);
    CHECK(strcmp(app.status_notice, "PC sequences match to the end") == 0);
    render_status_bar(&app);
    CHECK(app.status_notice == NULL);

    get_instruction(a->tables_array, 1025);
    line_of_data(a->tables_array, "L\t1025\t0\t0x30: mul");
    CHECK(command(&app, "finddivergence") == NO_ERROR);
    CHECK(a->first_instruction == 1025 && b->first_instruction == 6);
    CHECK(strcmp(app.status_notice, "One PC sequence ends here") == 0);
    render(&app);
    char text[100];
    CHECK(mvwinnstr(a->win, 1, 0, text, 30) != ERR);
    CHECK(strstr(text, "1025 0x0000000000000030") != NULL);

    get_instruction(b->tables_array, 7);
    line_of_data(b->tables_array, "L\t7\t0\t0x40: sub");
    a->first_instruction = 256;
    b->first_instruction = 4;
    a->first_subrow = b->first_subrow = 1;
    new_window(&app);
    app.window_focused = 0;
    CHECK(command(&app, "finddivergence") == ERROR_DIVERGENCE_PANEL);
    CHECK(command(&app, "finddivergence 1") == NO_ERROR);
    CHECK(a->first_instruction == 1025 && b->first_instruction == 7);
    CHECK(a->first_subrow == 0 && b->first_subrow == 0 && app.window_focused == 0);
    CHECK(app.windows[2]->first_instruction == 0);
    render(&app);
    CHECK(mvinnstr(getmaxy(stdscr)-1, 0, text, 70) != ERR);
    CHECK(strstr(text, "First PC divergence") != NULL);
    CHECK(mvwinnstr(b->win, 1, 0, text, 30) != ERR);
    CHECK(strstr(text, "7 0x0000000000000040") != NULL);
    CHECK(parse_input(&app, 'k'));
    render(&app);
    CHECK(a->first_instruction == 1024 && !a->reveal_jump_row);
    cleanup_app(&app);
}

static void compare_instructions(void) {
    ApplicationData app = {.config = {.bar_offset = 32, .stage_width = 3},
                           .error = NO_ERROR};
    new_window(&app);
    new_window(&app);
    CHECK(command(&app, "compareinst") == ERROR_DIVERGENCE_TRACE);
    WindowData *a = app.windows[0], *b = app.windows[1];
    populate(a);
    populate(b);
    b->first_instruction = 100;
    CHECK(command(&app, "compareinst") == ERROR_COMPARISON_INSTRUCTION);
    CHECK(!app.comparison.active);
    b->first_instruction = 0;
    app.window_focused = 0;
    a->first_subrow = 1;
    char args[] = "L\t4\t0\t0x30: mul a0, a1 \xff";
    get_instruction(b->tables_array, 4);
    line_of_data(b->tables_array, args);
    new_stage(b->tables_array, 50, "S\t4\t0\tF");
    new_stage(b->tables_array, 57, "S\t4\t7\tstall");
    b->first_instruction = 4;
    CHECK(command(&app, "compareinst 1") == NO_ERROR);
    render(&app);
    char text[101];
    CHECK(mvinnstr(0, 0, text, 90) != ERR);
    CHECK(strstr(text, "Instruction comparison") != NULL);
    CHECK(mvinnstr(2, 0, text, 90) != ERR);
    CHECK(strstr(text, "0x0000000000000010") != NULL);
    CHECK(strstr(text, "0x0000000000000030") != NULL);
    CHECK((mvinch(2, 0) & A_BOLD) != 0);
    CHECK(mvinnstr(3, 51, text, 45) != ERR);
    CHECK(strstr(text, "mul a0, a1 ?") != NULL);
    CHECK(mvinnstr(7, 0, text, 90) != ERR);
    CHECK(strstr(text, "Start: +0") != NULL && strstr(text+51, "Start: +0") != NULL);
    CHECK(mvinnstr(10, 0, text, 90) != ERR);
    CHECK(strstr(text, "Start: +0  Duration: 3") != NULL);
    CHECK(strstr(text+51, "Start: +7  Duration: open") != NULL);
    CHECK(app.comparison.max_offset == 0);
    CHECK(parse_input(&app, KEY_DOWN) && app.comparison.offset == 0);
    CHECK(parse_input(&app, KEY_UP) && app.comparison.offset == 0);

    CHECK(resizeterm(6, 25) == OK);
    render(&app);
    CHECK(app.comparison.max_offset > 0);
    CHECK(parse_input(&app, KEY_DOWN) && app.comparison.offset == 1);
    CHECK(parse_input(&app, 'k') && app.comparison.offset == 0);
    CHECK(parse_input(&app, 'j') && app.comparison.offset == 1);
    CHECK(parse_input(&app, ':') && app.mode == NORMAL);
    CHECK(resizeterm(2, 2) == OK);
    CHECK(parse_input(&app, KEY_RESIZE));
    render(&app);
    CHECK(resizeterm(30, 100) == OK);
    render(&app);
    CHECK(app.comparison.offset == 0);
    CHECK(parse_input(&app, 27) && !app.comparison.active);
    CHECK(a->first_instruction == 0 && a->first_subrow == 1 && b->first_instruction == 4);
    render(&app);

    get_instruction(b->tables_array, 5);
    b->first_instruction = 5;
    CHECK(command(&app, "compareinst") == NO_ERROR);
    render(&app);
    CHECK(mvinnstr(4, 51, text, 45) != ERR);
    CHECK(strstr(text, "No stages recorded") != NULL);
    cleanup_app(&app);
}

static void instruction_filter(void) {
    ApplicationData app = {.config = {.show_empty_rows = true, .bar_offset = 32,
                                      .stage_width = 3}, .error = NO_ERROR};
    CHECK(command(&app, "filterinst add") == ERROR_NO_WINDOW);
    parse_input(&app, 27);
    new_window(&app);
    WindowData *win = app.windows[0];
    CHECK(command(&app, "filterinst add") == ERROR_NO_TRACE_OPEN);
    CHECK(command(&app, "filterinst") == ERROR_WRONG_AMOUNT_ARGS);
    CHECK(command(&app, "filterinst add -1") == ERROR_WRONG_ARGS);
    populate(win);
    line_of_data(win->tables_array, "L\t1025\t0\t0x30: mul a2");
    win->first_subrow = 1;
    render(&app);
    CHECK(command(&app, "filterinst mul") == NO_ERROR);
    CHECK(win->first_instruction == 1025 && win->first_subrow == 0);
    render(&app);
    char text[100];
    CHECK(mvwinnstr(win->win, 1, 0, text, 30) != ERR);
    CHECK(strstr(text, "1025 0x0000000000000030") != NULL);
    CHECK(mvwinnstr(win->win, 3, 0, text, 30) != ERR);
    CHECK(strstr(text, "add") == NULL);
    CHECK(mvinnstr(getmaxy(stdscr)-1, 0, text, 80) != ERR);
    CHECK(strstr(text, "Filtered") != NULL);
    CHECK(command(&app, "filterinst unknown") == ERROR_NO_RESULT);
    CHECK(command(&app, "findinst add") == ERROR_NO_RESULT);
    CHECK(command(&app, "filterinst mul 1") == NO_ERROR);
    CHECK(win->filtered_count == 2 && win->filtered_ids[0] == 256);
    CHECK(parse_input(&app, 'k') && win->first_instruction == 256);
    CHECK(parse_input(&app, KEY_NPAGE) && win->first_instruction == 1025);
    CHECK(command(&app, "findinst mul") == NO_ERROR);
    CHECK(command(&app, "prev") == ERROR_NO_RESULT);
    CHECK(command(&app, "filterinst add 18446744073709551615") == NO_ERROR);
    CHECK(win->filtered_count == 3 && win->filtered_ids[0] == 0);
    CHECK(command(&app, "filterinst add") == NO_ERROR);
    CHECK(win->first_instruction == 256 && win->filtered_count == 2);
    CHECK(parse_input(&app, 27) && win->filtered_ids == NULL);
    CHECK(win->first_instruction == 0 && win->first_subrow == 1 && win->first_cycle == 10);
    /* A search must skip a hidden instruction that has the same opcode. */
    get_instruction(win->tables_array, 128);
    line_of_data(win->tables_array, "L\t128\t0\t0x15: add a3");
    CHECK(command(&app, "filterinst a0") == NO_ERROR);
    CHECK(win->filtered_count == 1 && win->filtered_ids[0] == 0);
    CHECK(command(&app, "findinst add") == NO_ERROR);
    CHECK(command(&app, "next") == ERROR_NO_RESULT);
    parse_input(&app, 27);
    free(get_instruction(win->tables_array, 256)->instruction);
    get_instruction(win->tables_array, 256)->instruction = strdup("nop a0");
    get_instruction(win->tables_array, 512);
    line_of_data(win->tables_array, "L\t512\t0\t0x25: add a3");
    free(get_instruction(win->tables_array, 1025)->instruction);
    get_instruction(win->tables_array, 1025)->instruction = strdup("add a0");
    CHECK(command(&app, "filterinst a0") == NO_ERROR);
    CHECK(win->filtered_count == 3 && win->filtered_ids[2] == 1025);
    CHECK(command(&app, "findinst add") == NO_ERROR);
    CHECK(command(&app, "next") == NO_ERROR && win->first_instruction == 1025);
    CHECK(command(&app, "prev") == NO_ERROR && win->first_instruction == 0);
    CHECK(command(&app, "filterinst a3") == NO_ERROR && win->first_instruction == 128);
    cleanup_app(&app);
}

int main(void) {
    begin_screen();
    RUN(panel_lifecycle);
    RUN(stall_stage_colors);
    RUN(command_history);
    RUN(navigation_and_input);
    RUN(searches_and_trace_commands);
    RUN(horizontal_navigation);
    RUN(jump_history);
    RUN(trace_sources);
    RUN(search_highlights);
    RUN(rendering_and_resize);
    RUN(rendering_and_navigation_edges);
    RUN(long_file_names);
    RUN(marker_delta);
    RUN(saved_sessions);
    RUN(reload_dialog_on_small_terminals);
    RUN(marker_alignment);
    RUN(last_visible_cycle);
    RUN(trace_clips);
    RUN(trace_clip_many_events);
    RUN(panel_sizes);
    RUN(instruction_details);
    RUN(searchable_help);
    RUN(instruction_summary_file);
    RUN(recent_traces);
    RUN(active_cycle_picker);
    RUN(flush_navigation);
    RUN(divergence);
    RUN(compare_instructions);
    RUN(instruction_filter);
    endwin();
    delscreen(screen);
    CHECK(fclose(input) == 0 && fclose(output) == 0);
    return EXIT_SUCCESS;
}
