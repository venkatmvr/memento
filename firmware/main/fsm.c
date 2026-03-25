// fsm.c — generic table-driven FSM engine

#include "fsm.h"
#include "esp_log.h"

static const char *TAG = "fsm";

void fsm_init(fsm_t *fsm, state_id_t initial,
              const fsm_transition_t *table, int table_len,
              void *ctx) {
    fsm->current   = initial;
    fsm->table     = table;
    fsm->table_len = table_len;
    fsm->ctx       = ctx;
}

bool fsm_dispatch(fsm_t *fsm, event_id_t event) {
    for (int i = 0; i < fsm->table_len; i++) {
        const fsm_transition_t *t = &fsm->table[i];
        if (t->from != fsm->current) continue;
        if (t->event != event)       continue;
        if (t->guard && !t->guard(fsm->ctx)) continue;

        ESP_LOGD(TAG, "state %u + event %u → %u", fsm->current, event, t->to);
        fsm->current = t->to;
        if (t->action) t->action(fsm->ctx);
        return true;
    }
    return false;
}
