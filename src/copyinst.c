/* SPDX-License-Identifier: GPL-3.0-or-later */

#include "window.h"
#include "files.h"

#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>

/* Preserve UTF-8 bytes and keep each trace field on a single text line. */
static void write_field(FILE *stream, const char *text) {
    if (text == NULL) return;
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p)
        fputc(*p < 32 || *p == 127 ? ' ' : *p, stream);
}

static bool write_summary(FILE *stream, WindowData *win, Instruction *inst) {
    fprintf(stream, "Instruction %" PRIu64 "\nPC: ", win->first_instruction);
    write_field(stream, inst->mem_addr);
    fputs("\nDisassembly: ", stream);
    write_field(stream, inst->instruction);
    fputs("\nStages:\n", stream);
    for (uint64_t i = 0; i < inst->qtty_stages; ++i) {
        Stage *stage = &inst->stages[i];
        fputs("  ", stream);
        write_field(stream, stage->name);
        fprintf(stream, " | source %" PRIu32 ", lane %" PRIu64
                " | start %" PRIu64 " | ", stage->source, stage->lane,
                stage->cycle);
        if (stage->open)
            fputs("open\n", stream);
        else
            fprintf(stream, "duration %" PRIu64 "\n", stage->duration);
    }
    return !ferror(stream);
}

static bool send_clipboard(const unsigned char *text, size_t length) {
    static const char base64[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (fputs("\033]52;c;", stdout) == EOF) return false;
    bool ok = true;
    for (size_t i = 0; i < length;) {
        unsigned value = (unsigned)text[i++] << 16;
        bool second = i < length;
        if (second) value |= (unsigned)text[i++] << 8;
        bool third = i < length;
        if (third) value |= text[i++];
        char group[] = {base64[value >> 18], base64[(value >> 12) & 63],
                        second ? base64[(value >> 6) & 63] : '=',
                        third ? base64[value & 63] : '='};
        if (fwrite(group, 1, sizeof(group), stdout) != sizeof(group)) {
            ok = false;
            break;
        }
    }
    /* Terminate the control string even when a write failed partway through. */
    if (fputs("\033\\", stdout) == EOF) ok = false;
    return fflush(stdout) == 0 && ok;
}

static bool save_summary(const char *arg, WindowData *win, Instruction *inst) {
    char *path = expand_path(arg);
    if (path == NULL) return false;
    int fd = open(path, O_WRONLY | O_CREAT | O_EXCL, 0600);
    bool ok = false;
    if (fd >= 0) {
        FILE *file = fdopen(fd, "w");
        if (file != NULL) {
            ok = write_summary(file, win, inst);
            if (fclose(file) != 0) ok = false;
        } else {
            close(fd);
        }
        if (!ok) unlink(path);
    }
    free(path);
    return ok;
}

ErrorKind copyinst_cb(ApplicationData *app, int argc, const char *argv[]) {
    if (argc > 1) return ERROR_WRONG_AMOUNT_ARGS;
    if (app->windows == NULL) return ERROR_NO_WINDOW;
    WindowData *win = app->windows[app->window_focused];
    Instruction *inst = instruction_at(win, win->first_instruction);
    if (inst == NULL || !inst->valid) return ERROR_NO_RESULT;

    if (argc == 1) {
        if (!save_summary(argv[0], win, inst)) return ERROR_ON_EXE;
        app->copy_notice = _("Instruction summary saved");
    } else {
        char *text = NULL;
        size_t length = 0;
        FILE *buffer = open_memstream(&text, &length);
        if (buffer == NULL) return ERROR_ON_EXE;
        bool ok = write_summary(buffer, win, inst);
        if (fclose(buffer) != 0) ok = false;
        if (ok) ok = send_clipboard((const unsigned char *)text, length);
        free(text);
        if (!ok) return ERROR_ON_EXE;
        app->copy_notice = _("Instruction summary sent to terminal clipboard");
    }
    return NO_ERROR;
}
