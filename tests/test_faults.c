#include <errno.h>
#include <stdarg.h>
#include <izumi/parser.h>
#include <limits.h>
#include <sys/stat.h>
#include "test.h"
#include "clip.h"
#include "configure.h"
#include "files.h"
#include "interact.h"

/* GNU ld wraps only application-object references. libc/ncurses/sanitizer
 * allocations remain untouched; failures are one-shot and opt-in. */
static int malloc_after = -1, realloc_after = -1, strdup_after = -1;
static int read_after = -1, fdopen_after = -1, fputs_after = -1;
static int fprintf_after = -1;
static int fwrite_after = -1;
static bool fail_stdout_write;
static int flock_after = -1;
static int calloc_after = -1;
size_t __real_fwrite(const void *, size_t, size_t, FILE *);
int __real_flock(int, int);
void *__real_malloc(size_t);
void *__real_calloc(size_t, size_t);
void *__real_realloc(void *, size_t);
char *__real_strdup(const char *);
ssize_t __real_read(int, void *, size_t);
FILE *__real_fdopen(int, const char *);
int __real_fputs(const char *, FILE *);
ErrorKind savesession_cb(ApplicationData *, const char *[]);
ErrorKind createmarker_cb(ApplicationData *, int, const char *[]);

static bool fail_now(int *remaining) {
    if (*remaining < 0) return false;
    if ((*remaining)-- > 0) return false;
    errno = ENOMEM;
    return true;
}
void *__wrap_malloc(size_t size) {
    return fail_now(&malloc_after) ? NULL : __real_malloc(size);
}
void *__wrap_calloc(size_t count, size_t size) {
    return fail_now(&calloc_after) ? NULL : __real_calloc(count, size);
}
void *__wrap_realloc(void *pointer, size_t size) {
    return fail_now(&realloc_after) ? NULL : __real_realloc(pointer, size);
}
char *__wrap_strdup(const char *text) {
    return fail_now(&strdup_after) ? NULL : __real_strdup(text);
}
ssize_t __wrap_read(int fd, void *buffer, size_t length) {
    if (!fail_now(&read_after)) return __real_read(fd, buffer, length);
    errno = EIO;
    return -1;
}
FILE *__wrap_fdopen(int fd, const char *mode) {
    return fail_now(&fdopen_after) ? NULL : __real_fdopen(fd, mode);
}
int __wrap_fputs(const char *text, FILE *file) {
    return fail_now(&fputs_after) ? EOF : __real_fputs(text, file);
}

static void session_and_window_failures(void) {
    WindowData window = {0};
    WindowData *windows[] = {&window};
    ApplicationData app = {.windows = windows, .windows_qtty = 1};
    const char *marker[] = {"1", "entry"};
    strdup_after = 0;
    CHECK(createmarker_cb(&app, 2, marker) == ERROR_ON_EXE);
    realloc_after = 0;
    CHECK(createmarker_cb(&app, 2, marker) == ERROR_ON_EXE);
    CHECK(window.marker_count == 0 && window.markers == NULL);

    char *target = trace_file("original\n");
    const char *session[] = {target};
    ApplicationData empty = {0};
    strdup_after = 4; // Fail the copy after expansion and absolute path construction.
    CHECK(savesession_cb(&empty, session) == ERROR_ON_EXE);
    fdopen_after = 0;
    CHECK(savesession_cb(&empty, session) == ERROR_ON_EXE);
    fputs_after = 0;
    CHECK(savesession_cb(&empty, session) == ERROR_ON_EXE);
    FILE *file = fopen(target, "r");
    char line[16];
    CHECK(file != NULL && fgets(line, sizeof(line), file) != NULL);
    CHECK(strcmp(line, "original\n") == 0 && fclose(file) == 0);
    remove_trace(target);

    FILE *input = tmpfile(), *output = tmpfile();
    CHECK(input != NULL && output != NULL);
    SCREEN *screen = newterm("xterm", output, input);
    CHECK(screen != NULL);
    calloc_after = 0;
    CHECK(!new_window(&empty));
    realloc_after = 0;
    CHECK(!new_window(&empty));
    CHECK(empty.windows == NULL && empty.windows_qtty == 0);
    endwin();
    delscreen(screen);
    CHECK(fclose(output) == 0 && fclose(input) == 0);
}

