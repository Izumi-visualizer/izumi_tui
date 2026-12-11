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

#include <izumi/parser.h>

#include <dirent.h>
#include <sys/stat.h>
#include <stdbool.h>
#include <limits.h>
#include <libgen.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <pwd.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include "files.h"

char *expand_path(const char *in) {
    if (in == NULL) return NULL;
    if (in[0] != '~') return strdup(in);

    const char *slash = strchr(in + 1, '/');
    size_t length = slash ? (size_t)(slash - in - 1) : strlen(in + 1);
    char user[256];
    // Never expand a truncated username into a different user's home.
    if (length >= sizeof(user)) return NULL;
    memcpy(user, in + 1, length);
    user[length] = '\0';
    const char *home;
    if (length == 0) home = getenv("HOME");
    else {
        struct passwd *pw = getpwnam(user);
        home = pw ? pw->pw_dir : NULL;
    }
    if (home == NULL || *home == '\0') return NULL;
    const char *rest = slash ? slash : "";
    char *out = malloc(strlen(home) + strlen(rest) + 1);
    if (out == NULL) return NULL;
    strcpy(out, home);
    strcat(out, rest);
    return out;
}


FileData check_file(const char *path) {
    FileData file_data = { .exists = false };
    
    if (path == NULL) return file_data;

    struct stat s;
    if (stat(path, &s) == 0) {
        file_data.exists = true;
        file_data.is_file = S_ISREG(s.st_mode);
    }

    return file_data;
}

char *file_basename(const char *path) {
    // basename() may modify the input string, so we need to make a copy
    char *scratchpad_path = strdup(path);
    if (scratchpad_path == NULL) return NULL;
    char *filename_basename = basename(scratchpad_path);
    char *filename = strdup(filename_basename);
    free(scratchpad_path);
    return filename;
}

char *read_file(const char * path, InstructionTableArray *tables_array) {
    FileData file_data = check_file(path);

    if (file_data.exists && file_data.is_file) {
        free_InstructionTableArray(tables_array);

        *tables_array = parse_file(path);

        return file_basename(path);
    }

    return NULL;
}

static bool instruction_exists(InstructionTableArray *array, uint64_t id) {
    return array->tables != NULL && id/256 < array->qtty_tables &&
           array->tables[id/256] != NULL &&
           array->tables[id/256]->content[id%256].valid;
}

static void append_stage(Instruction *instruction, const Stage *stage,
                         uint32_t source) {
    if (instruction->qtty_stages % 10 == 0)
        instruction->stages = realloc(instruction->stages,
            (instruction->qtty_stages + 10) * sizeof(Stage));

    Stage *copy = &instruction->stages[instruction->qtty_stages++];
    *copy = *stage;
    copy->source = source;
    copy->name = stage->name ? strdup(stage->name) : NULL;
}

static void merge_trace(InstructionTableArray *tables_array,
                        InstructionTableArray attached, uint32_t source) {
    for (uint64_t t = 0; t < attached.qtty_tables; ++t) {
        if (attached.tables[t] == NULL) continue;
        for (uint64_t j = 0; j < 256; ++j) {
            Instruction *from = &attached.tables[t]->content[j];
            if (!from->valid) continue;

            uint64_t id = t*256 + j;
            bool existed = instruction_exists(tables_array, id);
            Instruction *to = get_instruction(tables_array, id);

            if (!existed) {
                to->mem_addr = from->mem_addr ? strdup(from->mem_addr) : NULL;
                to->instruction = from->instruction ? strdup(from->instruction) : NULL;
                to->finished = from->finished;
                to->flushed = from->flushed;
            }

            for (uint64_t k = 0; k < from->qtty_stages; ++k)
                append_stage(to, &from->stages[k], source);
        }
    }

    free_InstructionTableArray(&attached);
}

void attach_trace(const char *path, InstructionTableArray *tables_array,
                  uint32_t source) {
    merge_trace(tables_array, parse_file(path), source);
}

void watch_trace(TraceWatch *watch, char *path) {
    free(watch->path);
    *watch = (TraceWatch){.path = path};
    if (path != NULL) stat(path, &watch->observed);
}

static bool same_version(const struct stat *a, const struct stat *b) {
    return a->st_dev == b->st_dev && a->st_ino == b->st_ino &&
           a->st_size == b->st_size &&
           a->st_mtim.tv_sec == b->st_mtim.tv_sec &&
           a->st_mtim.tv_nsec == b->st_mtim.tv_nsec &&
           a->st_ctim.tv_sec == b->st_ctim.tv_sec &&
           a->st_ctim.tv_nsec == b->st_ctim.tv_nsec;
}

bool trace_changed(TraceWatch *watch) {
    struct stat current;
    if (watch->path == NULL || stat(watch->path, &current) != 0 ||
        !S_ISREG(current.st_mode) || same_version(&watch->observed, &current))
        return false;
    watch->observed = current;
    return true;
}

static bool copy_snapshot(int input, FILE *snapshot, const struct stat *observed) {
    char buffer[64 * 1024];
    struct stat current;
    if (fstat(input, &current) != 0 || !S_ISREG(current.st_mode) ||
        !same_version(observed, &current)) return false;

    // Copy only the observed length, even if a writer keeps appending.
    off_t remaining = current.st_size;
    while (remaining > 0) {
        size_t length = remaining > (off_t)sizeof(buffer) ? sizeof(buffer) : (size_t)remaining;
        ssize_t got = read(input, buffer, length);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0 || fwrite(buffer, 1, (size_t)got, snapshot) != (size_t)got)
            return false;
        remaining -= got;
    }

    return fflush(snapshot) == 0 && fstat(input, &current) == 0 &&
           same_version(observed, &current);
}

static bool validate_snapshot(const char *path) {
    // libizumi's parser calls exit() on bad input. Validate the very same
    // bytes in a child before parsing in the TUI process.
    pid_t child = fork();
    if (child == 0) {
        close(STDOUT_FILENO);
        close(STDERR_FILENO);
        InstructionTableArray tables = parse_file(path);
        free_InstructionTableArray(&tables);
        exit(EXIT_SUCCESS);
    }
    if (child < 0) return false;

    int status;
    pid_t waited;
    do {
        waited = waitpid(child, &status, 0);
    } while (waited < 0 && errno == EINTR);
    return waited == child && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static bool parse_snapshot(const TraceWatch *watch, InstructionTableArray *tables) {
    int input = open(watch->path, O_RDONLY | O_NONBLOCK);
    if (input < 0) return false;

    FILE *snapshot = tmpfile();
    bool copied = snapshot != NULL && copy_snapshot(input, snapshot, &watch->observed);
    close(input);
    if (snapshot == NULL) return false;

    char path[64];
    snprintf(path, sizeof(path), "/proc/self/fd/%d", fileno(snapshot));
    bool valid = copied && validate_snapshot(path);
    if (valid) *tables = parse_file(path);
    fclose(snapshot);
    return valid;
}

bool reload_trace(const TraceWatch *primary, const TraceWatch *attached,
                  size_t count, InstructionTableArray *tables) {
    InstructionTableArray replacement;
    if (!parse_snapshot(primary, &replacement)) return false;
    for (size_t i = 0; i < count; ++i) {
        InstructionTableArray lanes;
        if (!parse_snapshot(&attached[i], &lanes)) {
            free_InstructionTableArray(&replacement);
            return false;
        }
        merge_trace(&replacement, lanes, i + 1);
    }
    free_InstructionTableArray(tables);
    *tables = replacement;
    return true;
}
