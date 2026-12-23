/* 02.02.00.03 Community, ARM hard float. Built into the private reactor.
 * No object is owned here. Retained addresses are identity values only.
 * Only dereference live callback arguments and their verified owners. */
#include "../dispatch.h"
#include "s9_lines.h"

typedef unsigned int addr;
_Static_assert(sizeof(void *) == sizeof(addr) && sizeof(addr) == 4, "ARM32");
static addr word(addr p) { return __atomic_load_n((const addr *)p,__ATOMIC_RELAXED); }
static unsigned byte(addr p) {
    return __atomic_load_n((const unsigned char *)p,__ATOMIC_RELAXED);
}
static double now(void) { return ((double (*)(void))0x35cfc0u)(); }

static struct {
    struct fs_context ctx;
    struct fs_file file;
    addr sd, stats, dispatch, device, protocol;
    unsigned good, after_start;
    double last;
} state;
#define ctx528 state.ctx
static unsigned lock, dropped;

/* Print dispatcher and device controller can overlap. Do not wait, allocate,
 * log or perform I/O in a callback. Any missed notification revokes authority. */
static void revoke(void) {
    fs_invalidate(&ctx528);
    state.good=state.after_start=0;
}
static int enter(void) {
    if (__atomic_exchange_n(&lock,1,__ATOMIC_ACQUIRE)) {
        __atomic_store_n(&dropped,1,__ATOMIC_RELEASE);
        return 0;
    }
    if (__atomic_exchange_n(&dropped,0,__ATOMIC_ACQ_REL)) revoke();
    return 1;
}
static void leave(void) { __atomic_store_n(&lock,0,__ATOMIC_RELEASE); }
static int fresh(double t) {
    /* The factory controller sleeps 100 ms between reads. Never bridge a
     * scheduling gap >2 seconds, a failed read, or a discontinuous clock. */
    return state.good && t>=state.last && t-state.last<=2.0;
}
static int bypass(addr dev,addr protocol) {
    if (!dev || !protocol || word(dev+0x3c8)!=1) return 0;
    addr status=protocol+0xe8;
    return byte(status+0x6c)==0 && byte(status+0x88)==1 &&
           word(status+0x610)==~0u && byte(status+0xa5)==0;
}

void feed_sample(addr dev,unsigned read_ok) {
    if (!enter()) return;
    addr protocol=dev ? word(dev) : 0;
    double t=now();
    if (read_ok!=1 || !bypass(dev,protocol) || !(t>0.0)) {
        fs_link_event(&ctx528,FS_NO_SAMPLE,1);
        revoke();
    } else {
        if (state.device!=dev || state.protocol!=protocol || !fresh(t)) revoke();
        state.device=dev;
        state.protocol=protocol;
        state.last=t;
        if (state.good<2) ++state.good;
        if (ctx528.job.phase==FS_RUNNING) state.after_start=1;
        fs_link_event(&ctx528,FS_DOWN,0); /* Canvas down, positive FDS reply */
    }
    leave();
}
void feed_canvas(void) {
    if (!enter()) return;
    /* Canvas controller selected, even if its first read will fail. */
    revoke();
    fs_link_event(&ctx528,FS_NO_SAMPLE,1);
    leave();
}
void feed_change(void) {
    if (!enter()) return;
    /* Do not treat a mapping reset before file selection as evidence. */
    if (ctx528.job.phase>=FS_OPEN && ctx528.job.phase<=FS_PAUSED) revoke();
    leave();
}
void feed_end(void) {
    if (!enter()) return;
    fs_finish(&ctx528,state.file.generation);
    fs_s9_leave(&state.file);
    state.sd=state.stats=state.dispatch=state.after_start=0;
    leave();
}
void feed_pause(addr stats) {
    if (!enter()) return;
    if (state.stats==stats) fs_pause(&ctx528,state.file.generation);
    else revoke();
    state.after_start=0;
    leave();
}
static int from_zero(addr sd) {
    return sd && !word(sd+0x1b0) && !word(sd+0x1b4) && !byte(sd+0x64);
}
/* Successful VirtualSD::_load_file, after set_current_file returned.
 * Bind positive pre-open evidence locally. No synthetic producer ticket. */
void feed_open(addr sd) {
    if (!enter()) return;
    int eligible=(ctx528.job.phase==FS_DONE || ctx528.job.phase==FS_IDLE) &&
        !ctx528.pending.token && state.good==2 && fresh(now()) && from_zero(sd);
    state.sd=sd;
    state.stats=sd ? word(sd+0x10) : 0;
    state.dispatch=sd ? word(sd+0x20) : 0;
    state.after_start=0;
    state.file=fs_loaded(&ctx528,0,0);
    if (eligible && state.file.generation && state.stats && state.dispatch) {
        ctx528.job.via=FS_NATIVE_FDS;
        ctx528.job.source=FS_EXTERNAL;
        ctx528.job.uncertain=0;
    }
    leave();
}
static int same(addr sd) {
    return sd && sd==state.sd && word(sd+0x10)==state.stats &&
           word(sd+0x20)==state.dispatch && !byte(sd+0x64);
}
void feed_start(addr sd) {
    if (!enter()) return;
    int resume=ctx528.job.phase==FS_PAUSED;
    if (!same(sd) || (!resume && (ctx528.job.phase!=FS_OPEN || !from_zero(sd))) ||
        state.good!=2 || !fresh(now())) revoke();
    fs_started(&ctx528,state.file.generation,!sd || byte(sd+0x64));
    state.after_start=0;
    leave();
}

