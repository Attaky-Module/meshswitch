// SPDX-License-Identifier: Apache-2.0
#include "flow.h"

void flow_begin(flow_t *f, const flow_ops_t *ops)
{
    f->installed = ops->marker_present();
    f->last = -1;
    if (f->installed) {
        f->last = ops->last_slot();
    } else {
        ops->wipe();
    }
}

bool flow_commit(flow_t *f, const flow_ops_t *ops, int slot)
{
    if (!ops->image_ok(slot)) {
        return false;
    }
    if (slot != f->last) {
        ops->select(slot);
        f->last = slot;
    }
    // The marker goes last: until it is valid the bootloader starts nothing but the chooser.
    if (!f->installed) {
        ops->write_marker();
        f->installed = true;
    }
    return true;
}
