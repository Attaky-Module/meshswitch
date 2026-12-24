// SPDX-License-Identifier: Apache-2.0
// Order of the flash writes, kept apart from the hardware so that power loss can be tested on a host.
#pragma once

#include <stdbool.h>

typedef struct {
    bool (*marker_present)(void);
    int  (*last_slot)(void);        // slot named by otadata, -1 when there is none
    void (*wipe)(void);             // drops what an earlier single firmware left behind
    bool (*image_ok)(int slot);
    void (*select)(int slot);       // writes otadata
    void (*write_marker)(void);
} flow_ops_t;

typedef struct {
    bool installed;
    int  last;
} flow_t;

void flow_begin(flow_t *f, const flow_ops_t *ops);

// Makes "slot" the firmware of the next restart. False when its image is damaged; nothing is
// written in that case.
bool flow_commit(flow_t *f, const flow_ops_t *ops, int slot);
