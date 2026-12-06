/* OBEX packets need not coincide with L2CAP SDU boundaries. Keep partial
 * headers/bodies and any following packet, as the reference client does. */
#include <time.h>
typedef struct {int fd;unsigned used;unsigned char data[131072];} CoverObexInput;
static CoverObexInput cover_obex_input={.fd=-1};
static unsigned cover_io_ms(void){struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t))return 0;return (unsigned)t.tv_sec*1000u+(unsigned)t.tv_nsec/1000000u;}
static void cover_obex_reset(int fd){cover_obex_input.fd=fd;cover_obex_input.used=0;}
static int cover_obex_receive(int fd,unsigned char *out,unsigned cap){
 CoverObexInput *r=&cover_obex_input;if(r->fd!=fd)cover_obex_reset(fd);
 unsigned start=cover_io_ms();
 for(;;){
  if(r->used>=3){
   unsigned length=(unsigned)r->data[1]*256u+r->data[2];
   if(length<3||length>cap){errno=EBADMSG;return -1;}
   if(r->used>=length){memcpy(out,r->data,length);r->used-=length;memmove(r->data,r->data+length,r->used);return (int)length;}
  }
  unsigned elapsed=cover_io_ms()-start;if(elapsed>=4000){errno=ETIMEDOUT;return -1;}
  struct pollfd p={.fd=fd,.events=POLLIN};int ready=poll(&p,1,(int)(4000-elapsed));
  if(ready<0&&errno==EINTR)continue;if(ready<=0){if(!ready)errno=ETIMEDOUT;return -1;}
  int n=(int)recv(fd,r->data+r->used,sizeof r->data-r->used,0);
  if(n<0&&(errno==EINTR||errno==EAGAIN))continue;
  if(n<=0){if(!n)errno=ECONNRESET;return -1;}
  r->used+=(unsigned)n;
 }
}
static int cover_obex_exchange(int fd,const unsigned char *request,unsigned n,unsigned char *reply,unsigned cap){
 int sent;do sent=(int)send(fd,request,n,MSG_NOSIGNAL);while(sent<0&&errno==EINTR);
 if(sent!=(int)n){if(sent>=0)errno=EIO;return -1;}
 return cover_obex_receive(fd,reply,cap);
}
