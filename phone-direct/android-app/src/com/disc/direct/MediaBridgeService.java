package com.disc.direct;
import android.content.*;
import android.graphics.*;
import android.media.MediaMetadata;
import android.media.session.*;
import android.os.*;
import android.service.notification.NotificationListenerService;
import java.net.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.io.ByteArrayOutputStream;

/** Media information/control side channel. PCM never passes through this service. */
public final class MediaBridgeService extends NotificationListenerService {
 final Handler main=new Handler(Looper.getMainLooper());
 MediaSessionManager manager;MediaController current;static volatile boolean running;
 static volatile byte[] title=new byte[0],artist=new byte[0],album=new byte[0],cover=new byte[0];
 static volatile int state,duration,position,coverId;static int nextCover=1;static volatile long metaSeq;
 final MediaController.Callback callback=new MediaController.Callback(){
  public void onMetadataChanged(MediaMetadata m){updateMetadata(m);}
  public void onPlaybackStateChanged(PlaybackState p){updatePlayback(p);}
  public void onSessionDestroyed(){select();}
 };
 final MediaSessionManager.OnActiveSessionsChangedListener sessions=list->select();
 public void onListenerConnected(){if(running)return;manager=(MediaSessionManager)getSystemService(MEDIA_SESSION_SERVICE);manager.addOnActiveSessionsChangedListener(sessions,new ComponentName(this,MediaBridgeService.class),main);select();running=true;}
 public void onListenerDisconnected(){running=false;if(current!=null)current.unregisterCallback(callback);if(manager!=null)manager.removeOnActiveSessionsChangedListener(sessions);current=null;}
 void select(){try{List<MediaController> list=manager.getActiveSessions(new ComponentName(this,MediaBridgeService.class));MediaController chosen=null;for(MediaController c:list){if(chosen==null)chosen=c;PlaybackState s=c.getPlaybackState();if(s!=null&&s.getState()==PlaybackState.STATE_PLAYING){chosen=c;break;}}
  if((chosen==null)!=(current==null)||(chosen!=null&&!chosen.getSessionToken().equals(current.getSessionToken()))){if(current!=null)current.unregisterCallback(callback);current=chosen;if(current!=null)current.registerCallback(callback,main);updateMetadata(current==null?null:current.getMetadata());updatePlayback(current==null?null:current.getPlaybackState());}
 }catch(SecurityException ignored){}}
 static byte[] text(MediaMetadata m,String key,int max){CharSequence v=m==null?null:m.getText(key);byte[] b=(v==null?"":v.toString().replace('\n',' ').replace('\r',' ')).getBytes(StandardCharsets.UTF_8);if(b.length<=max)return b;int n=max;while(n>0&&(b[n]&192)==128)n--;return Arrays.copyOf(b,n);}
 void updateMetadata(MediaMetadata m){title=text(m,MediaMetadata.METADATA_KEY_TITLE,192);artist=text(m,MediaMetadata.METADATA_KEY_ARTIST,144);album=text(m,MediaMetadata.METADATA_KEY_ALBUM,192);duration=m==null?0:(int)Math.min(Integer.MAX_VALUE,m.getLong(MediaMetadata.METADATA_KEY_DURATION));
  Bitmap art=null;if(m!=null){art=m.getBitmap(MediaMetadata.METADATA_KEY_ART);if(art==null)art=m.getBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART);if(art==null)art=m.getBitmap(MediaMetadata.METADATA_KEY_DISPLAY_ICON);}
  if(art==null&&m!=null){String uri=m.getString(MediaMetadata.METADATA_KEY_ART_URI);if(uri==null)uri=m.getString(MediaMetadata.METADATA_KEY_ALBUM_ART_URI);if(uri!=null)try(java.io.InputStream input=getContentResolver().openInputStream(android.net.Uri.parse(uri))){BitmapFactory.Options o=new BitmapFactory.Options();o.inSampleSize=2;art=BitmapFactory.decodeStream(input,null,o);}catch(Exception ignored){}}
  byte[] raw=new byte[0];if(art!=null&&!art.isRecycled()){Bitmap scaled=Bitmap.createScaledBitmap(art,360,360,true);ByteArrayOutputStream encoded=new ByteArrayOutputStream();
   for(int quality=92;quality>=36;quality-=8){encoded.reset();scaled.compress(Bitmap.CompressFormat.JPEG,quality,encoded);if(encoded.size()<=49152)break;}
   if(encoded.size()<=49152)raw=encoded.toByteArray();if(scaled!=art)scaled.recycle();}
  cover=raw;coverId=raw.length==0?0:nextCover++;metaSeq++;android.util.Log.i("DiscMediaBridge","metadata titleBytes="+title.length+" artistBytes="+artist.length+" coverBytes="+raw.length);
 }
 void updatePlayback(PlaybackState p){state=p==null?0:p.getState();position=p==null?0:(int)Math.min(Integer.MAX_VALUE,p.getPosition());metaSeq++;}
 /* Local publication for the DWP2 sender: one blob per read, no root, no files.
    Layout (LE): magic DWM1, seq, state, duration, position, coverId,
    titleLen, artistLen, albumLen, coverLen, then the four byte arrays. */
 static void publish(){
  final DirectService owner=DirectService.getInstance();if(owner==null)return;
  try(ServerSocket server=new ServerSocket(39486,1,InetAddress.getByName("127.0.0.1"))){
   android.util.Log.i("DiscMediaBridge","local publish on 127.0.0.1:39486");
   server.setSoTimeout(1000);
   while(DirectService.getInstance()==owner){
    try(Socket client=server.accept()){
     client.setTcpNoDelay(true);java.io.OutputStream out=client.getOutputStream();
     while(DirectService.getInstance()==owner){
      byte[] t=title,a=artist,l=album,art=cover;
      ByteBuffer b=ByteBuffer.allocate(40+t.length+a.length+l.length+art.length).order(ByteOrder.LITTLE_ENDIAN);
      b.putInt(0x314d5744).putInt((int)metaSeq).putInt(state).putInt(duration).putInt(position).putInt(coverId)
       .putInt(t.length).putInt(a.length).putInt(l.length).putInt(art.length).put(t).put(a).put(l).put(art);
      out.write(b.array());out.flush();Thread.sleep(500);
     }
    }catch(Exception ignored){}
   }
  }catch(Exception e){android.util.Log.e("DiscMediaBridge","local publish",e);}
 }
 void command(int action){try{select();if(current==null){android.util.Log.w("DiscMediaBridge","command="+action+" ignored: no current session");return;}MediaController.TransportControls c=current.getTransportControls();PlaybackState before=current.getPlaybackState();android.util.Log.i("DiscMediaBridge","command action="+action+" before="+(before==null?-1:before.getState())+" pkg="+current.getPackageName());if(action==1){PlaybackState p=current.getPlaybackState();if(p!=null&&p.getState()==PlaybackState.STATE_PLAYING)c.pause();else c.play();}else if(action==2)c.skipToPrevious();else if(action==3)c.skipToNext();else if(action==5)c.play();else if(action==6)c.pause();}catch(Exception e){android.util.Log.e("DiscMediaBridge","command failed action="+action,e);}}
 void network(){DatagramSocket socket=null;String endpoint="";int acknowledged=0,seq=0,lastCover=0;long sent=0,artSent=0;
  try{while(running){DirectService service=DirectService.getInstance();String phone=service==null?null:service.getPhoneIp(),peer=service==null?null:service.getDiscIp();if(service==null||!service.isReadyForPlayback()||phone==null||peer==null){if(socket!=null){socket.close();socket=null;endpoint="";}Thread.sleep(250);continue;}
   String key=phone+"/"+peer;if(!key.equals(endpoint)){if(socket!=null)socket.close();socket=new DatagramSocket(new InetSocketAddress(InetAddress.getByName(phone),39489));socket.setSoTimeout(100);endpoint=key;acknowledged=0;sent=0;}
   InetAddress address=InetAddress.getByName(peer);long now=SystemClock.elapsedRealtime();if(now-sent>=250){sent=now;RootController root=service.getRoot();byte[] t=title,a=artist,l=album;ByteBuffer b=ByteBuffer.allocate(56+t.length+a.length+l.length).order(ByteOrder.LITTLE_ENDIAN);b.putInt(0x344d4444).putInt(++seq).putInt(root.getSourceRate()).putInt(root.getTransportBits()).putInt(2).putInt(root.getStreamKbps()).putInt(state).putInt(duration).putInt(position).putInt(t.length).putInt(a.length).putInt(l.length).putInt(coverId).putInt(1);b.put(t).put(a).put(l);socket.send(new DatagramPacket(b.array(),b.position(),address,39488));}
   int id=coverId;byte[] art=cover;if(id!=0&&id!=acknowledged&&(id!=lastCover||now-artSent>=1500)){lastCover=id;artSent=now;for(int at=0;at<art.length;at+=1024){int n=Math.min(1024,art.length-at);ByteBuffer b=ByteBuffer.allocate(16+n).order(ByteOrder.LITTLE_ENDIAN);b.putInt(0x34434444).putInt(id).putInt(at).putInt(art.length).put(art,at,n);socket.send(new DatagramPacket(b.array(),b.position(),address,39488));if((at/1024&3)==3)Thread.sleep(8);}}
   try{byte[] data=new byte[64];DatagramPacket packet=new DatagramPacket(data,data.length);socket.receive(packet);if(packet.getAddress().equals(address)&&packet.getLength()==12){ByteBuffer b=ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN);int magic=b.getInt(),packetSeq=b.getInt(),action=b.getInt();if(magic==0x34414444){if(action==0)acknowledged=packetSeq;else if(action==4){acknowledged=0;lastCover=0;}else if(action>=1&&action<=3)main.post(()->command(action));}else if(magic==0x35414444&&(action>=1&&action<=3||action==5||action==6)){android.util.Log.i("DiscMediaBridge","control packet seq="+packetSeq+" action="+action);ByteBuffer ack=ByteBuffer.allocate(12).order(ByteOrder.LITTLE_ENDIAN);ack.putInt(0x354b4444).putInt(packetSeq).putInt(action);socket.send(new DatagramPacket(ack.array(),ack.position(),address,39488));main.post(()->command(action));}}}catch(SocketTimeoutException ignored){}
  }}catch(Exception e){android.util.Log.e("DiscMediaBridge","Media link",e);}finally{if(socket!=null)socket.close();if(running)main.postDelayed(()->{if(running)new Thread(this::network,"disc-media-link").start();},1000);}
 }
}
