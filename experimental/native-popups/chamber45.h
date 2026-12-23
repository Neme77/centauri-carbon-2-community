/* SPDX-License-Identifier: GPL-3.0-or-later
 * One snapshot per gesture. Local polling ends on close, error or timeout.
 * No external address, credentials or accessory JSON reach the LVGL code. */
#define CHAMBER_PATH "/api/breath-display"
static void chamber_click(lv_event_t *e);
static void chamber_poll(lv_timer_t *timer);
enum { C_DOWN, C_UP, C_ON, C_OFF, C_CONFIRM };
static void chamber_button(int x,int y,int w,const char *name,int id) {
    lv_obj_t *b=button(pop.list,w,48,id>=C_ON);
    lv_obj_set_pos(b,x,y);
    lv_obj_align(label(b,name,18,id==C_CONFIRM?WARN:TEXT),LV_ALIGN_CENTER,0,0);
    lv_obj_add_event_cb(b,chamber_click,LV_EVENT_CLICKED,(void*)(intptr_t)id);
}
static void chamber_clear(void) {
    if(pop.list) {
        lv_obj_add_flag(pop.list,LV_OBJ_FLAG_HIDDEN);
        lv_obj_del_async(pop.list);
        pop.list=NULL;
    }
    pop.chamber.number=NULL;
}
static void chamber_page(void) {
    chamber_clear();
    pop.list=lv_obj_create(pop.panel);
    plain(pop.list,SURFACE,255,0);
    lv_obj_set_pos(pop.list,22,74);
    lv_obj_set_size(pop.list,440,185);
}
static void chamber_number(void) {
    char text[32];
    snprintf(text,sizeof(text),"Target  %d C",pop.chamber.target);
    lv_label_set_text(pop.chamber.number,text);
}
static int chamber_digits(const char *s,int n) {
    int a=0;
    for(int i=0;i<n;i++) {
        if(s[i]<'0'||s[i]>'9')return -1;
        a=a*10+s[i]-'0';
    }
    return a;
}
static int chamber_render(const char *s) {
    /* P:036:045:60:1:1 */
    if(strlen(s)!=16 || s[0]!=pop.chamber.type || s[1]!=':' || s[5]!=':' || s[9]!=':' ||
       s[12]!=':' || s[14]!=':' || (s[13]!='0'&&s[13]!='1') || (s[15]!='0'&&s[15]!='1'))return 0;
    int now=chamber_digits(s+2,3),target=chamber_digits(s+6,3),max=chamber_digits(s+10,2);
    if(now<0 || now>100 || max<1 || max>60 || target<0 || target>100)return 0;
    int edit=s[15]=='1',on=s[13]=='1';
    if(edit && (target<40 || target>max))return 0;
    chamber_page();
    char line[52];
    snprintf(line,sizeof(line),"Chamber  %d C       Auto target  %d C",now,target);
    lv_obj_set_pos(label(pop.list,line,18,TEXT),0,2);
    if(!edit){
        status("Read only",WARN);
        lv_obj_set_pos(label(pop.list,"Check Auto mode and sensor status",16,TEXT),0,76);
        lv_obj_set_pos(label(pop.list,"on the accessory.",16,TEXT),0,102);
        return 1;
    }
    status(on?"Auto enabled":"Auto off",on?ACCENT:DIM);
    pop.chamber.target=target;
    pop.chamber.max=max;
    chamber_button(0,51,78,"-",C_DOWN);
    pop.chamber.number=label(pop.list,"",20,ACCENT);
    lv_obj_set_pos(pop.chamber.number,146,62);
    chamber_number();
    chamber_button(362,51,78,"+",C_UP);
    if(on)chamber_button(0,126,150,"Turn off",C_OFF);
    chamber_button(184,126,256,on?"Apply target":"Enable Auto",C_ON);
    return 1;
}
static void chamber_error(void) {
    chamber_clear();
    status(pop.chamber.request<0?"Unavailable. Check the accessory.":"Unverified. Check the accessory.",WARN);
}
static void chamber_begin(const char *cmd) {
    char buf[1024];
    chamber_clear();
    status(pop.chamber.request<0?"Reading accessory...":"Verifying change...",DIM);
    int code=http("POST",CHAMBER_PATH,cmd,buf,sizeof(buf));
    if(code==404){pop_close();return;}
    if(code!=202||!choice_id(buf)){chamber_error();return;}
    memmove(pop.chamber.ticket,buf,17);
    pop.chamber.polls=0;
    pop.chamber.poll=lv_timer_create(chamber_poll,400,NULL);
    if(!pop.chamber.poll)chamber_error();
}
static void chamber_poll(lv_timer_t *timer) {
    if(timer!=pop.chamber.poll || !pop.backdrop || pop.kind!=CHAMBER)return;
    if(!popups_enabled() || chamber_linked()!=pop.chamber.type){pop_close();return;}
    char cmd[32],buf[1024];
    snprintf(cmd,sizeof(cmd),"poll:%s",pop.chamber.ticket);
    int code=http("POST",CHAMBER_PATH,cmd,buf,sizeof(buf));
    if(code==202 && !strcmp(buf,"wait") && ++pop.chamber.polls<13)return;
    lv_timer_del(timer);
    pop.chamber.poll=NULL;
    if(code==404){pop_close();return;}
    if(code!=200||!chamber_render(buf))chamber_error();
}
static void chamber_click(lv_event_t *e) {
    if(!pop.backdrop || pop.kind!=CHAMBER || !pop.list || pop.chamber.poll ||
       !live_home(pop.list,lv_event_get_target(e),1))return;
    if(!popups_enabled() || chamber_linked()!=pop.chamber.type){pop_close();return;}
    int id=(int)(intptr_t)lv_event_get_user_data(e);
    if(id==C_CONFIRM) {
        char cmd[32];
        snprintf(cmd,sizeof(cmd),"set:%s:%02d",pop.chamber.ticket,pop.chamber.request);
        chamber_begin(cmd);
    }else if(id==C_UP||id==C_DOWN){
        int next=pop.chamber.target+(id==C_UP?1:-1);
        if(next>=40 && next<=pop.chamber.max)pop.chamber.target=next;
        chamber_number();
    }else if(id==C_ON||id==C_OFF){
        pop.chamber.request=id==C_ON?pop.chamber.target:0;
        chamber_page();
        char message[64];
        if(id==C_ON)snprintf(message,sizeof(message),"Enable Auto at %d C?",pop.chamber.request);
        else snprintf(message,sizeof(message),"Turn off Auto?");
        lv_obj_set_pos(label(pop.list,message,20,TEXT),0,16);
        lv_obj_set_pos(label(pop.list,"Close to cancel.",16,DIM),0,58);
        chamber_button(224,126,216,"Confirm",C_CONFIRM);
    }
}
static void chamber_hold(lv_event_t *e) {
    if(pop.backdrop || lv_event_get_target(e)!=CHAMBER_WIDGET || !popups_enabled())return;
    int type=chamber_linked();
    lv_indev_t *input=lv_indev_get_act();
    if(!type || !input)return;
    lv_indev_wait_release(input);
    pop_shell(CHAMBER,type=='P'?"Panda Breath":"Dragon Breath","Reading accessory...");
    pop.chamber.type=type;
    pop.chamber.request=-1;
    pop.close_timer=lv_timer_create(close_later_cb,24000,NULL);
    if(!pop.close_timer){pop_close();return;}
    chamber_begin("read");
}
