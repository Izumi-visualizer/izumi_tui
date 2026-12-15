/* This file is part of Izumi, licensed under GPL-3.0-or-later. */

#include "window.h"
#include "utils.h"

#include <fcntl.h>
#include <inttypes.h>
#include <libgen.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SESSION_HEADER "IZUMI-SESSION 1\n"

/* Numeric records are space-separated. Length-prefixed strings preserve
 * whitespace and filenames that cannot be represented as a single line. */
static bool read_numbers(FILE *file, uint64_t *values, size_t count) {
    char line[128];
    if (fgets(line, sizeof(line), file) == NULL) return false;
    char *end = strchr(line, '\n');
    if (end == NULL) return false;
    *end = '\0';
    char *next = line;
    for (size_t i = 0; i < count; ++i)
        if (!parse_u64(strsep(&next, " "), &values[i])) return false;
    return next == NULL;
}

static bool write_string(FILE *file, const char *text) {
    if (text == NULL) text = "";
    size_t length = strlen(text);
    return fprintf(file, "%zu\n", length) >= 0 &&
        fwrite(text, 1, length, file) == length && fputc('\n', file) != EOF;
}

static bool fits_in_file(FILE *file, uint64_t bytes) {
    struct stat status;
    off_t offset = ftello(file);
    return offset >= 0 && fstat(fileno(file), &status) == 0 &&
        status.st_size >= offset && bytes <= (uintmax_t)(status.st_size - offset);
}

static char *read_string(FILE *file) {
    uint64_t length;
    if (!read_numbers(file, &length, 1) || length >= SIZE_MAX ||
        !fits_in_file(file, length + 1)) return NULL;
    char *text = malloc((size_t)length + 1);
    if (text == NULL) return NULL;
    if (fread(text, 1, length, file) != length ||
        memchr(text, '\0', length) != NULL || fgetc(file) != '\n') {
        free(text);
        return NULL;
    }
    text[length] = '\0';
    return text;
}

static char *join_path(const char *directory, const char *path) {
    size_t length = strlen(directory);
    const char *separator = length != 0 && directory[length - 1] == '/' ? "" : "/";
    size_t size = length + strlen(separator) + strlen(path) + 1;
    char *full = malloc(size);
    if (full != NULL) snprintf(full, size, "%s%s%s", directory, separator, path);
    return full;
}

static char *absolute_path(const char *path) {
    char *copy = strdup(path);
    if (copy == NULL) return NULL;
    char *name = file_basename(path);
    char *directory = realpath(dirname(copy), NULL);
    free(copy);
    char *absolute = directory == NULL || name == NULL ? NULL : join_path(directory, name);
    free(directory);
    free(name);
    return absolute;
}

static char *session_path(const char *argument) {
    char *expanded = expand_path(argument);
    char *path = expanded != NULL && *expanded != '\0' ? absolute_path(expanded) : NULL;
    free(expanded);
    return path;
}

/* Both inputs are canonical; split only on whole directory components. */
static char *relative_path(const char *directory, const char *path) {
    size_t common = 1;
    for (size_t i = 1; directory[i] != '\0' && directory[i] == path[i]; ++i)
        if (directory[i] == '/') common = i + 1;
    size_t dir_length = strlen(directory);
    if (strncmp(directory, path, dir_length) == 0 && path[dir_length] == '/')
        common = dir_length + 1;
    size_t parents = common < dir_length;
    for (size_t i = common; i < dir_length; ++i)
        if (directory[i] == '/') ++parents;
    char *relative = malloc(3 * parents + strlen(path + common) + 1);
    if (relative == NULL) return NULL;
    for (size_t i = 0; i < parents; ++i) memcpy(relative + 3*i, "../", 3);
    strcpy(relative + 3*parents, path + common);
    return relative;
}

static bool write_source(FILE *file, const char *directory, const char *target,
                         const TraceWatch *watch, const char *title) {
    if (watch->path == NULL) return title == NULL && write_string(file, "") && write_string(file, "");
    // Keep symlinks used as source names so a workspace can move as a unit.
    char *absolute = absolute_path(watch->path);
    char *resolved = realpath(watch->path, NULL);
    char *relative = absolute != NULL && strcmp(absolute, target) != 0 &&
        (resolved == NULL || strcmp(resolved, target) != 0) ?
        relative_path(directory, absolute) : NULL;
    bool written = relative != NULL && write_string(file, relative) && write_string(file, title);
    free(relative);
    free(resolved);
    free(absolute);
    return written;
}

static bool write_session(FILE *file, const ApplicationData *app,
                          const char *directory, const char *target) {
    if (fputs(SESSION_HEADER, file) == EOF ||
        fprintf(file, "%" PRIu64 " %" PRIu64 " %u %u\n", app->windows_qtty,
                app->window_focused, app->windows_synced, app->config.show_empty_rows) < 0)
        return false;
    for (uint64_t i = 0; i < app->windows_qtty; ++i) {
        const WindowData *win = app->windows[i];
        if (fprintf(file, "%" PRIu64 " %" PRIu64 " %" PRIu64 " %" PRIu64 " %zu\n",
                    win->first_instruction, win->first_subrow, win->first_cycle,
                    win->lane_sources_amount, win->marker_count) < 0 ||
            !write_source(file, directory, target, &win->trace_watch, win->filename))
            return false;
        for (size_t j = 0; j < win->lane_sources_amount; ++j)
            if (!write_source(file, directory, target, &win->attached_watches[j], win->lane_sources[j].name))
                return false;
        for (size_t j = 0; j < win->marker_count; ++j)
            if (fprintf(file, "%" PRIu64 "\n", win->markers[j].cycle) < 0 ||
                !write_string(file, win->markers[j].name)) return false;
    }
    return true;
}

