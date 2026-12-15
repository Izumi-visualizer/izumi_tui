#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "help.h"
#include "i18n.h"

typedef struct {
    const char *label;
    const char *description;
    const char *prompt;
    const char *usage;
    const char *example;
} HelpEntry;

/* Prompt strings have a trailing space when the user can add arguments.
 * A NULL prompt identifies a keyboard shortcut rather than a command. */
static const HelpEntry help_entries[] = {
    {":help", N_("Browse commands and keyboard shortcuts."), "help"},
    {":open / :o", N_("Open a trace in the focused panel."), "open ",
        ":open <path>", ":open core.kanata"},
    {":attach / :at", N_("Attach lanes from another trace to the focused panel."), "attach ",
        ":attach <path>", ":attach fpu.kanata"},
    {":findpc", N_("Find an instruction by its program counter."), "findpc ",
        ":findpc <address>", ":findpc 0x80000000"},
    {":findinst", N_("Find an instruction by its disassembly."), "findinst ",
        ":findinst <pattern>", ":findinst addi"},
    {":next", N_("Go to the next search match."), "next"},
    {":prev", N_("Go to the previous search match."), "prev"},
    {":newpanel / :n", N_("Create a trace panel."), "newpanel"},
    {":panelcmd j", N_("Focus the next panel."), "panelcmd j"},
    {":panelcmd k", N_("Focus the previous panel."), "panelcmd k"},
    {":closepanel / :c", N_("Close the focused panel or the panel at an index."), "closepanel ",
        ":closepanel [index]", ":closepanel 0"},
    {":closeallpanels / :ca", N_("Close all trace panels."), "closeallpanels"},
    {":panelsync", N_("Scroll all panels together."), "panelsync"},
    {":paneldesync", N_("Scroll only the focused panel."), "paneldesync"},
    {":toggleemptyrows", N_("Toggle the display of empty instruction rows."), "toggleemptyrows"},
    {":set show_empty_rows", N_("Show or hide empty instruction rows."), "set show_empty_rows ",
        ":set show_empty_rows <on|off>", ":set show_empty_rows off"},
    {":set bar_offset", N_("Set the width of the instruction sidebar."), "set bar_offset ",
        ":set bar_offset <width>", ":set bar_offset 40"},
    {":set stage_width", N_("Set the width of each cycle cell."), "set stage_width ",
        ":set stage_width <width>", ":set stage_width 4"},
    {":set color", N_("Set an element's foreground, background and optional bold style."), "set color ",
        ":set color <element> <foreground> <background> [bold]", ":set color text white black bold"},
    {":createmarker / :cmark / :createtimeline / :ctime",
        N_("Add a marker at a cycle or at the left edge."), "createmarker ",
        ":createmarker [cycle [name]]", ":createmarker 120"},
    {":movemarker / :mvmark / :movetimeline / :mvtime",
        N_("Move a marker to another cycle."), "movemarker ",
        ":movemarker <index> <cycle>", ":movemarker 0 125"},
    {":removemarker / :rmmark / :removetimeline / :rmtime",
        N_("Remove a marker by its index."), "removemarker ",
        ":removemarker <index>", ":removemarker 0"},
    {":markerdelta", N_("Show the cycle distance between two markers."), "markerdelta ",
        ":markerdelta <index> <index>", ":markerdelta 0 1"},
    {":jumpmarker", N_("Jump to a marker's cycle."), "jumpmarker ",
        ":jumpmarker <index>", ":jumpmarker 0"},
    {":alignmarkers", N_("Align two panels at their respective markers."), "alignmarkers ",
        ":alignmarkers <marker> <panel> <marker>", ":alignmarkers 0 1 0"},
    {":unalignmarkers", N_("Return to absolute cycle labels."), "unalignmarkers"},
    {":exportclip", N_("Export a trace excerpt between markers."), "exportclip ",
        ":exportclip <marker> <marker> <path> [before [after]]", ":exportclip 0 1 clip.kanata 5 10"},
    {":recent", N_("Browse recently opened traces."), "recent"},
    {":sources", N_("Show or hide attached trace sources."), "sources"},
    {":savesession", N_("Save the current trace session."), "savesession ",
        ":savesession <path>", ":savesession debug.session"},
    {":opensession", N_("Restore a saved trace session."), "opensession ",
        ":opensession <path>", ":opensession debug.session"},
    {":set watch_files", N_("Watch open traces for changes."), "set watch_files ",
        ":set watch_files <on|off>", ":set watch_files on"},
    {":set show_stalls", N_("Show or hide stall lanes in the focused panel."), "set show_stalls ",
        ":set show_stalls <on|off>", ":set show_stalls off"},
    {":maximize", N_("Toggle fullscreen for the focused panel."), "maximize"},
    {":resizepanel", N_("Set the focused panel's share of the screen."), "resizepanel ",
        ":resizepanel <percent|equal>", ":resizepanel 70"},
    {":gotocycle", N_("Jump to an absolute cycle without changing instruction rows."), "gotocycle ",
        ":gotocycle <cycle>", ":gotocycle 120500"},
    {":autocycle", N_("Follow the visible instructions' cycles again."), "autocycle"},
    {":back", N_("Return to the position before the last jump."), "back"},
    {":forward", N_("Repeat a jump after going back."), "forward"},
    {":nohighlight", N_("Clear search highlighting."), "nohighlight"},
    {":filterinst", N_("Show matching instructions and optional context."), "filterinst ",
        ":filterinst <text> [context]", ":filterinst vsetvli 2"},
    {":activeat", N_("List instructions with an active stage at a cycle."), "activeat ",
        ":activeat <cycle>", ":activeat 120500"},
    {":copyinst", N_("Copy the selected instruction's details to the clipboard or a file."), "copyinst",
        ":copyinst [path]", ":copyinst instruction.txt"},
    {":finddivergence", N_("Jump to the first PC divergence between two panels."), "finddivergence",
        ":finddivergence [panel]", ":finddivergence 1"},
    {":compareinst", N_("Compare the two selected instructions side by side."), "compareinst",
        ":compareinst [panel]", ":compareinst 1"},
    {":nextflush", N_("Jump to the next flush burst."), "nextflush"},
    {":prevflush", N_("Jump back to a flush burst."), "prevflush"},
    {":quit / :q", N_("Exit Izumi."), "quit"},
    {"j / k", N_("Move down or up by instruction. The arrow keys also work."),
        NULL, NULL, "10j"},
    {"J / K", N_("Scroll down or up by display row, including inside tall instructions."),
        NULL, NULL, "10J"},
    {"PageDown / PageUp", N_("Scroll down or up by a page.")},
    {"h / l", N_("Scroll left or right by cycle. The arrow keys also work."), NULL, NULL, "50l"},
    {"H / L", N_("Scroll left or right by a cycle page.")},
    {"n / N", N_("Go to the next or previous search match.")},
    {"Enter", N_("Inspect the selected instruction.")},
    {"Up / Down in command mode", N_("Recall commands from history.")},
    {":", N_("Enter command mode.")},
    {"Tab", N_("Accept a completion in command mode.")},
    {"Esc", N_("Leave command mode or close help.")},
};

