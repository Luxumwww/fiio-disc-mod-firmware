/* Stock caches /player's mqd forever, even after PLAYER unlinks/recreates it.
 * This call site already holds the stock sender mutex. Repair on an actual
 * send, without a polling thread or changing message/receiver semantics. */
static int (*mq_real_send)(int,const char *,unsigned,unsigned);
static int (*mq_real_open)(const char *,int,...),(*mq_real_close)(int);
static unsigned mq_reopens;
__attribute__((noinline)) static int mq_send_current(int fd,const char *message,unsigned bytes,unsigned priority){
 unsigned caller=(unsigned)__builtin_return_address(0);
 volatile unsigned *sender=(volatile unsigned *)0x8d9e64;
 if(caller>=0x41d968&&caller<0x41dba8&&fd>=0&&sender[0]==(unsigned)fd&&sender[1]==3&&sender[2]){
  char path[48],link[80];snprintf(path,sizeof path,"/proc/self/fd/%d",fd);
  int n=(int)readlink(path,link,sizeof link-1);
  if(n>0){link[n]=0;if(!strcmp(link,"/player (deleted)")){
   int current=mq_real_open("/player",0x82);if(current<0)return -1;
   mq_real_close(fd);sender[0]=(unsigned)current;fd=current;mq_reopens++;
   char b[100];int size=snprintf(b,sizeof b,"pid=%d\nreopens=%u\nfd=%d\nupdated=%u\n",getpid(),mq_reopens,fd,milliseconds()/1000);
   int report=open("/tmp/disc-runtime/mq-reopen.state",1|0x100|0x200,0600);if(report>=0){write(report,b,size);close(report);}
  }}
 }
 return mq_real_send(fd,message,bytes,priority);
}
static void mq_reopen_install(void){
 mq_real_send=dlsym(0,"mq_send");mq_real_open=dlsym(0,"mq_open");mq_real_close=dlsym(0,"mq_close");
 if(mq_real_send&&mq_real_open&&mq_real_close)*(volatile unsigned *)UI_MQ_SEND_GOT=(unsigned)mq_send_current;
}
