#define _GNU_SOURCE
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/time.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <ctype.h>
#include <time.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
static char path[108];
static void cleanup(void){if(path[0])unlink(path);}
static volatile sig_atomic_t stop;
static void terminate(int s){(void)s;stop=1;}
static int mac_valid(const char *s){if(strlen(s)!=17)return 0;for(int i=0;i<17;i++)if(i%3==2?s[i]!=':':!isxdigit((unsigned char)s[i]))return 0;return 1;}
int main(int argc,char **argv){
 if(argc!=2||!mac_valid(argv[1]))return 2;
 signal(SIGTERM,terminate);signal(SIGINT,terminate);atexit(cleanup);
 time_t deadline=time(0)+65;int fd=-1;
 while(!stop&&time(0)<deadline){
  int label=open("/proc/thread-self/attr/sockcreate",O_WRONLY);if(label<0)return 3;
  const char *context="u:r:hal_wifi_supplicant_default:s0";int ok=write(label,context,strlen(context))==(ssize_t)strlen(context);close(label);if(!ok)return 3;
  fd=socket(AF_UNIX,SOCK_DGRAM|SOCK_CLOEXEC,0);
  label=open("/proc/thread-self/attr/sockcreate",O_WRONLY);if(label>=0){(void)write(label,"",0);close(label);}if(fd<0)return 3;
  struct sockaddr_un local={.sun_family=AF_UNIX},remote={.sun_family=AF_UNIX};
  snprintf(path,sizeof path,"/data/vendor/wifi/wpa/sockets/disc-pair-%ld",(long)getpid());snprintf(local.sun_path,sizeof local.sun_path,"%s",path);unlink(path);
  if(bind(fd,(void*)&local,sizeof local)){close(fd);fd=-1;usleep(200000);continue;}
  chmod(path,0777);snprintf(remote.sun_path,sizeof remote.sun_path,"/data/vendor/wifi/wpa/sockets/p2p0");
  if(!connect(fd,(void*)&remote,sizeof remote)&&send(fd,"ATTACH",6,0)==6)break;
  close(fd);fd=-1;cleanup();usleep(200000);
 }
 if(fd<0)return 4;
 struct timeval timeout={1,0};setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
 char buf[2048],address[18];int matched=0;
 while(!stop&&time(0)<deadline){
  ssize_t n=recv(fd,buf,sizeof buf-1,0);if(n<0){if(errno==EAGAIN||errno==EINTR)continue;break;}
  buf[n]=0;char *event=strstr(buf,"P2P-PROV-DISC-PBC-REQ ");if(!event)continue;
  event+=strlen("P2P-PROV-DISC-PBC-REQ ");if(strlen(event)<17)continue;
  memcpy(address,event,17);address[17]=0;if(!mac_valid(address)||strcasecmp(address,argv[1]))continue;
  usleep(250000);
  pid_t pid=fork();if(pid==0){execl("/system/bin/cmd","cmd","wifip2p","accept-connection",(char*)0);_exit(127);}if(pid>0){int status=0;while(waitpid(pid,&status,0)<0&&errno==EINTR){} matched=WIFEXITED(status)&&WEXITSTATUS(status)==0;}break;
 }
 send(fd,"DETACH",6,0);close(fd);return matched?0:5;
}
