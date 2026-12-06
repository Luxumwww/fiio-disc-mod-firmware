#ifndef DISC_TRANSPORT_TOUCH_H
#define DISC_TRANSPORT_TOUCH_H
typedef struct {unsigned target,at;int x,y,pressed,moved;} DiscTransportTouch;
/* A release/click after a swipe remains cancelled, even if the finger returns
 * to its starting point. LVGL CLICKED alone does not guarantee a tap. */
static int direct_tap(DiscTransportTouch *s,unsigned target,unsigned code,int x,int y,unsigned t){
 if(code==1){*s=(DiscTransportTouch){target,t,x,y,1,0};return 0;}
 if(!s->pressed||s->target!=target)return 0;
 int dx=x-s->x,dy=y-s->y;if(dx*dx+dy*dy>18*18)s->moved=1;
 if(code==3){s->pressed=0;return 0;}
 if(code!=7)return 0;
 s->pressed=0;return !s->moved&&t-s->at<1500;
}
#endif