static void snapshot_io_failure(void) {
    char *path = trace_file("Kanata\t0004\n");
    TraceWatch file = {0};
    watch_trace(&file, strdup(path));
    InstructionTableArray tables = {0};
    get_instruction(&tables, 0);
    read_after = 0;
    CHECK(!reload_trace(&file, NULL, 0, &tables));
    CHECK(tables.tables[0]->content[0].valid);
    free_InstructionTableArray(&tables);
    free(file.path);
    remove_trace(path);
}

int __wrap_fprintf(FILE *file, const char *format, ...) {
    if (fail_now(&fprintf_after)) { errno = ENOSPC; return -1; }
    va_list args;
    va_start(args, format);
    int result = vfprintf(file, format, args);
    va_end(args);
    return result;
}

static void clip_failures(void) {
    char *source = trace_file("Kanata\t0004\nI\t0\t0\t0\nL\t0\t0\tnop\n"
                              "S\t0\t0\tF\nC\t2\nR\t0\t0\t0\n");
    InstructionTableArray tables = parse_file(source);
    char directory[] = "izumi-clip-fault-XXXXXX";
    CHECK(mkdtemp(directory) != NULL);
    char path[80];
    snprintf(path, sizeof(path), "%s/clip.kanata", directory);
    uint64_t count = 0;
    realloc_after = 0;
    CHECK(export_clip(&tables, 0, 2, 0, 0, false, path, &count) == ERROR_CLIP_WRITE);
    realloc_after = 1;
    CHECK(export_clip(&tables, 0, 2, 0, 0, true, path, &count) == ERROR_CLIP_WRITE);
    malloc_after = 0;
    CHECK(export_clip(&tables, 0, 2, 0, 0, false, path, &count) == ERROR_CLIP_WRITE);
    // Fail at every event write, from the header to retirement.
    for (int i = 0; i < 7; ++i) {
        fprintf_after = i;
        ErrorKind result = export_clip(&tables, 0, 2, 0, 0, false, path, &count);
        CHECK(fprintf_after == -1 && result == ERROR_CLIP_WRITE);
        CHECK(access(path, F_OK) == -1 && errno == ENOENT && count == 0);
    }
    CHECK(rmdir(directory) == 0);
    free_InstructionTableArray(&tables);
    remove_trace(source);
}

static void config_allocation_failures(void) {
    char *path = trace_file("set stage_width 3\nset bar_offset 10\n");
    char *copy = strdup(path);
    malloc_after = 0;
    CHECK(read_config_file(copy) == NULL);
    copy = strdup(path);
    strdup_after = 1; // Clean up the first stored command when the second fails.
    CHECK(read_config_file(copy) == NULL);
    FILE *file = fopen(path, "w");
    CHECK(file != NULL);
    for (unsigned i = 0; i < 15; ++i) CHECK(fputs("quit\n", file) >= 0);
    CHECK(fclose(file) == 0);
    copy = strdup(path);
    realloc_after = 0;
    CHECK(read_config_file(copy) == NULL);
    char **commands = read_config_file(strdup(path));
    CHECK(commands != NULL);
    ApplicationData app = {.command = strdup("old command")};
    malloc_after = 0;
    CHECK(!execute_config_commands(&app, commands) && app.command == NULL);
    /* Reading a directory opens successfully but getline fails with EISDIR. */
    CHECK(read_config_file(strdup(".")) == NULL);
    remove_trace(path);
}

static void path_allocation_failures(void) {
    char *saved_home = getenv("HOME") ? strdup(getenv("HOME")) : NULL;
    CHECK(setenv("HOME", "/temporary-home", 1) == 0);
    malloc_after = 0;
    CHECK(get_config_path() == NULL);
    malloc_after = 0;
    CHECK(expand_path("~/trace") == NULL);
    if (saved_home) { CHECK(setenv("HOME", saved_home, 1) == 0); free(saved_home); }
    else CHECK(unsetenv("HOME") == 0);
}

