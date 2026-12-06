/* Validate the actual object before publishing. A successful OBEX response
 * alone can still be the tail of an interrupted image transaction. */
#include "cover_limits.h"
static int cover_jpeg_complete(const unsigned char *p,unsigned n){
 if(n<24||p[0]!=255||p[1]!=216||p[n-2]!=255||p[n-1]!=217)return 0;
 unsigned at=2;int frame=0;
 while(at+1<n){
  if(p[at++]!=255)return 0;while(at<n&&p[at]==255)at++;if(at>=n)return 0;
  unsigned marker=p[at++];if(marker==217)return 0;
  if(marker==1||(marker>=208&&marker<=215))continue;
  if(at+2>n)return 0;unsigned span=(unsigned)p[at]*256+p[at+1];
  if(span<2||span>n-at)return 0;
  if(marker==218)return frame&&at+span<n-2;
  if(marker>=192&&marker<=207&&marker!=196&&marker!=200&&marker!=204){
   if(span<8)return 0;unsigned h=(unsigned)p[at+3]*256+p[at+4],w=(unsigned)p[at+5]*256+p[at+6];
   if(!w||!h||w>360||h>360)return 0;frame=1;
  }
  at+=span;
 }
 return 0;
}
static int cover_image_file(const char *path,unsigned bytes,unsigned expected,int have_expected){
 if(bytes<24||bytes>DISC_BT_COVER_MAX_BYTES||(have_expected&&bytes!=expected)){errno=EBADMSG;return 0;}
 FILE *f=fopen(path,"rb");if(!f)return 0;unsigned char *data=malloc(bytes);if(!data){fclose(f);return 0;}
 int ok=fread(data,1,bytes,f)==bytes&&fgetc(f)==EOF&&cover_jpeg_complete(data,bytes);
 free(data);fclose(f);if(!ok)errno=EBADMSG;return ok;
}
