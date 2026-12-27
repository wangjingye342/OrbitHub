#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// Per-user, local only. Use exclusively on one background queue. Open on
// opt-in, release immediately on opt-out. Returns events after the baseline.
void *oh_agents_open(const char *home);
void oh_agents_close(void *handle);
// Buffers are UTF-8, NUL-terminated, sizes 32/32/512/160 respectively.
// Returns 1 for one event, 0 when idle, -1 without a compatible source.
int oh_agents_poll(void *handle, int titles, char *agent, char *event, char *title, char *eventId);

#ifdef __cplusplus
}
#endif
