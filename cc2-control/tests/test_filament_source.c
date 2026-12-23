#include <assert.h>
#include "../src/filament_source.h"
int main(void){
    struct feed_monitor m={0};
    struct feed_sample v={.uuid="u1",.file="test.gcode",.connection=1,.active=1,.have_used=1,.channel=-1,.now=100};
    feed_request(&m,"previous",v.file,0,50);
    feed_observe(&m,&v);
    assert(m.job.source==FEED_EXTERNAL);
    v.link_sample++;v.link=1;v.used=2;
    feed_observe(&m,&v);
    v.paused=1;feed_observe(&m,&v);
    v.paused=0;feed_observe(&m,&v);
    assert(m.job.source==FEED_EXTERNAL);
    v.link_sample++;v.link=0;v.channel_sample++;v.channel=2;v.used++;
    feed_observe(&m,&v);
    assert(m.job.source==FEED_CONFLICT && m.job.lost);
    v.link_sample++;v.link=1;feed_observe(&m,&v);
    assert(m.job.lost);
    v.uuid="u2";feed_observe(&m,&v);
    assert(m.job.source==FEED_UNKNOWN && !m.job.lost);
    v.used++;feed_observe(&m,&v);
    assert(m.job.source==FEED_UNKNOWN);
    v.channel_sample++;v.used++;feed_observe(&m,&v);
    assert(m.job.source==FEED_CANVAS && m.job.tray==2);
    v.channel_sample++;v.channel=-1;v.used++;feed_observe(&m,&v);
    v.connection++;feed_observe(&m,&v);
    assert(m.job.source==FEED_CANVAS && !m.job.lost);
    v.end=1;feed_observe(&m,&v);
    assert(!m.job.live);
    v.end=0;v.uuid="u3";
    feed_request(&m,"u2",v.file,0,101);feed_request(&m,"u2",v.file,1,102);
    feed_observe(&m,&v);assert(m.job.source==FEED_UNKNOWN);
    feed_request(&m,"u3",v.file,0,103);v.uuid="u4";v.now=50000;
    feed_observe(&m,&v);assert(m.job.source==FEED_UNKNOWN);
    feed_request(&m,"u4","different.gcode",0,50001);v.uuid="u5";v.now=50002;
    feed_observe(&m,&v);assert(m.job.source==FEED_UNKNOWN);
    v.active=0;feed_observe(&m,&v);
    assert(!m.job.fresh);
    v.active=1;v.channel_sample++;feed_observe(&m,&v);
    v.used++;feed_observe(&m,&v);
    assert(m.job.fresh && m.job.source==FEED_UNKNOWN);
    return 0;
}
