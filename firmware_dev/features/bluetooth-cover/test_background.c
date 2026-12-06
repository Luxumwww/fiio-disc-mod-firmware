#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>
#include "cover_limits.h"

static unsigned fixture_pid=100,fixture_generation=1,fixture_id=1,fixture_ready=1;
static int state_ok=1,process_alive=1,file_ok=1,decode_ok=1,decodes;
static unsigned file_at,fixture_bytes=4;
static unsigned char direct_cover_encoded[DISC_BT_COVER_MAX_BYTES];
static unsigned direct_cover_format;
static int textread(const char *path,char *out,unsigned bytes){
 (void)path;if(!state_ok)return 0;
 snprintf(out,bytes,"pid=%u\ngeneration=%u\nid=%u\nready=%u\n",fixture_pid,fixture_generation,fixture_id,fixture_ready);return 1;
}
static int mock_kill(int pid,int signal){(void)pid;(void)signal;return process_alive?0:-1;}
static int mock_open(const char *path,int flags){(void)path;(void)flags;file_at=0;return file_ok?3:-1;}
static int mock_read(int fd,void *out,unsigned bytes){
 (void)fd;unsigned n=fixture_bytes-file_at;if(n>bytes)n=bytes;memset(out,0x5a,n);file_at+=n;return (int)n;
}
static int mock_close(int fd){(void)fd;return 0;}
static int direct_cover_decode(unsigned bytes){assert(bytes==fixture_bytes);decodes++;return decode_ok;}
#define kill mock_kill
#define open mock_open
#define read mock_read
#define close mock_close
#include "background.h"
#undef kill
#undef open
#undef read
#undef close

int main(void){
 void *page=mmap((void *)0x8e1000,4096,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_FIXED_NOREPLACE,-1,0);
 assert(page==(void *)0x8e1000);unsigned *mode=(void *)0x8e16d4;*mode=3;
 bt_cover_poll(500);assert(bt_cover_ready&&bt_cover_id==1&&decodes==1);
 fixture_ready=0;
 bt_cover_poll(1000);assert(bt_cover_ready&&bt_cover_id==1&&decodes==1);
 fixture_ready=1;fixture_id=2;file_ok=0;
 bt_cover_poll(1500);assert(bt_cover_ready&&bt_cover_id==1);
 file_ok=1;decode_ok=0;
 bt_cover_poll(2000);assert(bt_cover_ready&&bt_cover_id==1&&bt_cover_stamp==1);
 decode_ok=1;
 bt_cover_poll(2500);assert(bt_cover_ready&&bt_cover_id==2&&bt_cover_stamp==2);
 state_ok=0;
 bt_cover_poll(3000);assert(bt_cover_ready&&bt_cover_id==2);
 state_ok=1;fixture_generation=2;fixture_ready=0;
 bt_cover_poll(3500);assert(!bt_cover_ready); /* actual connection boundary */
 fixture_ready=1;fixture_id=3;
 bt_cover_poll(4000);assert(bt_cover_ready&&bt_cover_id==3);
 process_alive=0;
 bt_cover_poll(4500);assert(!bt_cover_ready);
 process_alive=1;
 bt_cover_poll(5000);assert(bt_cover_ready);
 fixture_id=4;fixture_bytes=50601;bt_cover_poll(5500);assert(bt_cover_ready&&bt_cover_id==4);
 fixture_id=5;fixture_bytes=DISC_BT_COVER_MAX_BYTES;bt_cover_poll(6000);assert(bt_cover_ready&&bt_cover_id==5);
 int before=decodes;fixture_id=6;fixture_bytes=DISC_BT_COVER_MAX_BYTES+1;
 bt_cover_poll(6500);assert(bt_cover_ready&&bt_cover_id==5&&decodes==before); /* oversized image retains old cover */
 *mode=5;bt_cover_poll(7000);assert(!bt_cover_ready&&!bt_cover_pid);
 munmap(page,4096);
 puts("PASS: actual 50601-byte case and full BIP limit accepted; oversized objects and failed updates retain old cover; disconnect/mode exit clear it");
}
