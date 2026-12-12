/* SPDX-License-Identifier: GPL-3.0-or-later */

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>

#include "clip.h"

typedef enum { BEGIN, STAGE_START, STAGE_END, FINISH } EventKind;

typedef struct {
    uint64_t cycle, id, lane;
    size_t sequence;
    EventKind kind;
    const Instruction *instruction;
    const char *name;
} ClipEvent;

typedef struct {
    uint32_t source;
    uint64_t lane;
} ClipLane;

typedef struct {
    ClipEvent *events;
    size_t count, capacity;
    ClipLane *lanes;
    size_t lane_count;
    uint64_t instructions;
    bool merge_lanes;
} Clip;

static uint64_t stage_end(const Stage *stage) {
    return stage->duration > UINT64_MAX-stage->cycle ?
        UINT64_MAX : stage->cycle+stage->duration;
}

static bool intersects(const Instruction *inst, uint64_t start, uint64_t end) {
    uint64_t first = UINT64_MAX, last = 0;
    for (uint64_t i = 0; i < inst->qtty_stages; ++i) {
        const Stage *stage = &inst->stages[i];
        if (stage->cycle < first) first = stage->cycle;
        uint64_t finish = stage->open ? UINT64_MAX : stage_end(stage);
        if (finish > last) last = finish;
    }
    return first <= end && last >= start;
}

static bool add_event(Clip *clip, ClipEvent event) {
    if (clip->count == clip->capacity) {
        size_t limit = SIZE_MAX/sizeof(*clip->events);
        size_t capacity = clip->capacity == 0 ? 64 :
            (clip->capacity > limit/2 ? limit : clip->capacity*2);
        if (capacity <= clip->capacity) return false;
        ClipEvent *events = realloc(clip->events, capacity*sizeof(*events));
        if (events == NULL) return false;
        clip->events = events;
        clip->capacity = capacity;
    }
    event.sequence = clip->count;
    clip->events[clip->count++] = event;
    return true;
}

static bool clip_lane(Clip *clip, const Stage *stage, uint64_t *lane) {
    *lane = stage->lane;
    if (!clip->merge_lanes) return true;
    for (size_t i = 0; i < clip->lane_count; ++i) {
        if (clip->lanes[i].source == stage->source && clip->lanes[i].lane == stage->lane) {
            *lane = i;
            return true;
        }
    }
    if (clip->lane_count == SIZE_MAX/sizeof(*clip->lanes)) return false;
    ClipLane *lanes = realloc(clip->lanes, (clip->lane_count+1)*sizeof(*lanes));
    if (lanes == NULL) return false;
    clip->lanes = lanes;
    *lane = clip->lane_count;
    clip->lanes[clip->lane_count++] = (ClipLane){stage->source, stage->lane};
    return true;
}

static bool add_instruction(Clip *clip, const Instruction *inst) {
    uint64_t id = clip->instructions++;
    uint64_t first = UINT64_MAX, last = 0;
    bool finished = inst->finished;
    for (uint64_t i = 0; i < inst->qtty_stages; ++i) {
        const Stage *stage = &inst->stages[i];
        if (stage->cycle < first) first = stage->cycle;
        uint64_t end = stage_end(stage);
        if (end > last) last = end;
        if (stage->open) finished = false;
    }
    if (!add_event(clip, (ClipEvent){.cycle = first, .id = id, .kind = BEGIN,
                                    .instruction = inst})) return false;

    for (uint64_t i = 0; i < inst->qtty_stages; ++i) {
        const Stage *stage = &inst->stages[i];
        ClipEvent event = {.cycle = stage->cycle, .id = id, .name = stage->name,
                           .kind = STAGE_START};
        if (!clip_lane(clip, stage, &event.lane) || !add_event(clip, event)) return false;
        if (!stage->open) {
            event.cycle = stage_end(stage);
            event.kind = STAGE_END;
            if (!add_event(clip, event)) return false;
        }
    }
    return !finished || add_event(clip, (ClipEvent){.cycle = last, .id = id,
                                  .kind = FINISH, .instruction = inst});
}