/* GCC ARM frame records of the hash-pinned controller, innermost first.
 * Only read a parent after BOTH its exact call site and its fixed frame
 * extent agree. No search, variable depth or retained stack addresses. */
static int exact_string(addr obj, const char *literal, unsigned length) {
    if (word(obj+4)!=length) return 0;
    addr p=word(obj);
    if (!p) return 0;
    for (unsigned i=0;i<length;i++) if (byte(p+i)!=(unsigned char)literal[i]) return 0;
    return 1;
}
static int direct_s9(addr obj) {
    addr p=word(obj);
    unsigned n=word(obj+4), i=0;
    if (!p || n<7 || n>512) return 0;
    while (i<n && (byte(p+i)==' ' || byte(p+i)=='\t')) i++;
    if (n-i<7 || byte(p+i)!='G' || byte(p+i+1)!='1' ||
        byte(p+i+2)!='8' || byte(p+i+3)!='0') return 0;
    i+=4;
    if (byte(p+i)!=' ' && byte(p+i)!='\t') return 0;
    while (i<n && (byte(p+i)==' ' || byte(p+i)=='\t')) i++;
    if (n-i<2 || byte(p+i)!='S' || byte(p+i+1)!='9') return 0;
    i+=2;
    while (i<n && (byte(p+i)==' ' || byte(p+i)=='\t' || byte(p+i)=='\r')) i++;
    return i==n || byte(p+i)==';';
}
static int direct_residual(addr fp) {
    static const struct { addr pc, span; } parent[]={
        {0x5ded6c+0x3c,32}, {0x60dac8+0x4c,32}, {0x1bde0c+0x54,24},
        {0x1ab914+0x950,904}, /* process_commands, inner vector */
        {0x1a2c5c+0xc8,272}, {0x654d30+0x34,16}, {0x3e8ddc+0x16c,96},
        {0x3e8778+0x3c,32}, {0x3f4f7c+0x4c,32}, {0x1bde0c+0x54,24},
        {0x1ab914+0x950,904}, /* process_commands, real file line */
        {0x1a2d9c+0x18c,168}, {0x4c5ba8+0xb88,9536}
    };
    addr frames[sizeof(parent)/sizeof(parent[0])];
    for (unsigned i=0;i<sizeof(parent)/sizeof(parent[0]);i++) {
        if (word(fp)!=parent[i].pc || word(fp-4)!=fp+parent[i].span) return 0;
        fp+=parent[i].span;
        frames[i]=fp;
    }
    addr sd=word(fp-0x2520);
    if (!same(sd) || byte(sd+0x1c9)!=1 || word(frames[6]-0x40)!=9 ||
        word(frames[3]-0x358)!=state.dispatch || word(frames[10]-0x358)!=state.dispatch ||
        word(frames[11]-0x94)!=fp-0x2500 || !direct_s9(fp-0x2500)) return 0;
    /* Only the unique residual in the actual S9 expansion, never the manual
     * command, a different template or a user-edited sequence. */
    addr vector=word(frames[3]-0x35c);
    if (vector!=frames[4]-0x10) return 0;
    addr begin=word(vector), end=word(vector+4);
    if (!begin || end<begin || end-begin!=S9_COUNT*24 ||
        word(frames[3]-0x2a8)!=begin+S9_INDEX*24) return 0;
    for (unsigned i=0;i<S9_COUNT;i++)
        if (!exact_string(begin+i*24,s9_text+s9_offset[i],s9_offset[i+1]-s9_offset[i])) return 0;
    return 1;
}
/* Executed only when ELEGOO itself would enter the residual cleaning body.
 * Return 1 to continue, 0 to take ELEGOO's own no-cleanup path. */
unsigned feed_residual(addr fp) {
    if (!enter()) return 1;
    unsigned keep=1;
    addr dev=word(fp-0x78);
    if (ctx528.job.via==FS_NATIVE_FDS && ctx528.job.phase==FS_RUNNING &&
        !ctx528.job.uncertain && !ctx528.job.lost && !ctx528.job.consumed &&
        dev && dev==state.device && word(dev)==state.protocol &&
        direct_residual(fp)) {
        if (state.good!=2 || !state.after_start || !fresh(now()) ||
            !bypass(dev,state.protocol) || byte(state.protocol+0xe8+0x61a)!=1 ||
            word(dev+0x148)!=word(dev+0x14c)) revoke();
        fs_s9_enter(&ctx528,&state.file,1);
        keep=fs_step(&ctx528,&state.file,1)!=FS_SKIP_EXTERNAL;
        fs_s9_leave(&state.file);
    }
    if (__atomic_load_n(&dropped,__ATOMIC_ACQUIRE)) keep=1;
    leave();
    return keep;
}
