/* Physical keys are owned by mq_player's comm_key_handler (start_key_server/loop_key),
 * not by the Direct page. evdev delivers the same events to every reader, so this
 * side listens without stealing them and forwards transport keys to the phone.
 * Forward only the dedicated transport events. The physical play button
 * emits 0xfa. Power short presses emit 0x103 or 0x109 and stay with stock. */
static int direct_key_fd=-2;
static void direct_key_log(unsigned code,int value){
 int f=open("/tmp/disc-runtime/direct-key.log",1|0x100|0x8,0600); /* O_WRONLY|O_CREAT|O_APPEND (MIPS) */
 if(f>=0){char b[32];int n=snprintf(b,sizeof b,"code=%u value=%d\n",code,value);if(n>0)write(f,b,(unsigned)n);close(f);}
}
static void direct_key_action(unsigned code){
 unsigned action=0;
 switch(code){
  case 0xfa:action=4;break;                                  /* play/pause */
  case 0x106:action=3;break;                                  /* next */
  case 0x107:action=2;break;                                  /* previous */
 }
 if(!action)return;
 direct_transport(action==4?(direct_play_state==3?6u:5u):action);
}
static void direct_key_event(const unsigned char *p){
 struct {unsigned sec,usec;unsigned short type,code;int value;} *e=(void *)p;
 if(e->type!=1||e->value!=1)return;
 direct_key_log(e->code,e->value);
 if(direct_mode()&&direct_connected)direct_key_action(e->code);
}
static void direct_keys_poll(void){
 if(!direct_mode()){if(direct_key_fd>=0){close(direct_key_fd);direct_key_fd=-2;}return;}
 if(direct_key_fd==-2)direct_key_fd=open("/dev/input/event0",0x80); /* O_RDONLY|O_NONBLOCK (MIPS) */
 if(direct_key_fd<0)return;
 unsigned char buf[16*16];
 for(unsigned i=0;i<8;i++){
  int n=read(direct_key_fd,buf,sizeof buf);if(n<=0)break;
  for(int off=0;off+16<=n;off+=16)direct_key_event(buf+off);
 }
}
