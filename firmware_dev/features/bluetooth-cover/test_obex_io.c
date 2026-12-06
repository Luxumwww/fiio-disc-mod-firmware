#define _GNU_SOURCE
#include <assert.h>
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include "obex_io.h"
#include "image_check.h"
static void transport(int malformed){
 int fd[2];assert(!socketpair(AF_UNIX,SOCK_SEQPACKET,0,fd));pid_t child=fork();assert(child>=0);
 if(!child){
  close(fd[0]);unsigned char request;assert(recv(fd[1],&request,1,0)==1);
  if(malformed){const unsigned char bad[]={0xa0,0,2};assert(send(fd[1],bad,3,0)==3);}
  else{
   const unsigned char a[]={0xa0},b[]={0,7,0x48},c[]={0,4,0xaa,0x90,0,6,0x49,0,3};
   assert(send(fd[1],a,sizeof a,0)==sizeof a);assert(send(fd[1],b,sizeof b,0)==sizeof b);assert(send(fd[1],c,sizeof c,0)==sizeof c);
  }
  close(fd[1]);_exit(0);
 }
 close(fd[1]);cover_obex_reset(fd[0]);unsigned char reply[64],request=0x83;
 int n=cover_obex_exchange(fd[0],&request,1,reply,sizeof reply);
 if(malformed)assert(n==-1&&errno==EBADMSG);
 else{assert(n==7&&reply[0]==0xa0&&reply[6]==0xaa);n=cover_obex_receive(fd[0],reply,sizeof reply);assert(n==6&&reply[0]==0x90&&reply[3]==0x49);}
 close(fd[0]);int status;assert(waitpid(child,&status,0)==child&&WIFEXITED(status)&&WEXITSTATUS(status)==0);
}
static unsigned file_size(const char *path){FILE *f=fopen(path,"rb");assert(f);assert(!fseek(f,0,SEEK_END));long n=ftell(f);fclose(f);assert(n>0&&n<512000);return (unsigned)n;}
int main(int argc,char **argv){
 assert(argc==3);transport(0);transport(1);
 unsigned bytes=file_size(argv[1]);assert(cover_image_file(argv[1],bytes,bytes,1));
 assert(!cover_image_file(argv[1],bytes,bytes+1,1));
 assert(!cover_image_file(argv[2],file_size(argv[2]),0,0));
 puts("PASS: split OBEX headers/bodies, coalesced replies, malformed lengths, complete real JPEG and rejection of the actual truncated phone cover");
}
