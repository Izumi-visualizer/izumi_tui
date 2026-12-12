#include <errno.h>
#include <limits.h>
#include <sys/stat.h>
#include "test.h"
#include "configure.h"
#include "files.h"

/* GNU ld wraps only application-object references. libc/ncurses/sanitizer
 * allocations remain untouched; failures are one-shot and opt-in. */
static int malloc_after = -1, realloc_after = -1, strdup_after = -1;
static int fdopen_after = -1, fwrite_after = -1, flock_after = -1;
void *__real_malloc(size_t);
void *__real_realloc(void *, size_t);
char *__real_strdup(const char *);
FILE *__real_fdopen(int, const char *);
size_t __real_fwrite(const void *, size_t, size_t, FILE *);
int __real_flock(int, int);

static bool fail_now(int *remaining) {
    if (*remaining < 0) return false;
    if ((*remaining)-- > 0) return false;
    errno = ENOMEM;
    return true;
}
void *__wrap_malloc(size_t size) {
    return fail_now(&malloc_after) ? NULL : __real_malloc(size);
}
void *__wrap_realloc(void *pointer, size_t size) {
    return fail_now(&realloc_after) ? NULL : __real_realloc(pointer, size);
}
char *__wrap_strdup(const char *text) {
    return fail_now(&strdup_after) ? NULL : __real_strdup(text);
}
FILE *__wrap_fdopen(int fd, const char *mode) {
    return fail_now(&fdopen_after) ? NULL : __real_fdopen(fd, mode);
}
size_t __wrap_fwrite(const void *buffer, size_t size, size_t count, FILE *file) {
    return fail_now(&fwrite_after) ? 0 : __real_fwrite(buffer, size, count, file);
}
int __wrap_flock(int fd, int operation) {
    return fail_now(&flock_after) ? -1 : __real_flock(fd, operation);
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

int main(void) {
    RUN(config_allocation_failures);
    RUN(path_allocation_failures);
    RUN(recent_state_failures);
    return EXIT_SUCCESS;
}