ErrorKind savesession_cb(ApplicationData *app, const char *argv[]) {
    char *target = session_path(argv[0]);
    if (target == NULL) return ERROR_ON_EXE;
    char *directory = strdup(target);
    if (directory == NULL) {
        free(target);
        return ERROR_ON_EXE;
    }
    const char *parent = dirname(directory);
    char *temporary = join_path(parent, ".izumi-session-XXXXXX");
    int fd = temporary == NULL ? -1 : mkstemp(temporary);
    FILE *file = fd < 0 ? NULL : fdopen(fd, "w");
    bool saved = false;
    if (file != NULL) {
        saved = write_session(file, app, parent, target);
        if (fclose(file) != 0) saved = false;
        if (saved) saved = rename(temporary, target) == 0;
    } else if (fd >= 0) {
        close(fd);
    }
    if (!saved && fd >= 0) unlink(temporary);
    free(temporary);
    free(directory);
    free(target);
    return saved ? NO_ERROR : ERROR_ON_EXE;
}

static bool read_source(FILE *file, const char *directory, bool allow_empty,
                        TraceWatch *watch, char **title) {
    char *saved = read_string(file);
    char *name = read_string(file);
    bool valid = false;
    if (saved != NULL && name != NULL) {
        if (*saved == '\0') {
            valid = allow_empty && *name == '\0';
        } else if (*saved != '/' && *name != '\0') {
            char *path = join_path(directory, saved);
            if (check_file(path).is_file) {
                watch_trace(watch, path);
                *title = name;
                name = NULL;
                valid = true;
            } else {
                free(path);
            }
        }
    }
    free(saved);
    free(name);
    return valid;
}

static bool read_panel(FILE *file, WindowData *win, const char *directory) {
    uint64_t fields[5];
    if (!read_numbers(file, fields, 5) || fields[3] > UINT32_MAX ||
        !read_source(file, directory, fields[3] == 0, &win->trace_watch, &win->filename))
        return false;
    win->first_instruction = fields[0];
    win->first_subrow = fields[1];
    win->first_cycle = fields[2];
    if (fields[3] != 0) {
        if (!fits_in_file(file, fields[3])) return false;
        win->lane_sources = calloc(fields[3], sizeof(*win->lane_sources));
        win->attached_watches = calloc(fields[3], sizeof(*win->attached_watches));
        if (win->lane_sources == NULL || win->attached_watches == NULL) return false;
        for (size_t i = 0; i < fields[3]; ++i) {
            if (!read_source(file, directory, false, &win->attached_watches[i], &win->lane_sources[i].name))
                return false;
            ++win->lane_sources_amount;
        }
    }
    if (fields[4] != 0) {
        if (fields[4] > SIZE_MAX / sizeof(*win->markers) ||
            !fits_in_file(file, fields[4])) return false;
        win->markers = calloc(fields[4], sizeof(*win->markers));
        if (win->markers == NULL) return false;
        for (size_t i = 0; i < fields[4]; ++i) {
            Marker *marker = &win->markers[i];
            if (!read_numbers(file, &marker->cycle, 1) ||
                (i != 0 && win->markers[i-1].cycle > marker->cycle)) return false;
            char *name = read_string(file);
            if (name == NULL) return false;
            if (strpbrk(name, "\r\n\t") != NULL) {
                free(name);
                return false;
            }
            if (*name == '\0') free(name);
            else marker->name = name;
            ++win->marker_count;
        }
    }
    return true;
}

static bool read_session(FILE *file, ApplicationData *staged, const char *directory) {
    char header[sizeof(SESSION_HEADER)];
    uint64_t fields[4];
    if (fgets(header, sizeof(header), file) == NULL || strcmp(header, SESSION_HEADER) != 0 ||
        !read_numbers(file, fields, 4) || fields[1] >= (fields[0] == 0 ? 1 : fields[0]) ||
        fields[2] > 1 || fields[3] > 1) return false;

    for (uint64_t i = 0; i < fields[0]; ++i)
        if (!new_window(staged) || !read_panel(file, staged->windows[i], directory))
            return false;
    if (fgetc(file) != EOF || ferror(file)) return false;
    for (uint64_t i = 0; i < staged->windows_qtty; ++i) {
        WindowData *win = staged->windows[i];
        if (win->trace_watch.path != NULL &&
            !reload_trace(&win->trace_watch, win->attached_watches,
                          win->lane_sources_amount, win->tables_array)) return false;
    }
    staged->window_focused = fields[1];
    staged->windows_synced = fields[2];
    staged->config.show_empty_rows = fields[3];
    return true;
}

ErrorKind opensession_cb(ApplicationData *app, const char *argv[]) {
    char *path = session_path(argv[0]);
    int fd = path == NULL ? -1 : open(path, O_RDONLY | O_NONBLOCK);
    struct stat status;
    FILE *file = fd >= 0 && fstat(fd, &status) == 0 && S_ISREG(status.st_mode) ?
        fdopen(fd, "r") : NULL;
    ApplicationData staged = {0};
    bool loaded = false;
    if (file != NULL) {
        loaded = read_session(file, &staged, dirname(path));
        fclose(file);
    } else if (fd >= 0) {
        close(fd);
    }
    free(path);
    if (!loaded) {
        close_all_panels(&staged);
        return ERROR_ON_EXE;
    }
    close_all_panels(app);
    app->windows = staged.windows;
    app->windows_qtty = staged.windows_qtty;
    app->window_focused = staged.window_focused;
    app->windows_synced = staged.windows_synced;
    app->config.show_empty_rows = staged.config.show_empty_rows;
    app->show_marker_delta = false;
    return NO_ERROR;
}
