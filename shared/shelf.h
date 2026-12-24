#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

// All strings UTF-8. Call these from the native UI. No clipboard is involved.
// 32 hex chars, plus the trailing zero. NULL is returned for invalid inputs.
// The returned pointers here and below are borrowed. Copy before the next
// call to that function on the same thread. Item accessors refer to the
// snapshot taken by mi_shelf_count(), invalidated by the next count or
// session change. Use revision before/after enumerating to detect changes.
const char *mi_shelf_pair_key(const char *code);
const char *mi_shelf_new_key(void);
int mi_shelf_valid_key(const char *key);

// root = dedicated private app data folder for this shelf. Empty key selects
// an isolated local-only shelf. Use a group key or a derived pair key to sync.
// peerIP optionally supplements LAN discovery. Safe to repeat on each tick.
void mi_shelf_configure(const char *root, const char *key, const char *peerIP);
void mi_shelf_stop(void);
// A nonzero return means queued for validation, not yet committed.
// UI preflight. Disk capacity and source access are checked by the worker.
// Pending includes in-flight copies, so scoped URL grants may be released
// only once this number reaches zero.
int mi_shelf_available(void);
int mi_shelf_pending_imports(void);
int mi_shelf_add(const char *absolutePath);
int mi_shelf_remove(const char *id);
int mi_shelf_count(void);
const char *mi_shelf_id(int index);
const char *mi_shelf_path(int index);
const char *mi_shelf_name(int index);
uint64_t mi_shelf_size(int index);
int mi_shelf_peers(void);
int mi_shelf_needs_access(void);
uint64_t mi_shelf_revision(void);
const char *mi_shelf_status(void); // Short Chinese text incl. errors and transfers
#ifdef __cplusplus
}
#endif
