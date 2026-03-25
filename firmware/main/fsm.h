#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "events.h"

typedef uint8_t state_id_t;

// One row in a transition table.
// guard == NULL  → always fires
// action == NULL → no side-effect on transition
typedef struct {
    state_id_t   from;
    event_id_t   event;
    state_id_t   to;
    void       (*action)(void *ctx);
    bool       (*guard)(void *ctx);
} fsm_transition_t;

typedef struct {
    state_id_t              current;
    const fsm_transition_t *table;
    int                     table_len;
    void                   *ctx;
} fsm_t;

// Initialise FSM; sets current state to `initial`.
void fsm_init(fsm_t *fsm, state_id_t initial,
              const fsm_transition_t *table, int table_len,
              void *ctx);

// Dispatch an event. Scans the table for the first matching
// (current, event) row whose guard passes, fires its action,
// and advances the state.
// Returns true if a transition occurred.
bool fsm_dispatch(fsm_t *fsm, event_id_t event);

// Current state accessor.
static inline state_id_t fsm_state(const fsm_t *fsm) { return fsm->current; }
