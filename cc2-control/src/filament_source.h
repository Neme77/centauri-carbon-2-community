/* Main loop only. Diagnostic observations have no authority over G-code. */
#ifndef CC2_FILAMENT_SOURCE_H
#define CC2_FILAMENT_SOURCE_H
#include <string.h>
#include <stddef.h>

enum feed_origin { FEED_UNKNOWN, FEED_EXTERNAL, FEED_CANVAS, FEED_CONFLICT };
struct feed_record {
    char uuid[128], file[256];
    enum feed_origin source;
    int live, fresh, tray, link_seen, lost, confirmed_panel_request;
    unsigned long reset, connection, channel_sample, link_sample;
    double used;
    int baseline;
};
struct feed_intent {
    char previous[128], file[256];
    enum feed_origin source;
    long long until;
    int ambiguous;
};
struct feed_monitor {
    struct feed_record job;
    struct feed_intent pending;
};
static inline void feed_request(struct feed_monitor *m, const char *old, const char *file,
                                int has_slots, long long now) {
    struct feed_intent *p = &m->pending;
    int collision = p->until > now;
    *p = (struct feed_intent){0};
    if (!file || !*file || strlen(file) >= sizeof p->file || !old || strlen(old) >= sizeof p->previous)
        return;
    strcpy(p->previous, old);
    strcpy(p->file, file);
    p->source = has_slots ? FEED_CANVAS : FEED_EXTERNAL;
    p->until = now + 30000;
    p->ambiguous = collision;
}
struct feed_sample {
    const char *uuid, *file;
    long long now;
    unsigned long reset, connection, channel_sample, link_sample;
    int active, paused, end, channel, link, have_used;
    double used;
};
static inline void feed_observe(struct feed_monitor *m, const struct feed_sample *v) {
    struct feed_record *j = &m->job;
    struct feed_intent *p = &m->pending;
    if (p->until <= v->now) *p = (struct feed_intent){0};
    j->fresh = 0;
    if (v->end) {
        if (j->live) *p = (struct feed_intent){0};
        j->live = 0;
        return;
    }
    if (!v->active || !v->uuid || !v->uuid[0] || !v->file || !v->file[0] ||
        strlen(v->uuid) >= sizeof j->uuid || strlen(v->file) >= sizeof j->file) {
        j->baseline = 0;
        return;
    }
    int reconnect = j->connection != v->connection;
    int changed = strcmp(j->uuid, v->uuid) || strcmp(j->file, v->file);
    if (!j->live || changed || (!reconnect && j->reset != v->reset)) {
        int match = !v->paused && p->until && !p->ambiguous && strcmp(p->previous, v->uuid) &&
                    !strcmp(p->file, v->file) && strcmp(j->uuid, v->uuid);
        *j = (struct feed_record){.live=1, .tray=-1, .source=match ? p->source : FEED_UNKNOWN,
                                  .confirmed_panel_request=match};
        strcpy(j->uuid,v->uuid);
        strcpy(j->file,v->file);
        *p = (struct feed_intent){0};
        reconnect = 1;
    }
    j->reset = v->reset;
    j->fresh = 1;
    if (reconnect) {
        j->connection = v->connection;
        j->channel_sample = v->channel_sample;
        j->link_sample = v->link_sample;
        j->link_seen = j->baseline = 0;
    }
    if (v->link_sample != j->link_sample) {
        j->link_sample = v->link_sample;
        if (j->link_seen && v->link == 0) j->lost = 1;
        j->link_seen = v->link == 1;
    }
    if (!v->paused && v->have_used && j->baseline && v->used > j->used &&
        v->channel_sample != j->channel_sample && v->channel >= 0 && v->channel <= 3) {
        j->tray = v->channel;
        j->source = j->source == FEED_EXTERNAL || j->source == FEED_CONFLICT ? FEED_CONFLICT : FEED_CANVAS;
    }
    if (v->paused || !v->have_used || !j->baseline) j->channel_sample = v->channel_sample;
    j->used = v->used;
    j->baseline = !v->paused && v->have_used;
}
#endif
