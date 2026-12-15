/* SPDX-License-Identifier: GPL-3.0-or-later */

#ifndef CLIP_H
#define CLIP_H

#include <stdint.h>
#include <izumi/data_structs.h>
#include "error.h"

// Export complete staged instructions intersecting the inclusive interval,
// plus neighboring staged instructions in instruction-ID order.
ErrorKind export_clip(const InstructionTableArray *tables, uint64_t start,
                      uint64_t end, uint64_t before, uint64_t after,
                      bool merge_lanes, const char *path, uint64_t *exported);

#endif
