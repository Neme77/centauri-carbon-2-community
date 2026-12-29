/* Chamber light policy. The HTTP loop supplies observations and monotonic
 * time. No sleeps, jobs, subscriptions, file access or printer I/O here. */
#ifndef CC2_AUTO_LIGHT_H
#define CC2_AUTO_LIGHT_H
#include "print_events.h"

enum light_finish { LIGHT_KEEP, LIGHT_OFF, LIGHT_BLINK };
struct light_options {
    int idle_minutes, on_start;
    enum light_finish finish;
};
struct light_sample {
    enum pe_state native, reported;
    int status, idle, on, active;
    unsigned long changes, mqtt_session, registration, native_session;
    unsigned long reply;
    int error;
};
struct light_policy {
    struct light_sample last;
    long long observed, idle_since, start_until, finish_until, sent_at, off_until;
    int spent, printing, edges, target;
    unsigned long pending;
};

static inline void light_cancel(struct light_policy *p) {
    p->pending = 0;
    p->edges = 0;
    p->start_until = p->finish_until = 0;
}

static inline void light_override(struct light_policy *p) {
    light_cancel(p);
    p->off_until = 0;
    p->spent = 1;
}

/* A gap discards pending transitions. Preserve a manual override until a
 * confirmed busy period, even if a telemetry link briefly reconnects. */
static inline void light_gap(struct light_policy *p) {
    int spent = p->spent;
    *p = (struct light_policy){.spent = spent};
}

/* The first observed state is a baseline. No startup or reconnect replay.
 * Return -1 for no action, or one native on/off command for this pass. */
static inline int light_decide(struct light_policy *p, struct light_options opt,
                               struct light_sample s, long long now) {
    struct light_sample prev = p->last;
    if (!p->observed || now < p->observed || now - p->observed > 5000 ||
        prev.mqtt_session != s.mqtt_session || prev.registration != s.registration ||
        prev.native_session != s.native_session) {
        light_gap(p);
        prev = s;
    }
    p->observed = now;
    p->last = s;
    if (!s.idle) p->idle_since = 0;
    if (!s.on || now > p->off_until) p->off_until = 0;

    /* Count actual pin edges, including two changes in a single batch.
     * Only the one edge matching our outstanding blink step belongs to us. */
    unsigned long changed = s.changes - prev.changes;
    int ours = p->pending && changed == 1 && s.on == p->target && s.on != prev.on;
    if ((changed || prev.on != s.on) && !ours) light_override(p);

    if (s.native == PE_PRINTING) {
        if (prev.native == PE_IDLE || prev.native == PE_DONE || prev.native == PE_CANCELLED || prev.native == PE_ERROR) {
            light_cancel(p);
            if (opt.on_start) p->start_until = now + 15000;
        }
        p->finish_until = 0;
        p->spent = 0;
        if (s.reported == PE_PRINTING && s.status == 2) {
            p->printing = 1;
            if (p->start_until >= now) {
                p->start_until = 0;
                /* The pin may still read ON while our previous OFF is in
                 * flight. Order a single ON behind it on the same connection. */
                if (!s.on || p->off_until) {
                    p->off_until = 0;
                    return 1;
                }
            }
        }
        return -1;
    }
    p->start_until = 0;
    if (s.native == PE_PAUSED) {
        light_cancel(p);
        return -1;
    }
    if (s.native == PE_DONE && prev.native == PE_PRINTING && p->printing && opt.finish != LIGHT_KEEP &&
        s.reported != PE_CANCELLED && s.reported != PE_ERROR && s.reported != PE_PAUSED)
        p->finish_until = now + 15000;
    p->printing = 0;
    if (!s.idle) {
        /* MQTT can trail the completion notification by a few seconds. Do
         * not start a pattern until both sources and both heaters agree. */
        if (p->edges || (s.status != 1 && s.status != 2) || s.native != PE_DONE || s.reported == PE_CANCELLED ||
            s.reported == PE_ERROR || s.reported == PE_PAUSED || now > p->finish_until)
            light_cancel(p);
        if (s.active) p->spent = 0;
        return -1;
    }
    if (!p->idle_since) p->idle_since = now;
    if (p->finish_until) {
        int finish = s.native == PE_DONE && now <= p->finish_until;
        p->finish_until = 0;
        if (finish && !p->spent) {
            p->spent = 1;
            if (!s.on) return -1;
            /* Two visible flashes from an initially lit chamber, ending off.
             * A plain shutoff has no follow-up commands. */
            if (opt.finish == LIGHT_BLINK) p->edges = 4;
            return 0;
        }
    }
    if (p->edges) {
        if (!p->pending || now - p->sent_at > 4000 ||
            (s.reply == p->pending && s.error != 0)) {
            light_cancel(p);
            return -1;
        }
        if (s.reply != p->pending || s.on != p->target || now - p->sent_at < 1500) return -1;
        --p->edges;
        p->pending = 0;
        return !s.on;
    }
    if (!p->spent && opt.idle_minutes && now - p->idle_since >= opt.idle_minutes * 60000LL) {
        p->spent = 1;
        if (s.on) return 0;
    }
    return -1;
}
#endif