ErrorKind help_cb(ApplicationData *app_data) {
    app_data->help_query[0] = '\0';
    app_data->help_selection = 0;
    app_data->mode = HELP;
    return NO_ERROR;
}

static bool contains(const char *text, const char *query) {
    size_t length = strlen(query);
    for (; *text; ++text)
        if (strncasecmp(text, query, length) == 0) return true;
    return false;
}

static size_t help_matches(const ApplicationData *app_data, const HelpEntry *matches[]) {
    size_t count = 0;
    const char *query = app_data->help_query;
    for (size_t i = 0; i < sizeof(help_entries) / sizeof(help_entries[0]); ++i) {
        const HelpEntry *entry = &help_entries[i];
        if (!*query || contains(entry->label, query) ||
            contains(entry->description, query) || contains(_(entry->description), query) ||
            (entry->usage && contains(entry->usage, query)) ||
            (entry->example && contains(entry->example, query)))
            matches[count++] = entry;
    }
    return count;
}

void handle_help_input(ApplicationData *app_data, int ch) {
    size_t length = strlen(app_data->help_query);
    size_t selected = app_data->help_selection;
    const HelpEntry *matches[sizeof(help_entries) / sizeof(help_entries[0])];

    switch (ch) {
        case 27: // Escape
            app_data->mode = NORMAL;
            break;
        case KEY_UP:
            if (selected > 0) --app_data->help_selection;
            return;
        case KEY_DOWN:
            if (selected + 1 < help_matches(app_data, matches)) ++app_data->help_selection;
            return;
        case '\n':
        case KEY_ENTER: {
            if (selected >= help_matches(app_data, matches) || !matches[selected]->prompt)
                return;
            char *prompt = strdup(matches[selected]->prompt);
            if (!prompt) {
                app_data->error = ERROR_ON_EXE;
                return;
            }
            free(app_data->command);
            app_data->command = prompt;
            app_data->mode = COMMAND;
            break;
        }
        case KEY_BACKSPACE:
        case 127:
        case '\b':
            if (length > 0) app_data->help_query[length - 1] = '\0';
            app_data->help_selection = 0;
            return;
        default:
            if (ch >= 0 && ch <= 255 && isprint((unsigned char)ch) &&
                length + 1 < sizeof(app_data->help_query)) {
                app_data->help_query[length] = ch;
                app_data->help_query[length + 1] = '\0';
                app_data->help_selection = 0;
            }
            return;
    }
    // Remove help's stdscr content before the trace panels are staged again.
    werase(stdscr);
}