static ErrorKind collect_clip(Clip *clip, const InstructionTableArray *tables,
                              uint64_t start, uint64_t end, uint64_t before, uint64_t after) {
    uint64_t position = 0, first = UINT64_MAX, last = 0;
    for (uint64_t t = 0; t < tables->qtty_tables; ++t) {
        const InstructionTable *table = tables->tables[t];
        if (table == NULL) continue;
        for (size_t i = 0; i < sizeof(table->content)/sizeof(*table->content); ++i) {
            const Instruction *inst = &table->content[i];
            if (!inst->valid || inst->qtty_stages == 0) continue;
            if (intersects(inst, start, end)) {
                if (first == UINT64_MAX) first = position;
                last = position;
            }
            ++position;
        }
    }
    if (first == UINT64_MAX) return ERROR_CLIP_EMPTY;

    uint64_t from = before > first ? 0 : first-before;
    uint64_t to = after >= position-1-last ? position-1 : last+after;
    position = 0;
    for (uint64_t t = 0; t < tables->qtty_tables && position <= to; ++t) {
        const InstructionTable *table = tables->tables[t];
        if (table == NULL) continue;
        for (size_t i = 0; i < sizeof(table->content)/sizeof(*table->content) && position <= to; ++i) {
            const Instruction *inst = &table->content[i];
            if (!inst->valid || inst->qtty_stages == 0) continue;
            if (position >= from &&
                (position < first || position > last || intersects(inst, start, end)) &&
                !add_instruction(clip, inst)) return ERROR_CLIP_WRITE;
            ++position;
        }
    }
    return NO_ERROR;
}

static int compare_events(const void *left, const void *right) {
    const ClipEvent *a = left, *b = right;
    if (a->cycle != b->cycle) return a->cycle < b->cycle ? -1 : 1;
    return (a->sequence > b->sequence) - (a->sequence < b->sequence);
}

static bool write_clip(FILE *file, const Clip *clip) {
    if (fprintf(file, "Kanata\t0004\nC=\t%" PRIu64 "\n", clip->events[0].cycle) < 0)
        return false;
    uint64_t cycle = clip->events[0].cycle, retired = 0;
    for (size_t i = 0; i < clip->count; ++i) {
        const ClipEvent *event = &clip->events[i];
        if (event->cycle != cycle &&
            fprintf(file, "C\t%" PRIu64 "\n", event->cycle-cycle) < 0) return false;
        cycle = event->cycle;
        const Instruction *inst = event->instruction;
        switch (event->kind) {
            case BEGIN:
                if (fprintf(file, "I\t%" PRIu64 "\t%" PRIu64 "\t0\n", event->id, event->id) < 0)
                    return false;
                if (inst->instruction != NULL && *inst->instruction != '\0' &&
                    fprintf(file, "L\t%" PRIu64 "\t0\t%s%s%s\n", event->id,
                            inst->mem_addr ? inst->mem_addr : "",
                            inst->mem_addr ? ": " : "", inst->instruction) < 0) return false;
                break;
            case STAGE_START:
            case STAGE_END:
                if (fprintf(file, "%c\t%" PRIu64 "\t%" PRIu64 "\t%s\n",
                            event->kind == STAGE_START ? 'S' : 'E',
                            event->id, event->lane, event->name) < 0) return false;
                break;
            case FINISH:
                if (fprintf(file, "R\t%" PRIu64 "\t%" PRIu64 "\t%d\n",
                            event->id, retired, inst->flushed ? 1 : 0) < 0) return false;
                if (!inst->flushed) ++retired;
                break;
        }
    }
    return true;
}

static ErrorKind save_clip(const char *path, const Clip *clip) {
    // Write in the destination directory and publish only a complete file.
    // link() also protects against concurrent writers and existing symlinks.
    const char suffix[] = ".izumi-clip-XXXXXX";
    const char *slash = strrchr(path, '/');
    size_t prefix = slash == NULL ? 0 : (size_t)(slash-path)+1;
    char *temp = malloc(prefix+sizeof(suffix));
    if (temp == NULL) return ERROR_CLIP_WRITE;
    memcpy(temp, path, prefix);
    memcpy(temp+prefix, suffix, sizeof(suffix));
    ErrorKind result = ERROR_CLIP_WRITE;
    int fd = mkstemp(temp);
    if (fd >= 0) {
        FILE *file = fdopen(fd, "w");
        if (file == NULL) close(fd);
        else {
            bool written = write_clip(file, clip);
            if (fclose(file) == 0 && written) {
                if (link(temp, path) == 0) result = NO_ERROR;
                else if (errno == EEXIST) result = ERROR_CLIP_EXISTS;
            }
        }
        unlink(temp);
    }
    free(temp);
    return result;
}

ErrorKind export_clip(const InstructionTableArray *tables, uint64_t start,
                      uint64_t end, uint64_t before, uint64_t after,
                      bool merge_lanes, const char *path, uint64_t *exported) {
    Clip clip = {.merge_lanes = merge_lanes};
    ErrorKind result = collect_clip(&clip, tables, start, end, before, after);
    if (result == NO_ERROR) {
        qsort(clip.events, clip.count, sizeof(*clip.events), compare_events);
        result = save_clip(path, &clip);
    }
    if (result == NO_ERROR) *exported = clip.instructions;
    free(clip.lanes);
    free(clip.events);
    return result;
}
