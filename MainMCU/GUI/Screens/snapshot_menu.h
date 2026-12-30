/*
 * Snapshots 2.0 overlay menu (Build 013): copy snapshot, revert active snapshot to
 * its saved state, and toggle "edit affects all snapshots".
 */

#ifndef __SNAPSHOT_MENU_H
#define __SNAPSHOT_MENU_H

#include "GUI.h"
#include "DIALOG.h"
#include <stdint.h>

/* Open the menu for snapshot `source_snap` (0..3). Returns 1 on success. */
uint8_t SnapshotMenuOpen(uint8_t source_snap);
uint8_t SnapshotMenuIsOpen(void);
void SnapshotMenuClose(void);

#endif
