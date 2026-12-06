/* Consume the standard Bluetooth cover client cache only in BT receive mode.
 * Decode once per cover; share the existing two cover pixel buffers because
 * Direct and Bluetooth receive are mutually exclusive. */
static unsigned bt_cover_poll_at,bt_cover_pid,bt_cover_generation,bt_cover_id,bt_cover_stamp;
static int bt_cover_ready;
static void bt_cover_poll(unsigned t){
 /* mq_ui uses mode 3 for BT receive; PLAYER normalizes it to mode 2. */
 if(*(unsigned *)0x8e16d4!=3){bt_cover_ready=0;bt_cover_pid=bt_cover_generation=bt_cover_id=0;return;}
 if(t-bt_cover_poll_at<500)return;bt_cover_poll_at=t;
 char text[256];unsigned pid=0,generation=0,id=0,ready=0;
 if(!textread("/tmp/disc-runtime/bt-cover.state",text,sizeof text)||sscanf(text,"pid=%u\ngeneration=%u\nid=%u\nready=%u",&pid,&generation,&id,&ready)!=4){
  if(!bt_cover_pid||kill((int)bt_cover_pid,0))bt_cover_ready=0;return;
 }
 if(!pid||kill((int)pid,0)){bt_cover_ready=0;return;}
 /* ready=0 means the next track is being fetched. Keep the displayed,
  * decoded image within this connection, exactly as the Direct receiver
  * keeps its old pixel buffer until a complete replacement can be decoded. */
 if(pid!=bt_cover_pid||generation!=bt_cover_generation)bt_cover_ready=0;
 if(!ready)return;
 if(bt_cover_ready&&pid==bt_cover_pid&&generation==bt_cover_generation&&id==bt_cover_id)return;
 int f=open("/tmp/disc-runtime/bt-cover.jpg",0);if(f<0)return;
 unsigned bytes=0;while(bytes<sizeof direct_cover_encoded){int n=read(f,direct_cover_encoded+bytes,sizeof direct_cover_encoded-bytes);if(n<=0)break;bytes+=(unsigned)n;}
 unsigned char extra;int too_large=read(f,&extra,1)>0;close(f);if(too_large)return;
 direct_cover_format=1;if(!direct_cover_decode(bytes))return;
 bt_cover_pid=pid;bt_cover_generation=generation;bt_cover_id=id;bt_cover_stamp++;bt_cover_ready=1;
}
