/* Temporary phone-side direct audio server and explicit user playback controls. */
#define _GNU_SOURCE
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <spawn.h>
#include <sys/wait.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>
#include <netinet/tcp.h>
#include <time.h>
static const char *audio_file,*control_file,*phone_ip,*disc_ip;
static pthread_mutex_t slots_lock=PTHREAD_MUTEX_INITIALIZER;
static int slots;
static int live_mode;
static unsigned stream_uri_serial;
static void current_uri(char *out,size_t cap){snprintf(out,cap,"http://%s:39484/sample.wav?session=%u-%u",phone_ip,(unsigned)getpid(),__sync_add_and_fetch(&stream_uri_serial,1));}
static void maybe_refresh(unsigned,int);
static int sendall(int,const void *,size_t);
static int fullread(int s,void *p,size_t n){char *b=p;while(n){ssize_t k=recv(s,b,n,0);if(k<0&&errno==EINTR)continue;if(k<=0)return 0;b+=k;n-=k;}return 1;}
static int live_stream(int s,int head){
 int fd=socket(AF_INET,SOCK_STREAM,0);if(fd<0)return 0;
 struct sockaddr_in a={.sin_family=AF_INET,.sin_port=htons(39485),.sin_addr.s_addr=htonl(0x7f000001)};
 if(connect(fd,(void *)&a,sizeof a)){close(fd);return 0;}
 unsigned rate=48000,bits=16,format=1,channels=2,generation=0;
 if(live_mode==2){uint32_t hello[6];if(!fullread(fd,hello,sizeof hello)||hello[0]!=0x33545044||hello[1]<8000||hello[1]>384000||(hello[2]!=1&&hello[2]!=3)||hello[3]!=32||hello[4]!=2){close(fd);return 0;}
  rate=hello[1];format=hello[2];bits=hello[3];channels=hello[4];generation=hello[5];
 }
 /* Pipe-style WAV: unbounded live PCM, no fabricated multi-hour file length. */
 unsigned file_size=live_mode==2?0x7fffeffcu:0x7ffff000u;
 char length[64]="";if(live_mode)snprintf(length,sizeof length,"Content-Length: %u\r\n",file_size);
 char h[320];int n=snprintf(h,sizeof h,"HTTP/1.1 200 OK\r\nContent-Type: audio/wav\r\n%sAccept-Ranges: none\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n",length);
 if(!sendall(s,h,n)){close(fd);return 0;}if(head){close(fd);return 1;}
 unsigned char wav[44]={'R','I','F','F',255,255,255,255,'W','A','V','E','f','m','t',' ',16,0,0,0,1,0,2,0,0,0,0,0,0,0,0,0,0,0,16,0,'d','a','t','a',255,255,255,255};
 if(live_mode){for(unsigned i=0;i<4;i++){wav[4+i]=(unsigned char)((file_size-8)>>(i*8));wav[40+i]=(unsigned char)((file_size-44)>>(i*8));}}
 unsigned bpf=channels*bits/8,bps=rate*bpf;wav[20]=(unsigned char)format;wav[22]=(unsigned char)channels;wav[32]=(unsigned char)bpf;wav[34]=(unsigned char)bits;
 for(unsigned i=0;i<4;i++){wav[24+i]=(unsigned char)(rate>>(i*8));wav[28+i]=(unsigned char)(bps>>(i*8));}
 if(!sendall(s,wav,sizeof wav)){close(fd);return 0;}
 int window=32768,quick=1;setsockopt(s,SOL_SOCKET,SO_SNDBUF,&window,sizeof window);setsockopt(s,IPPROTO_TCP,TCP_NODELAY,&quick,sizeof quick);
 char data[8192];unsigned long long sent=0,measured=0;int ok=1;struct timespec metric;clock_gettime(CLOCK_MONOTONIC,&metric);
 int rollover=0;
 for(;;){ssize_t got=recv(fd,data,sizeof data,0);if(got<0&&errno==EINTR)continue;if(got<=0)break;
  if(live_mode==2&&(unsigned long long)got>(unsigned long long)file_size-44-sent)got=(ssize_t)((unsigned long long)file_size-44-sent);
  if(got&&!sendall(s,data,(size_t)got)){ok=0;break;}sent+=(unsigned)got;
  struct timespec metric_now;clock_gettime(CLOCK_MONOTONIC,&metric_now);double elapsed=(metric_now.tv_sec-metric.tv_sec)+(metric_now.tv_nsec-metric.tv_nsec)/1e9;
  if(elapsed>=1.0&&sent>bps/2){FILE *f=fopen("/data/local/tmp/disc-direct/stream.state.new","w");if(f){fprintf(f,"bitrate_kbps=%u\n",(unsigned)((sent-measured)*8/(elapsed*1000)));fclose(f);rename("/data/local/tmp/disc-direct/stream.state.new","/data/local/tmp/disc-direct/stream.state");}metric=metric_now;measured=sent;}
  if(live_mode==2&&sent==(unsigned long long)file_size-44){rollover=1;break;}}
 close(fd);if(live_mode==2&&ok)maybe_refresh(generation,rollover);printf("system-stream bytes=%llu rate=%u bits=%u format=%u\n",sent,rate,bits,format);fflush(stdout);return ok;
}
static int sendall(int s,const void *v,size_t n){const char *p=v;while(n){ssize_t k=send(s,p,n,MSG_NOSIGNAL);if(k<0&&errno==EINTR)continue;if(k<=0)return 0;p+=k;n-=k;}return 1;}
static void deadline(int s){struct timeval t={10,0};setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,&t,sizeof t);setsockopt(s,SOL_SOCKET,SO_SNDTIMEO,&t,sizeof t);}
static void reply(int s,int code,const char *type,const char *body){char h[384];int n=snprintf(h,sizeof h,"HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n",code,code==200?"OK":"Error",type,strlen(body));sendall(s,h,n);sendall(s,body,strlen(body));}
static int discover_target(char *,unsigned *);
extern char **environ;
static int direct_control_route(const char *ip){
 if(!strcmp(ip,disc_ip))return 1;
 struct in_addr a;if(inet_pton(AF_INET,ip,&a)!=1)return 0;unsigned v=ntohl(a.s_addr);
 if((v>>24)!=10&&(v>>20)!=0xac1&&(v>>16)!=0xc0a8&&(v>>16)!=0xa9fe)return 0;
 if(!strcmp(ip,phone_ip))return 0;
 char route[80];snprintf(route,sizeof route,"%s/32",ip);
 char *argv[]={"ip","route","replace",route,"via",(char *)disc_ip,"dev","p2p0","src",(char *)phone_ip,"table","local_network",0};pid_t child;int status;
 if(posix_spawn(&child,"/system/bin/ip",0,0,argv,environ))return 0;
 while(waitpid(child,&status,0)<0){if(errno!=EINTR)return 0;}return WIFEXITED(status)&&WEXITSTATUS(status)==0;
}
static int control_impl(const char *action,const char *args,char *response,size_t cap){
 unsigned port=0;char ip[64];snprintf(ip,sizeof ip,"%s",disc_ip);FILE *f=fopen(control_file,"r");if(f){int parsed=fscanf(f,"%u %63s",&port,ip);if(parsed<1)port=0;fclose(f);}
 char discovered[64];unsigned discovered_port=0;if(discover_target(discovered,&discovered_port)){snprintf(ip,sizeof ip,"%s",discovered);port=discovered_port;}
 int ok=port&&port<=65535&&direct_control_route(ip);if(!ok)return 0;
 printf("renderer %s:%u action=%s\n",ip,port,action);fflush(stdout);
 int s=socket(AF_INET,SOCK_STREAM,0);if(s<0)return 0;deadline(s);struct sockaddr_in a={.sin_family=AF_INET,.sin_port=htons(port)};if(inet_pton(AF_INET,ip,&a.sin_addr)!=1){close(s);return 0;}
 if(connect(s,(void *)&a,sizeof a)){close(s);return 0;}
 char xml[4096],h[640];int n=snprintf(xml,sizeof xml,"<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\"><s:Body><u:%s xmlns:u=\"urn:schemas-upnp-org:service:AVTransport:1\"><InstanceID>0</InstanceID>%s</u:%s></s:Body></s:Envelope>",action,args,action);
 int hn=snprintf(h,sizeof h,"POST /upnp/control/rendertransport1 HTTP/1.1\r\nHost: %s:%u\r\nContent-Type: text/xml; charset=utf-8\r\nSOAPAction: \"urn:schemas-upnp-org:service:AVTransport:1#%s\"\r\nContent-Length: %d\r\nConnection: close\r\n\r\n",ip,port,action,n);
 ok=sendall(s,h,hn)&&sendall(s,xml,n);size_t used=0;response[0]=0;
 while(ok&&used+1<cap){
  ssize_t k=recv(s,response+used,cap-used-1,0);if(k<=0)break;used+=k;response[used]=0;
  /* Stock UPnP keeps HTTP sockets open. Finish at the declared body length,
   * rather than waiting ten seconds for an EOF which never arrives. */
  char *end=strstr(response,"\r\n\r\n");
  if(end){char *cl=strcasestr(response,"\r\nCONTENT-LENGTH:");if(cl&&cl<end){
    unsigned long body=strtoul(cl+17,0,10);size_t head=(size_t)(end-response)+4;
    if(body<=cap-head-1&&used>=head+body)break;
  }}
 }
 response[used]=0;close(s);return ok&&used>12&&!strncmp(response,"HTTP/1.1 200",12);
}
static pthread_mutex_t control_mutex=PTHREAD_MUTEX_INITIALIZER;
static int control(const char *action,const char *args,char *response,size_t size){pthread_mutex_lock(&control_mutex);int ok=control_impl(action,args,response,size);pthread_mutex_unlock(&control_mutex);return ok;}
static pthread_mutex_t refresh_mutex=PTHREAD_MUTEX_INITIALIZER;
static int refreshing,refresh_requested;
static unsigned source_generation(unsigned fallback){FILE *f=fopen("/data/local/tmp/disc-direct/tap.state","r");if(!f)return fallback;char b[128];unsigned current=fallback;while(fgets(b,sizeof b,f))if(sscanf(b,"generation=%u",&current)==1)break;fclose(f);return current;}
static void *refresh_stream(void *unused){
 (void)unused;
 for(unsigned attempt=0;attempt<8;attempt++){
  pthread_mutex_lock(&refresh_mutex);refresh_requested=0;pthread_mutex_unlock(&refresh_mutex);
  unsigned before=source_generation(0);usleep(100000);char args[512],response[16384],uri[256];current_uri(uri,sizeof uri);
  snprintf(args,sizeof args,"<CurrentURI>%s</CurrentURI><CurrentURIMetaData></CurrentURIMetaData>",uri);
  int ok=control("SetAVTransportURI",args,response,sizeof response);if(ok)ok=control("Play","<Speed>1</Speed>",response,sizeof response);
  printf("format-refresh success=%d generation=%u\n",ok,before);fflush(stdout);
  unsigned after=source_generation(before);
  pthread_mutex_lock(&refresh_mutex);int again=ok&&(refresh_requested||before!=after);if(!again){refreshing=0;pthread_mutex_unlock(&refresh_mutex);return 0;}pthread_mutex_unlock(&refresh_mutex);
 }
 pthread_mutex_lock(&refresh_mutex);refreshing=0;pthread_mutex_unlock(&refresh_mutex);return 0;
}
static void maybe_refresh(unsigned old,int force){
 if(!force&&source_generation(old)==old)return;
 pthread_mutex_lock(&refresh_mutex);refresh_requested=1;if(!refreshing){refreshing=1;pthread_t t;if(pthread_create(&t,0,refresh_stream,0))refreshing=0;else pthread_detach(t);}pthread_mutex_unlock(&refresh_mutex);
}
static const char page[]="<!doctype html><html lang=zh-CN><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'><title>DISC 直连试听</title><style>body{background:#10151c;color:#edf3fa;font:18px sans-serif;max-width:460px;margin:40px auto;padding:20px}button{font:inherit;width:100%;padding:18px;margin:8px 0;border:0;border-radius:12px;background:#a9d6ff;color:#10151c}p{line-height:1.65;color:#bdc9d8}#s{min-height:60px}</style><h2>DISC 直连试听</h2><p>手机 → 播放器<br>2.4 GHz 点对点，无需路由器</p><p>试听素材：15 秒合成乐音<br>192 kHz · 32 位整数 · 双声道<br>素材本身为低电平，请从低音量试听。</p><button onclick=act('play')>播放试听片段</button><button onclick=act('pause')>暂停</button><button onclick=act('stop')>停止</button><p id=s>等待你开始播放</p><p>这是文件流播放原型，尚未接管手机其他 App 的声音。声音解码与音量使用播放器现有流程。</p><script>async function act(a){document.getElementById('s').textContent='正在处理…';try{let r=await fetch('/'+a,{method:'POST'});document.getElementById('s').textContent=await r.text()}catch(e){document.getElementById('s').textContent='连接中断，请检查直连状态'}}</script></html>";
static void *client(void *arg){int s=(int)(intptr_t)arg;deadline(s);char req[8192];size_t used=0;while(used+1<sizeof req){ssize_t k=recv(s,req+used,sizeof req-used-1,0);if(k<=0)goto done;used+=k;req[used]=0;if(strstr(req,"\r\n\r\n"))break;}
 char method[12],path[128];if(sscanf(req,"%11s %127s",method,path)!=2)goto done;
 char *query=strchr(path,'?');if(query)*query=0;
 if(!strcmp(path,"/")&&!strcmp(method,"GET")){reply(s,200,"text/html; charset=utf-8",page);goto done;}
 if(!strcmp(path,"/sample.wav")&&(!strcmp(method,"GET")||!strcmp(method,"HEAD"))){
  if(live_mode){live_stream(s,!strcmp(method,"HEAD"));goto done;}
  FILE *f=fopen(audio_file,"rb");if(!f){reply(s,404,"text/plain","素材不存在");goto done;}struct stat st;if(fstat(fileno(f),&st)){fclose(f);goto done;}long long first=0,last=st.st_size-1;char *range=strcasestr(req,"\r\nRange: bytes=");int partial=0;
  if(range){char *start=range+strlen("\r\nRange: bytes=");if(*start<'0'||*start>'9'){fclose(f);reply(s,416,"text/plain","unsupported range");goto done;}char *end;first=strtoll(start,&end,10);if(*end!='-'){fclose(f);goto done;}end++;if(*end>='0'&&*end<='9')last=strtoll(end,0,10);if(first<0||last<first||first>=st.st_size){fclose(f);reply(s,416,"text/plain","invalid range");goto done;}if(last>=st.st_size)last=st.st_size-1;partial=1;}
  char h[512],rh[160]="";if(partial)snprintf(rh,sizeof rh,"Content-Range: bytes %lld-%lld/%lld\r\n",first,last,(long long)st.st_size);
  int n=snprintf(h,sizeof h,"HTTP/1.1 %d %s\r\nContent-Type: audio/wav\r\nAccept-Ranges: bytes\r\nContent-Length: %lld\r\n%sConnection: close\r\n\r\n",partial?206:200,partial?"Partial Content":"OK",last-first+1,rh);sendall(s,h,n);
  if(strcmp(method,"HEAD")==0){fclose(f);goto done;}fseeko(f,first,SEEK_SET);char data[32768];long long remaining=last-first+1,transferred=0;while(remaining){size_t size=remaining<(long long)sizeof data?(size_t)remaining:sizeof data;size_t got=fread(data,1,size,f);if(!got||!sendall(s,data,got))break;remaining-=got;transferred+=got;}fclose(f);printf("audio range=%lld-%lld sent=%lld\n",first,last,transferred);fflush(stdout);goto done;
 }
 if(!strcmp(method,"POST")){
  char result[16384];int ok=0;
  if(!strcmp(path,"/play")){char uri[256];current_uri(uri,sizeof uri);char args[512];snprintf(args,sizeof args,"<CurrentURI>%s</CurrentURI><CurrentURIMetaData></CurrentURIMetaData>",uri);ok=control("SetAVTransportURI",args,result,sizeof result);if(ok)ok=control("Play","<Speed>1</Speed>",result,sizeof result);}
  else if(!strcmp(path,"/pause")||!strcmp(path,"/stop")){char uri[256];snprintf(uri,sizeof uri,"http://%s:39484/sample.wav",phone_ip);ok=control("GetMediaInfo","",result,sizeof result)&&strstr(result,uri);if(ok)ok=control(!strcmp(path,"/pause")?"Pause":"Stop","",result,sizeof result);}
  else {reply(s,404,"text/plain","unknown");goto done;}
  printf("control %s success=%d\n",path,ok);fflush(stdout);reply(s,ok?200:503,"text/plain; charset=utf-8",ok?"指令已发送，请在播放器上确认声音":"接收端未就绪或当前播放不属于本次试听");goto done;
 }
 reply(s,404,"text/plain","not found");
 done:close(s);pthread_mutex_lock(&slots_lock);slots--;pthread_mutex_unlock(&slots_lock);return 0;
}
static int discover_target(char *ip,unsigned *port){
 int s=socket(AF_INET,SOCK_DGRAM,0);if(s<0)return 0;deadline(s);struct timeval timeout={2,0};setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof timeout);
 struct sockaddr_in a={.sin_family=AF_INET};inet_pton(AF_INET,phone_ip,&a.sin_addr);if(bind(s,(void *)&a,sizeof a)){close(s);return 0;}
 a.sin_port=htons(1900);inet_pton(AF_INET,disc_ip,&a.sin_addr);
 const char msg[]="M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\nMAN: \"ssdp:discover\"\r\nMX: 1\r\nST: urn:schemas-upnp-org:device:MediaRenderer:1\r\n\r\n";
 if(sendto(s,msg,sizeof msg-1,0,(void *)&a,sizeof a)<0){close(s);return 0;}
 char data[4096];struct sockaddr_in peer;socklen_t n=sizeof peer;
 for(int k=0;k<16;k++){ssize_t got=recvfrom(s,data,sizeof data-1,0,(void *)&peer,&n);if(got<=0)break;data[got]=0;if(peer.sin_addr.s_addr!=a.sin_addr.s_addr)continue;char *line=strcasestr(data,"location:");if(line){char *end=strstr(line,"\r\n");if(end)*end=0;const char *url=strstr(line,"http://");if(url&&sscanf(url,"http://%63[^:]:%u/",ip,port)==2){struct in_addr check;if(inet_pton(AF_INET,ip,&check)==1&&*port>0&&*port<=65535){close(s);return 1;}}}}
 close(s);return 0;
}
static int set_addresses(const char *phone,const char *disc){
 struct in_addr a,b;
 if(inet_pton(AF_INET,phone,&a)!=1||inet_pton(AF_INET,disc,&b)!=1)return 0;
 if(a.s_addr==b.s_addr)return 0;
 phone_ip=phone;disc_ip=disc;return 1;
}
int main(int argc,char **argv){
 if(argc==5&&!strcmp(argv[1],"status")){
  control_file=argv[2];if(!set_addresses(argv[3],argv[4]))return 2;
  char response[16384];int ok=control("GetTransportInfo","",response,sizeof response);puts(response);return ok?0:6;
 }
 if(argc==4&&!strcmp(argv[1],"discover")){
  if(!set_addresses(argv[2],argv[3]))return 2;char ip[64];unsigned port;
  if(!discover_target(ip,&port))return 5;printf("LOCATION: http://%s:%u/description.xml\n",ip,port);return 0;
 }
 if(argc!=5)return 2;
 live_mode=!strcmp(argv[1],"--tap")?2:!strcmp(argv[1],"--system");audio_file=argv[1];control_file=argv[2];if(!set_addresses(argv[3],argv[4]))return 2;
 signal(SIGPIPE,SIG_IGN);if(!live_mode)alarm(3600);
 int s=socket(AF_INET,SOCK_STREAM,0),one=1;setsockopt(s,SOL_SOCKET,SO_REUSEADDR,&one,sizeof one);
 struct sockaddr_in a={.sin_family=AF_INET,.sin_port=htons(39484)};inet_pton(AF_INET,phone_ip,&a.sin_addr);
 if(bind(s,(void *)&a,sizeof a)||listen(s,4)){perror("listen");return 3;}
 printf("READY http://%s:39484/ peer=%s\n",phone_ip,disc_ip);fflush(stdout);
 for(;;){struct sockaddr_in peer;socklen_t n=sizeof peer;int c=accept(s,(void *)&peer,&n);if(c<0)continue;if((peer.sin_addr.s_addr&htonl(0xffffff00u))!=(a.sin_addr.s_addr&htonl(0xffffff00u))){close(c);continue;}pthread_mutex_lock(&slots_lock);if(slots>=4){pthread_mutex_unlock(&slots_lock);close(c);continue;}slots++;pthread_mutex_unlock(&slots_lock);pthread_t t;if(pthread_create(&t,0,client,(void *)(intptr_t)c)){close(c);pthread_mutex_lock(&slots_lock);slots--;pthread_mutex_unlock(&slots_lock);}else pthread_detach(t);}
}
