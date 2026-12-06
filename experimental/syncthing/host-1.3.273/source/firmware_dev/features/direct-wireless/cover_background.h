/* Use the same native image rotation and 24-second animation as pure mode. */
#ifndef DISC_DIRECT_COVER_BACKGROUND_H
#define DISC_DIRECT_COVER_BACKGROUND_H
static LvObj *direct_bg_obj,*direct_bg_parent,*direct_bg_scrim;
static unsigned direct_bg_cover,direct_bg_frames,direct_bg_at;
static int direct_bg_active,direct_bg_animating;
static LvObj *bt_cover_stock_image,*bt_cover_stock_label;
static unsigned bt_cover_stock_image_hidden;
static void bt_cover_stock_background(LvObj *panel,int replace){
 /* Only hide the opaque image. The full-screen native label also PARENTS
  * the transport/title controls: clear its placeholder text, never hide it. */
 LvObj *image=LV_GLOBAL(0x8de3e0);
 int wanted=replace&&image&&lv_valid(image)&&parent(image)==panel;
 if(bt_cover_stock_image&&(!wanted||bt_cover_stock_image!=image)){
  if(bt_cover_stock_image==image&&lv_valid(image))show(image,!bt_cover_stock_image_hidden);
  bt_cover_stock_image=0;
 }
 if(wanted){if(!bt_cover_stock_image){bt_cover_stock_image=image;bt_cover_stock_image_hidden=*(unsigned *)((char *)image+36)&1u;}show(image,0);}
 LvObj *label=LV_GLOBAL(0x8de3d8);
 int valid=label&&lv_valid(label)&&*(unsigned *)label==0x7ffd00;
 const char *text=valid?*(const char **)((char *)label+44):0;
 if(bt_cover_stock_label&&(!replace||bt_cover_stock_label!=label)){
  if(bt_cover_stock_label==label&&text&&!text[0])lv_text(label,"Text");
  bt_cover_stock_label=0;
 }
 if(replace&&valid&&parent(label)==panel&&text&&!strcmp(text,"Text")){lv_text(label,"");bt_cover_stock_label=label;}
}
static void direct_bg_angle(void *object,int angle){
 unsigned t=now();if(direct_bg_at&&t-direct_bg_at<33)return;direct_bg_at=t;
 FN(0x52d85c,void (*)(void *,int))(object,angle);direct_bg_frames++;
}
static void direct_bg_stop(void){if(direct_bg_obj&&direct_bg_animating)FN(0x51b4b8,int (*)(void *,void *))(direct_bg_obj,0);direct_bg_animating=0;}
static void direct_bg_hide(void){direct_bg_stop();show(direct_bg_obj,0);show(direct_bg_scrim,0);bt_cover_stock_background(0,0);direct_bg_active=0;}
static void direct_bg_deleted(void *e){
 if(lv_event_target(e)==direct_bg_obj){direct_bg_obj=direct_bg_parent=0;direct_bg_cover=0;direct_bg_active=direct_bg_animating=0;}
 if(lv_event_target(e)==direct_bg_scrim)direct_bg_scrim=0;
}
static void direct_bg_prepare(LvObj *panel,unsigned t,int visible,int playing){
 bt_cover_poll(t);int cover=direct_mode()?direct_cover_ready:*(unsigned *)0x8e16d4==3&&bt_cover_ready;
 unsigned cover_id=direct_mode()?direct_cover_id:bt_cover_stamp;
 if(!cover||!visible||!panel){direct_bg_hide();return;}
 if(direct_bg_obj&&direct_bg_parent!=panel){
  direct_bg_stop();LvObj *old=direct_bg_obj;FN(0x4f7e98,void (*)(LvObj **))(&old);
  old=direct_bg_scrim;if(old)FN(0x4f7e98,void (*)(LvObj **))(&old);
 }
 if(!direct_bg_obj){
  direct_bg_obj=img(panel);if(!direct_bg_obj)return;direct_bg_parent=panel;stylezero(direct_bg_obj);
  src(direct_bg_obj,&direct_cover_desc);lv_align(direct_bg_obj,9,0,0);lv_clear_flag(direct_bg_obj,2|16);
  FN(0x4f8304,void (*)(LvObj *,int))(direct_bg_obj,0);lv_add_cb(direct_bg_obj,direct_bg_deleted,33,0);direct_bg_cover=0;
 }
 if(!direct_bg_scrim){
  direct_bg_scrim=lv_create(panel);if(direct_bg_scrim){stylezero(direct_bg_scrim);lv_size(direct_bg_scrim,360,360);lv_align(direct_bg_scrim,1,0,0);
   lv_bg(direct_bg_scrim,0xff000000,0);opa(direct_bg_scrim,direct_mode()?116:64,0);lv_clear_flag(direct_bg_scrim,2|16);
   FN(0x4f8304,void (*)(LvObj *,int))(direct_bg_scrim,1);lv_add_cb(direct_bg_scrim,direct_bg_deleted,33,0);
  }
 }
 if(direct_bg_cover!=cover_id){
  direct_bg_cover=cover_id;FN(0x500a94,void (*)(const void *))(&direct_cover_desc);src(direct_bg_obj,&direct_cover_desc);lv_align(direct_bg_obj,9,0,0);direct_bg_frames++;
 }
 if(playing&&!direct_bg_animating){
  unsigned animation[28];FN(0x51b3e0,void (*)(void *))(animation);
  int angle=FN(0x52deac,short (*)(void *))(direct_bg_obj);
  animation[0]=(unsigned)direct_bg_obj;animation[1]=(unsigned)direct_bg_angle;
  animation[8]=(unsigned)angle;animation[9]=(unsigned)angle;animation[10]=(unsigned)(angle+3600);animation[11]=24000;
  *(unsigned short *)((char *)animation+64)=0xffff;direct_bg_at=0;
  direct_bg_animating=FN(0x51b7b0,void *(*)(void *))(animation)!=0;
 }else if(!playing)direct_bg_stop();
 bt_cover_stock_background(panel,!direct_mode()&&*(unsigned *)0x8e16d4==3);
 show(direct_bg_obj,1);show(direct_bg_scrim,1);direct_bg_active=1;
}
#endif
