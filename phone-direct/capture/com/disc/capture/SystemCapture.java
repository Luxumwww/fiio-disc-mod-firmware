package com.disc.capture;

import android.content.AttributionSource;
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioRecord;
import android.os.Looper;
import android.os.Parcel;
import java.lang.ref.WeakReference;
import java.lang.reflect.*;
import java.net.*;
import java.io.*;
import java.util.concurrent.atomic.AtomicBoolean;

/** Root-only system-output capture, never a microphone. See THIRD_PARTY.md. */
public final class SystemCapture {
    static final int RATE=48000, ENCODING=AudioFormat.ENCODING_PCM_16BIT;
    static volatile AudioRecord active;
    static volatile Socket currentSocket;
    static final AtomicBoolean busy=new AtomicBoolean();
    static void field(Object target,String name,Object value)throws Exception {
        Field f=AudioRecord.class.getDeclaredField(name);f.setAccessible(true);f.set(target,value);
    }
    static Object call(Object target,String name,Class<?>[] types,Object... args)throws Exception {
        Method m=target.getClass().getDeclaredMethod(name,types);m.setAccessible(true);return m.invoke(target,args);
    }
    // Adapted from scrcpy's Vivo workaround: bypass the vendor Java constructor,
    // retaining AudioRecord's own parameter checks and native initialization.
    static AudioRecord create()throws Exception {
        Constructor<AudioRecord> ctor=AudioRecord.class.getDeclaredConstructor(long.class);ctor.setAccessible(true);
        AudioRecord r=ctor.newInstance(0L);
        try {
            field(r,"mRecordingState",AudioRecord.RECORDSTATE_STOPPED);
            field(r,"mInitializationLooper",Looper.getMainLooper());
            AudioAttributes.Builder ab=new AudioAttributes.Builder();
            Method preset=ab.getClass().getMethod("setInternalCapturePreset",int.class);
            preset.invoke(ab,8); // REMOTE_SUBMIX: system output, not MIC.
            AudioAttributes attributes=ab.build();
            field(r,"mAudioAttributes",attributes);
            call(r,"audioParamCheck",new Class<?>[]{int.class,int.class,int.class},8,RATE,ENCODING);
            field(r,"mChannelCount",2);field(r,"mChannelMask",AudioFormat.CHANNEL_IN_STEREO);
            int size=AudioRecord.getMinBufferSize(RATE,AudioFormat.CHANNEL_IN_STEREO,ENCODING)*8;
            if(size<=0)throw new IOException("No remote-submix input profile");
            call(r,"audioBuffSizeCheck",new Class<?>[]{int.class},size);
            AttributionSource attribution=new AttributionSource.Builder(2000).setPackageName("com.android.shell").build();
            Method scoped=AttributionSource.class.getDeclaredMethod("asScopedParcelState");scoped.setAccessible(true);
            int[] rates={RATE},session={0};
            try(AutoCloseable state=(AutoCloseable)scoped.invoke(attribution)) {
                Method parcelMethod=state.getClass().getDeclaredMethod("getParcel");parcelMethod.setAccessible(true);
                Parcel parcel=(Parcel)parcelMethod.invoke(state);
                Method setup=AudioRecord.class.getDeclaredMethod("native_setup",Object.class,Object.class,int[].class,int.class,
                    int.class,int.class,int.class,int[].class,Parcel.class,long.class,int.class,int.class);
                setup.setAccessible(true);
                int result=(Integer)setup.invoke(r,new WeakReference<AudioRecord>(r),attributes,rates,
                    AudioFormat.CHANNEL_IN_STEREO,0,ENCODING,size,session,parcel,0L,0,0);
                if(result!=0)throw new IOException("AudioRecord native_setup="+result);
            }
            field(r,"mSampleRate",rates[0]);field(r,"mSessionId",session[0]);
            field(r,"mState",AudioRecord.STATE_INITIALIZED);
            return r;
        }catch(Exception e){r.release();throw e;}
    }
    static void pump(Socket socket)throws Exception {
        AudioRecord r=create();active=r;
        try {
            r.startRecording();
            if(r.getRecordingState()!=AudioRecord.RECORDSTATE_RECORDING)throw new IOException("Capture did not start");
            System.out.println("capture=running rate="+r.getSampleRate()+" bits=16 channels=2 source=system");
            byte[] data=new byte[3840];OutputStream output=socket.getOutputStream();
            while(!socket.isClosed()) {
                int n=r.read(data,0,data.length,AudioRecord.READ_BLOCKING);
                if(n<0)throw new IOException("AudioRecord read="+n);
                if(n>0)output.write(data,0,n);
            }
        }finally {active=null;r.release();System.out.println("capture=stopped");}
    }
    public static void main(String[] args)throws Exception {
        Looper.prepareMainLooper();
        if(args.length==1&&args[0].equals("probe")) {
            AudioRecord r=create();
            try {r.startRecording();byte[] b=new byte[3840];int n=r.read(b,0,b.length,AudioRecord.READ_BLOCKING);
                System.out.println("capture=ready source="+r.getAudioSource()+" rate="+r.getSampleRate()+" bits=16 channels="+r.getChannelCount()+" read="+n);
            }finally {r.release();}
            return;
        }
        // Explicit root-only diagnostic: one local reference client, auto exit.
        if(args.length==1&&args[0].equals("reference")) {
            try(ServerSocket server=new ServerSocket(39486,1,InetAddress.getByName("127.0.0.1"))) {
                server.setSoTimeout(20000);
                try(Socket client=server.accept()){pump(client);}
            }
            return;
        }
        if(args.length==1&&args[0].equals("route")) {
            AudioRecord r=create();active=r;
            Runtime.getRuntime().addShutdownHook(new Thread(()->r.release()));
            try {r.startRecording();System.out.println("routing=held source=REMOTE_SUBMIX data=discarded");
                byte[] discard=new byte[3840];while(r.read(discard,0,discard.length,AudioRecord.READ_BLOCKING)>=0){}
            }finally {active=null;r.release();}
            return;
        }
        Runtime.getRuntime().addShutdownHook(new Thread(()->{AudioRecord r=active;if(r!=null)r.release();}));
        try(ServerSocket server=new ServerSocket(39485,1,InetAddress.getByName("127.0.0.1"))) {
            System.out.println("capture=waiting rate=48000 bits=16 channels=2");
            while(true) {
                Socket socket=server.accept();
                // The stock decoder opens a metadata probe, then a playback
                // connection. Hand over from the probe instead of rejecting
                // playback while its previous recorder is still releasing.
                if(busy.get()) {
                    Socket old=currentSocket;if(old!=null)old.close();
                    for(int i=0;i<100&&busy.get();i++)Thread.sleep(20);
                }
                if(!busy.compareAndSet(false,true)){socket.close();continue;}
                currentSocket=socket;
                new Thread(()->{try(Socket s=socket){s.setSendBufferSize(16384);s.setTcpNoDelay(true);pump(s);}
                    catch(Exception e){System.err.println("capture=error "+e);}
                    finally{currentSocket=null;busy.set(false);}},"system-audio").start();
            }
        }
    }
}
