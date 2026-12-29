// M18-B, only with LAB_APP: the picture of a generated program between the two
// rails, and the finger on it. Part of the renderer. It never talks to the
// program: the service hands over finished pictures and fetches touches.
// Scaling and the way back are surface.h. The build names its place.
#include "surface.h"
static const unsigned char *app_rgb;      // 360 x 480 x 3, owned by the service
static int app_drawn;                     // the middle of the display shows it
static struct surface_contact app_contact;
static struct {int kind,x,y;} app_touches[32];
static int app_touch_n,app_finger,app_press,app_lift,app_moved;
static int shell_view(void);
static int app_shown(void);
static int app_place(struct surface_slot *slot,struct surface_place *place){
    *slot=surface_majel_slot();
    return surface_fit(slot,place);
}
static int app_blit(const int *part){
    struct surface_panel panel={mem,1440,2560,(int)stride,(int)var[8],(int)var[11],(int)var[14],swap_rb};
    struct surface_slot slot=surface_majel_slot();
    struct surface_image image={app_rgb,360*3,360*480*3};
    struct surface_rect r;
    if(part)r=(struct surface_rect){part[0],part[1],part[2],part[3]};
    return surface_blit(&panel,&slot,&image,part?&r:0,0,0);
}
static void app_finger_event(int action){
    struct surface_slot slot;
    struct surface_place place;
    struct surface_event e;
    // A finger that wakes the display or came down on another view stays without
    // effect until it is lifted.
    if(!app_shown() || dimmed || app_place(&slot,&place)){
        surface_contact_drop(&app_contact,action!=SURFACE_UP);
        return;
    }
    surface_contact_event(&app_contact,&place,action,px,py,&e);
    if(e.kind==SURFACE_EV_NONE)return;
    // Only the last position of a movement counts. Never drop down or up for it.
    if(e.kind==SURFACE_EV_MOVE && app_touch_n && app_touches[app_touch_n-1].kind==SURFACE_EV_MOVE)app_touch_n--;
    if(app_touch_n==32)return;
    app_touches[app_touch_n].kind=e.kind;app_touches[app_touch_n].x=e.x;app_touches[app_touch_n++].y=e.y;
}
// The same events as handle() in console.h, which only keeps the press.
static void app_feed(struct event e){
    if(e.type==1 && e.code==330){
        if(e.value==1 && !app_finger)app_press=1;
        if(!e.value && (app_finger || app_press))app_lift=1;
    }
    if(e.type==3 && !slot && (e.code==MT_X || e.code==MT_Y))app_moved=1;
    if(e.type)return;
    if(e.code==3){                         // SYN_DROPPED: the kernel lost events
        app_finger=app_press=app_lift=app_moved=0;
        surface_contact_drop(&app_contact,0);
    }
    if(e.code)return;
    if(app_press){app_finger=1;app_finger_event(SURFACE_DOWN);}
    else if(app_finger && app_moved && !app_lift)app_finger_event(SURFACE_MOVE);
    if(app_lift){app_finger_event(SURFACE_UP);app_finger=0;}
    app_press=app_lift=app_moved=0;
}
static void app_inputs(void){
    for(int i=0;i<ninputs;i++){
        struct event batch[32];
        long n=call(63,inputs[i],(long)batch,sizeof batch,0,0,0);   // read(), not the sound card of the tests
        for(int j=0;j<n/(long)sizeof(struct event);j++){
            if(inputs[i]!=touch_fd && (batch[j].type!=1 || batch[j].code==330))continue;
            handle(batch[j]);
            if(inputs[i]==touch_fd)app_feed(batch[j]);
        }
    }
}
// M19-A: a copy of what the service knows about the test with spoken wishes.
static struct trial_view trial;
void lab_app_trial(const struct trial_view *v){trial=*v;lab_render();}
int lab_app_visible(void){return app_rgb && app_shown();}
// The finger lies on the picture right now.
int lab_app_held(void){return surface_contact_held(&app_contact);}
// The next touch: 1 down, 2 move, 3 up, 0 none.
int lab_app_touch(int *x,int *y){
    if(!app_touch_n)return 0;
    int kind=app_touches[0].kind;
    *x=app_touches[0].x;*y=app_touches[0].y;
    app_touch_n--;
    for(int i=0;i<app_touch_n;i++)app_touches[i]=app_touches[i+1];
    return kind;
}
// fresh: another program or none, a finger that is still down does not belong
// to it. part: x, y, w, h of what changed since the last picture, or 0.
void lab_app_view(const unsigned char *rgb,int fresh,const int *part){
    int had=app_rgb!=0;
    app_rgb=rgb;
    if(fresh){surface_contact_drop(&app_contact,app_finger);app_touch_n=0;}
    if(!rgb){app_drawn=0;if(had)lab_render();return;}
    if(!app_shown())return;
    if(!app_drawn || !part){lab_render();return;}
    if(app_blit(part))return;
    struct surface_slot slot;
    struct surface_place place;
    if(app_place(&slot,&place)){pan();return;}
    pan_shown=!screen_off && sys(29,fb-1,0x4606,var)>=0;
    if(!mirror)return;
    // The live picture gets it beside the display. Always all of it: the reader may
    // join several parts, and what lies between them was perhaps never handed over.
    struct surface_panel panel={mem,1440,2560,(int)stride,(int)var[8],(int)var[11],(int)var[14],swap_rb};
    for(int y=0;y<MIRROR_APP_H;y++){
        const unsigned char *p=app_rgb+y*MIRROR_APP_W*3;
        for(int x=0;x<MIRROR_APP_W;x++,p+=3)mirror->app[y][x]=surface_word(&panel,(unsigned)p[0]<<16|p[1]<<8|p[2]);
    }
    mirror->app_x=place.x;mirror->app_y=place.y;
    mirror_part(mirror,place.y+part[1]*place.scale,place.y+(part[1]+part[3])*place.scale,place.scale);
}