static void attachment_allocation_failures(void) {
    char *path = trace_file("Kanata\t0004\nI\t0\t0\t0\nS\t0\t0\tF\nC\t2\nR\t0\t0\t0\n");
    InstructionTableArray tables = {0};
    char *name = read_file(path, &tables);
    CHECK(name != NULL);
    WindowData window = {.tables_array = &tables};
    WindowData *windows[] = {&window};
    ApplicationData app = {.windows = windows, .windows_qtty = 1};
    char text[256];
    snprintf(text, sizeof(text), "attach %s", path);
    /* Command copy and path expansion each duplicate once before basename. */
    strdup_after = 2;
    CHECK(command(&app, text) == ERROR_ON_EXE);
    realloc_after = 0;
    CHECK(command(&app, text) == ERROR_ON_EXE);
    CHECK(window.lane_sources_amount == 0 && window.lane_sources == NULL);
    CHECK(get_instruction(&tables, 0)->qtty_stages == 1);
    free(app.command);
    free(name);
    free_InstructionTableArray(&tables);
    remove_trace(path);
}

static void search_allocation_failure(void) {
    InstructionTableArray tables = {0};
    get_instruction(&tables, 0);
    line_of_data(&tables, "L\t0\t0\t0x10: add a0");
    get_instruction(&tables, 1);
    line_of_data(&tables, "L\t1\t0\t0x11: nop");
    WindowData window = {.tables_array = &tables};
    WindowData *windows[] = {&window};
    ApplicationData app = {.windows = windows, .windows_qtty = 1};
    app.command = "findinst add";
    CHECK(run_command(&app) == NO_ERROR);
    app.command = "findinst nop";
    strdup_after = 0;
    CHECK(run_command(&app) == ERROR_ON_EXE);
    CHECK(strcmp(window.last_search.pattern, "add") == 0);
    CHECK(window.last_search.highlight && window.first_instruction == 0);
    free(window.last_search.pattern);
    free_InstructionTableArray(&tables);
}

static void help_prompt_allocation_failure(void) {
    ApplicationData app = {.error = NO_ERROR};
    CHECK(command(&app, "help") == NO_ERROR && app.mode == HELP);
    char *original = app.command;
    strdup_after = 0;
    CHECK(parse_input(&app, '\n'));
    CHECK(app.mode == HELP && app.command == original && app.error == ERROR_ON_EXE);
    free(app.command);
}

size_t __wrap_fwrite(const void *buffer, size_t size, size_t count, FILE *file) {
    return ((file == stdout) == fail_stdout_write) && fail_now(&fwrite_after) ? 0 :
        __real_fwrite(buffer, size, count, file);
}

static void copy_summary_io_failures(void) {
    InstructionTableArray tables;
    init_InstructionTableArray(&tables);
    get_instruction(&tables, 0);
    line_of_data(&tables, "L\t0\t0\t0x10: nop");
    WindowData win = {.tables_array = &tables};
    WindowData *windows[] = {&win};
    ApplicationData app = {.windows = windows, .windows_qtty = 1};
    char *path = trace_file("");
    CHECK(unlink(path) == 0);
    char cmd[100];
    snprintf(cmd, sizeof(cmd), "copyinst %s", path);
    app.command = cmd;
    fdopen_after = 0;
    CHECK(run_command(&app) == ERROR_ON_EXE && access(path, F_OK) == -1);
    free(path);

    FILE *capture = tmpfile();
    int saved = dup(STDOUT_FILENO);
    CHECK(capture != NULL && saved >= 0);
    CHECK(fflush(stdout) == 0 && dup2(fileno(capture), STDOUT_FILENO) >= 0);
    app.command = "copyinst";
    fail_stdout_write = true;
    fwrite_after = 0;
    CHECK(run_command(&app) == ERROR_ON_EXE);
    fail_stdout_write = false;
    CHECK(dup2(saved, STDOUT_FILENO) >= 0 && close(saved) == 0);
    rewind(capture);
    char bytes[16] = {0};
    CHECK(fread(bytes, 1, sizeof(bytes) - 1, capture) == strlen("\033]52;c;\033\\"));
    CHECK(strcmp(bytes, "\033]52;c;\033\\") == 0);
    CHECK(fclose(capture) == 0);
    free_InstructionTableArray(&tables);
}