void render_help(ApplicationData *app_data) {
    const HelpEntry *matches[sizeof(help_entries) / sizeof(help_entries[0])];
    size_t count = help_matches(app_data, matches);
    size_t selected = app_data->help_selection;
    int height = getmaxy(stdscr);
    int width = getmaxx(stdscr) - 1; // Avoid wrapping into the following row.
    int first_row = height >= 8 ? 7 : 3;

    werase(stdscr);
    enable_colors_app(app_data, COLOR_STATUS);
    mvaddnstr(0, 0, _("Izumi help"), width);
    disable_colors_app(app_data, COLOR_STATUS);
    if (height > 1) {
        mvaddnstr(1, 0, _("Filter: "), width);
        addnstr(app_data->help_query, width - getcurx(stdscr));
    }
    const char *hint = _("Up/Down: select  Enter: copy command  Esc: close");
    if (app_data->error == NO_ERROR) {
        mvaddnstr(2, 0, hint, width);
    } else {
        enable_colors_app(app_data, COLOR_ERROR_TEXT);
        mvaddnstr(2, 0, _(error_msg[app_data->error]), width);
        disable_colors_app(app_data, COLOR_ERROR_TEXT);
        app_data->error = NO_ERROR;
    }

    if (count == 0) {
        mvaddnstr(3, 0, _("No matching commands or shortcuts"), width);
    } else {
        if (height >= 8) {
            const HelpEntry *entry = matches[selected];
            mvaddnstr(3, 0, _(entry->description), width);
            if (entry->usage) mvaddnstr(4, 0, entry->usage, width);
            if (entry->example) mvaddnstr(5, 0, entry->example, width);
        }
        if (height > first_row) {
            size_t visible = height - first_row;
            size_t start = (selected / visible) * visible;
            for (size_t i = start; i < count && i - start < visible; ++i) {
                int row = first_row + (i - start);
                mvaddnstr(row, 0, i == selected ? "> " : "  ", width);
                addnstr(matches[i]->label, width - getcurx(stdscr));
            }
        }
    }
    wnoutrefresh(stdscr);
    doupdate();
}
/*
 * This file is part of Izumi.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 */
