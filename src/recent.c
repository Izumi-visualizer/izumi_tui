/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "window.h"
#include "command_tree.h"

#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>

CommandFixedArglistCallback open_cb;

static bool state_directory(char path[PATH_MAX]) {
    const char *state = getenv("XDG_STATE_HOME");
    int size;
    if (state != NULL && state[0] == '/') {
        size = snprintf(path, PATH_MAX, "%s/izumi", state);
    } else {
        const char *home = getenv("HOME");
        if (home == NULL || home[0] != '/') return false;
        size = snprintf(path, PATH_MAX, "%s/.local/state/izumi", home);
    }
    return size >= 0 && size < PATH_MAX;
}

static void create_state_directory(char *path) {
    for (char *p = path + 1; *p; ++p) {
        if (*p != '/') continue;
        *p = '\0';
        mkdir(path, 0700);
        *p = '/';
    }
    mkdir(path, 0700);
}

void free_recent_traces(ApplicationData *app) {
    while (app->recent_count > 0) free(app->recent_paths[--app->recent_count]);
}

static void read_recent(ApplicationData *app, int dir) {
    int fd = openat(dir, "recent", O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return;
    struct stat status;
    FILE *stream = NULL;
    if (fstat(fd, &status) == 0 && S_ISREG(status.st_mode)) stream = fdopen(fd, "r");
    if (stream == NULL) {
        close(fd);
        return;
    }
    char path[PATH_MAX];
    size_t length = 0;
    int byte;
    while (app->recent_count < RECENT_LIMIT &&
           (byte = fgetc(stream)) != EOF && length < sizeof(path)) {
        path[length++] = byte;
        if (byte != '\0') continue;
        if (path[0] == '/') {
            char *entry = strdup(path);
            if (entry == NULL) break;
            app->recent_paths[app->recent_count++] = entry;
        }
        length = 0;
    }
    fclose(stream);
}

void load_recent_traces(ApplicationData *app) {
    char directory[PATH_MAX];
    if (!state_directory(directory)) return;
    int dir = open(directory, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dir < 0) return;
    read_recent(app, dir);
    close(dir);
}

static void prepend_recent(ApplicationData *app, char *path) {
    size_t i = 0;
    while (i < app->recent_count && strcmp(app->recent_paths[i], path) != 0) ++i;
    if (i == RECENT_LIMIT) --i;
    if (i == app->recent_count) ++app->recent_count;
    else free(app->recent_paths[i]);
    memmove(app->recent_paths + 1, app->recent_paths, i * sizeof(*app->recent_paths));
    app->recent_paths[0] = path;
}

static void save_recent(ApplicationData *app, int dir, const char *directory) {
    char temp[PATH_MAX];
    int size = snprintf(temp, sizeof(temp), "%s/.recent-XXXXXX", directory);
    if (size < 0 || size >= (int)sizeof(temp)) return;
    int fd = mkstemp(temp);
    if (fd < 0) return;
    FILE *stream = fdopen(fd, "w");
    bool ok = stream != NULL;
    if (stream != NULL) {
        for (size_t i = 0; i < app->recent_count; ++i) {
            size_t length = strlen(app->recent_paths[i]) + 1;
            if (fwrite(app->recent_paths[i], 1, length, stream) != length) {
                ok = false;
                break;
            }
        }
        if (fclose(stream) != 0) ok = false;
    } else {
        close(fd);
    }
    if (!ok || renameat(AT_FDCWD, temp, dir, "recent") != 0) unlink(temp);
}

void record_recent_trace(ApplicationData *app, const char *path) {
    if (!app->persist_recent) return;
    char *entry = strdup(path);
    if (entry == NULL) return;
    char directory[PATH_MAX];
    if (state_directory(directory)) {
        create_state_directory(directory);
        int dir = open(directory, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (dir >= 0) {
            /* Serialize read, update and atomic replacement across processes. */
            if (flock(dir, LOCK_EX) == 0) {
                ApplicationData stored = {0};
                read_recent(&stored, dir);
                for (size_t i = 0; i < app->recent_count && stored.recent_count < RECENT_LIMIT; ++i) {
                    char *previous = app->recent_paths[i];
                    bool found = false;
                    for (size_t j = 0; j < stored.recent_count; ++j)
                        if (strcmp(previous, stored.recent_paths[j]) == 0) found = true;
                    if (!found) {
                        stored.recent_paths[stored.recent_count++] = previous;
                        app->recent_paths[i] = NULL;
                    }
                }
                free_recent_traces(app);
                memcpy(app->recent_paths, stored.recent_paths, sizeof(stored.recent_paths));
                app->recent_count = stored.recent_count;
                prepend_recent(app, entry);
                save_recent(app, dir, directory);
                close(dir);
                return;
            }
            close(dir);
        }
    }
    prepend_recent(app, entry);
}

ErrorKind recent_cb(ApplicationData *app) {
    app->showing_recent = true;
    app->recent_selected = 0;
    return NO_ERROR;
}

void recent_trace_input(ApplicationData *app, int ch) {
    switch (ch) {
        case KEY_UP:
        case 'k':
            if (app->recent_selected > 0) --app->recent_selected;
            break;
        case KEY_DOWN:
        case 'j':
            if (app->recent_selected + 1 < app->recent_count) ++app->recent_selected;
            break;
        case '\n':
        case KEY_ENTER:
            if (app->recent_count > 0) {
                const char *args[] = {app->recent_paths[app->recent_selected]};
                app->showing_recent = false;
                app->error = open_cb(app, args);
            }
            break;
        case 27:
            app->showing_recent = false;
            break;
        default:
            break;
    }
}

void render_recent_traces(ApplicationData *app) {
    int rows = getmaxy(stdscr), columns = getmaxx(stdscr);
    werase(stdscr);
    mvwaddnstr(stdscr, 0, 0, _("Recent traces"), columns - 1);
    if (rows > 2 && app->recent_count == 0)
        mvwaddnstr(stdscr, 1, 0, _("No recent traces"), columns - 1);
    size_t page = rows > 2 ? (size_t)(rows - 2) : 1;
    size_t start = app->recent_selected / page * page;
    for (size_t i = start; i < app->recent_count && i - start < page && rows > 2; ++i) {
        const char *path = app->recent_paths[i];
        size_t length = strlen(path), available = columns > 4 ? (size_t)(columns - 3) : 0;
        if (available == 0) break;
        int row = 1 + (int)(i - start);
        mvwaddch(stdscr, row, 0, i == app->recent_selected ? '>' : ' ');
        if (length > available) {
            path += length - available + 1;
            while (((unsigned char)*path & 0xc0) == 0x80) ++path;
            mvwaddch(stdscr, row, 1, '~');
        }
        char display[PATH_MAX];
        size_t j = 0;
        for (; path[j] && j < available; ++j) {
            unsigned char byte = path[j];
            display[j] = byte < 32 || byte == 127 ? '?' : byte;
        }
        display[j] = '\0';
        mvwaddnstr(stdscr, row, 2, display, (int)available);
    }
    if (rows > 1)
        mvwaddnstr(stdscr, rows - 1, 0, _("Up/Down: select   Enter: open   Esc: close"),
                   columns - 1);
    wnoutrefresh(stdscr);
    doupdate();
}