int __wrap_flock(int fd, int operation) {
    return fail_now(&flock_after) ? -1 : __real_flock(fd, operation);
}

static void recent_state_failures(void) {
    char *old = getenv("XDG_STATE_HOME") ? strdup(getenv("XDG_STATE_HOME")) : NULL;
    char root[] = "izumi-recent-faults-XXXXXX";
    CHECK(mkdtemp(root) != NULL);
    char *absolute = realpath(root, NULL);
    CHECK(absolute != NULL && setenv("XDG_STATE_HOME", absolute, 1) == 0);
    ApplicationData app = {.persist_recent = true};
    ApplicationData disk = {0};
    flock_after = 0;
    record_recent_trace(&app, "/lock-failed");
    CHECK(app.recent_count == 1 && strcmp(app.recent_paths[0], "/lock-failed") == 0);
    load_recent_traces(&disk);
    CHECK(disk.recent_count == 0);
    fdopen_after = 0;
    record_recent_trace(&app, "/fdopen-failed");
    CHECK(app.recent_count == 2 && strcmp(app.recent_paths[1], "/lock-failed") == 0);
    load_recent_traces(&disk);
    CHECK(disk.recent_count == 0);
    record_recent_trace(&app, "/persisted");
    fwrite_after = 0;
    record_recent_trace(&app, "/write-failed");
    CHECK(app.recent_count == 4 && strcmp(app.recent_paths[0], "/write-failed") == 0);
    load_recent_traces(&disk);
    CHECK(disk.recent_count == 3 && strcmp(disk.recent_paths[0], "/persisted") == 0);
    free_recent_traces(&disk);
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/izumi/recent", absolute);
    CHECK(unlink(path) == 0 && mkfifo(path, 0600) == 0);
    load_recent_traces(&disk);
    CHECK(disk.recent_count == 0);
    CHECK(unlink(path) == 0);
    snprintf(path, sizeof(path), "%s/izumi", absolute);
    CHECK(rmdir(path) == 0 && rmdir(root) == 0);
    free_recent_traces(&app);
    free(absolute);
    if (old) { CHECK(setenv("XDG_STATE_HOME", old, 1) == 0); free(old); }
    else CHECK(unsetenv("XDG_STATE_HOME") == 0);
}

static void active_at_allocation_failure(void) {
    InstructionTableArray tables;
    init_InstructionTableArray(&tables);
    for (unsigned i = 0; i < 40; ++i) {
        char stage[40];
        get_instruction(&tables, i);
        snprintf(stage, sizeof(stage), "S\t%u\t0\tF", i);
        new_stage(&tables, 0, stage);
    }
    WindowData win = {.tables_array = &tables};
    WindowData *windows[] = {&win};
    ApplicationData app = {.windows = windows, .windows_qtty = 1, .command = "activeat 0"};
    realloc_after = 1;
    CHECK(run_command(&app) == ERROR_ON_EXE && app.active_ids == NULL);
    free_InstructionTableArray(&tables);
}

static void filter_allocation_failure(void) {
    InstructionTableArray tables;
    init_InstructionTableArray(&tables);
    for (unsigned i = 0; i < 300; ++i) {
        char stage[40];
        get_instruction(&tables, i);
        snprintf(stage, sizeof(stage), "S\t%u\t0\tF", i);
        new_stage(&tables, 0, stage);
    }
    WindowData win = {.tables_array = &tables};
    WindowData *windows[] = {&win};
    ApplicationData app = {.windows = windows, .windows_qtty = 1, .command = "filterinst nop"};
    realloc_after = 1;
    CHECK(run_command(&app) == ERROR_ON_EXE && win.filtered_ids == NULL);
    free_InstructionTableArray(&tables);
}

int main(void) {
    RUN(config_allocation_failures);
    RUN(path_allocation_failures);
    RUN(snapshot_io_failure);
    RUN(session_and_window_failures);
    RUN(clip_failures);
    RUN(attachment_allocation_failures);
    RUN(search_allocation_failure);
    RUN(help_prompt_allocation_failure);
    RUN(copy_summary_io_failures);
    RUN(recent_state_failures);
    RUN(active_at_allocation_failure);
    RUN(filter_allocation_failure);
    return EXIT_SUCCESS;
}
