package com.disc.media;

import android.content.Context;
import android.graphics.*;
import android.media.MediaMetadata;
import android.media.session.*;
import android.os.*;
import java.io.*;
import java.net.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.util.*;

/** Session-owned root helper. Audio never passes through this process. */
public final class MediaBridge {
 static final String RUN="/data/local/tmp/disc-direct/";
 final Context context;
 final Handler main=new Handler(Looper.getMainLooper());
 final MediaSessionManager manager;
 MediaController current;
 static final class Snapshot {
  final byte[] title,artist,album,cover;
  final int coverId,state,duration,position;
  Snapshot(byte[] t,byte[] a,byte[] l,byte[] c,int id,int s,int d,int p){title=t;artist=a;album=l;cover=c;coverId=id;state=s;duration=d;position=p;}
 }
 volatile Snapshot snapshot=new Snapshot(new byte[0],new byte[0],new byte[0],new byte[0],0,0,0,0);
 int nextCover=1;
 final MediaController.Callback callback=new MediaController.Callback(){
  public void onMetadataChanged(MediaMetadata m){metadata(m);}
  public void onPlaybackStateChanged(PlaybackState p){playback(p);}
  public void onSessionDestroyed(){current=null;select();}
 };
 MediaBridge(Context c)throws Exception{context=c;manager=(MediaSessionManager)MediaSessionManager.class.getConstructor(Context.class).newInstance(c);}
 void select(){
  try{
   MediaController chosen=null;
   for(MediaController c:manager.getActiveSessions(null)){
    if("com.disc.direct".equals(c.getPackageName()))continue;
    if(chosen==null)chosen=c;
    PlaybackState p=c.getPlaybackState();if(p!=null&&p.getState()==PlaybackState.STATE_PLAYING){chosen=c;break;}
   }
   if((chosen==null)!=(current==null)||(chosen!=null&&!chosen.getSessionToken().equals(current.getSessionToken()))){
    if(current!=null)current.unregisterCallback(callback);
    current=chosen;
    if(current!=null)current.registerCallback(callback,main);
    metadata(current==null?null:current.getMetadata());playback(current==null?null:current.getPlaybackState());
   }
  }catch(Exception e){System.err.println("select: "+e);}
 }
 static byte[] text(MediaMetadata m,String key,int max){
  CharSequence v=m==null?null:m.getText(key);
  byte[] b=(v==null?"":v.toString().replace('\n',' ').replace('\r',' ')).getBytes(StandardCharsets.UTF_8);
  if(b.length<=max)return b;int n=max;while(n>0&&(b[n]&192)==128)n--;return Arrays.copyOf(b,n);
 }
 void metadata(MediaMetadata m){
  byte[] t=text(m,MediaMetadata.METADATA_KEY_TITLE,192),a=text(m,MediaMetadata.METADATA_KEY_ARTIST,144),l=text(m,MediaMetadata.METADATA_KEY_ALBUM,192);
  Bitmap art=null;
  if(m!=null){art=m.getBitmap(MediaMetadata.METADATA_KEY_ART);if(art==null)art=m.getBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART);if(art==null)art=m.getBitmap(MediaMetadata.METADATA_KEY_DISPLAY_ICON);}
  if(art==null&&m!=null){
   String uri=m.getString(MediaMetadata.METADATA_KEY_ART_URI);if(uri==null)uri=m.getString(MediaMetadata.METADATA_KEY_ALBUM_ART_URI);
   if(uri!=null)try(InputStream in=context.getContentResolver().openInputStream(Uri(uri))){BitmapFactory.Options o=new BitmapFactory.Options();o.inSampleSize=2;art=BitmapFactory.decodeStream(in,null,o);}catch(Exception ignored){}
  }
  byte[] cover=new byte[0];
  if(art!=null&&!art.isRecycled()){
   Bitmap scaled=Bitmap.createScaledBitmap(art,360,360,true);ByteArrayOutputStream out=new ByteArrayOutputStream();
   for(int quality=92;quality>=36;quality-=8){out.reset();scaled.compress(Bitmap.CompressFormat.JPEG,quality,out);if(out.size()<=49152)break;}
   if(out.size()<=49152)cover=out.toByteArray();if(scaled!=art)scaled.recycle();
  }
  Snapshot old=snapshot;
  int id=cover.length==0?0:Arrays.equals(cover,old.cover)?old.coverId:nextCover++;
  int d=m==null?0:(int)Math.min(Integer.MAX_VALUE,m.getLong(MediaMetadata.METADATA_KEY_DURATION));
  snapshot=new Snapshot(t,a,l,cover,id,old.state,d,old.position);
  System.err.println("metadata title="+new String(t,StandardCharsets.UTF_8)+" cover="+id+" bytes="+cover.length);
 }
 static android.net.Uri Uri(String value){return android.net.Uri.parse(value);}
 void playback(PlaybackState p){Snapshot s=snapshot;snapshot=new Snapshot(s.title,s.artist,s.album,s.cover,s.coverId,p==null?0:p.getState(),s.duration,p==null?0:(int)Math.min(Integer.MAX_VALUE,p.getPosition()));}
 void mediaKey(MediaController controller,int code){
  long t=SystemClock.uptimeMillis();
  android.view.KeyEvent down=new android.view.KeyEvent(t,t,android.view.KeyEvent.ACTION_DOWN,code,0);
  android.view.KeyEvent up=new android.view.KeyEvent(t,t,android.view.KeyEvent.ACTION_UP,code,0);
  controller.dispatchMediaButtonEvent(down);controller.dispatchMediaButtonEvent(up);
 }
 void command(int action){
  select();if(current==null)return;
  MediaController.TransportControls c=current.getTransportControls();
  if(action==1){PlaybackState p=current.getPlaybackState();if(p!=null&&p.getState()==PlaybackState.STATE_PLAYING)mediaKey(current,android.view.KeyEvent.KEYCODE_MEDIA_PAUSE);else mediaKey(current,android.view.KeyEvent.KEYCODE_MEDIA_PLAY);}
  else if(action==2)c.skipToPrevious();else if(action==3)c.skipToNext();
  else if(action==5)mediaKey(current,android.view.KeyEvent.KEYCODE_MEDIA_PLAY);else if(action==6)mediaKey(current,android.view.KeyEvent.KEYCODE_MEDIA_PAUSE);
  System.err.println("command="+action+" package="+current.getPackageName());
 }
 static int stateInt(String text,String key){for(String line:text.split("\n"))if(line.startsWith(key+"="))try{return Integer.parseInt(line.substring(key.length()+1).trim());}catch(Exception ignored){}return 0;}
 static String file(String name){try{return new String(java.nio.file.Files.readAllBytes(java.nio.file.Paths.get(RUN+name)),StandardCharsets.UTF_8);}catch(Exception e){return "";}}
 void network(String phone,String peer)throws Exception{
  InetAddress address=InetAddress.getByName(peer);int acknowledged=0,lastCover=0,seq=0;
  long sent=0,artSent=0;final int[] acceptedSeq={0};
  try(DatagramSocket socket=new DatagramSocket(new InetSocketAddress(InetAddress.getByName(phone),39489))){
   socket.setSoTimeout(100);
   for(;;){
    Snapshot s=snapshot;long now=SystemClock.elapsedRealtime();
    if(now-sent>=250){
     sent=now;String tap=file("tap.state"),stream=file("stream.state");
     ByteBuffer b=ByteBuffer.allocate(56+s.title.length+s.artist.length+s.album.length).order(ByteOrder.LITTLE_ENDIAN);
     b.putInt(0x344d4444).putInt(++seq).putInt(stateInt(tap,"rate")).putInt(32).putInt(2).putInt(stateInt(stream,"bitrate_kbps")).putInt(s.state).putInt(s.duration).putInt(s.position)
      .putInt(s.title.length).putInt(s.artist.length).putInt(s.album.length).putInt(s.coverId).putInt(1).put(s.title).put(s.artist).put(s.album);
     socket.send(new DatagramPacket(b.array(),b.position(),address,39488));
    }
    if(s.coverId!=0&&s.coverId!=acknowledged&&(s.coverId!=lastCover||now-artSent>=1500)){
     lastCover=s.coverId;artSent=now;
     for(int at=0;at<s.cover.length;at+=1024){
      int n=Math.min(1024,s.cover.length-at);ByteBuffer b=ByteBuffer.allocate(16+n).order(ByteOrder.LITTLE_ENDIAN);
      b.putInt(0x34434444).putInt(s.coverId).putInt(at).putInt(s.cover.length).put(s.cover,at,n);
      socket.send(new DatagramPacket(b.array(),b.position(),address,39488));if((at/1024&3)==3)Thread.sleep(8);
     }
    }
    try{
     byte[] bytes=new byte[64];DatagramPacket p=new DatagramPacket(bytes,bytes.length);socket.receive(p);
     if(p.getAddress().equals(address)&&p.getLength()==12){ByteBuffer b=ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN);
      int magic=b.getInt(),id=b.getInt(),action=b.getInt();
      if(magic==0x34414444){if(action==0)acknowledged=id;else if(action==4){acknowledged=0;lastCover=0;}else if(action>=1&&action<=3)main.post(()->command(action));}
      else if(magic==0x35414444&&(action>=1&&action<=3||action==5||action==6)){
       final int sequence=id;final InetAddress target=p.getAddress();final int port=p.getPort();
       main.post(()->{
        if(sequence!=acceptedSeq[0]){command(action);acceptedSeq[0]=sequence;}
        byte[] ack=ByteBuffer.allocate(12).order(ByteOrder.LITTLE_ENDIAN).putInt(0x354b4444).putInt(sequence).putInt(action).array();
        try{socket.send(new DatagramPacket(ack,ack.length,target,port));}catch(Exception ignored){}
       });
      }
     }
    }catch(SocketTimeoutException ignored){}
   }
  }
 }
 public static void main(String[] args){try{run(args);}catch(Throwable e){e.printStackTrace();System.exit(1);}}
 static void run(String[] args)throws Exception{
  if(args.length!=2)throw new IllegalArgumentException("phoneIp discIp");
  // This ROM prints each DatagramSocket send on stdout. Keep diagnostics on
  // stderr without producing an unbounded per-packet log.
  System.setOut(new PrintStream(new OutputStream(){public void write(int b){}}));
  Looper.prepareMainLooper();
  // app_process does not run the normal application media-module initializer.
  Class<?> services=Class.forName("android.media.MediaServiceManager");
  Class.forName("android.media.MediaFrameworkPlatformInitializer").getMethod("setMediaServiceManager",services).invoke(null,services.getConstructor().newInstance());
  Class<?> thread=Class.forName("android.app.ActivityThread");Object owner=thread.getMethod("systemMain").invoke(null);
  Context context=((Context)thread.getMethod("getSystemContext").invoke(owner)).createPackageContext("com.android.shell",0);
  MediaBridge bridge=new MediaBridge(context);
  System.err.println("media bridge: session manager ready");
  bridge.manager.addOnActiveSessionsChangedListener(list->bridge.select(),null,bridge.main);bridge.select();
  new Thread(()->{for(;;)try{bridge.network(args[0],args[1]);}catch(Exception e){System.err.println("network: "+e);try{Thread.sleep(1000);}catch(InterruptedException stop){return;}}},"disc-media-link").start();
  Looper.loop();
 }
}
