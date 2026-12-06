package com.disc.direct;

import android.app.Activity;
import android.media.*;
import android.os.*;
import android.widget.TextView;
import java.nio.*;

/** Shell-only, deterministic low-level signal fixture. No user volume changes. */
public final class ToneTestActivity extends Activity {
    volatile boolean cancel;
    AudioTrack track;
    AudioManager manager;
    AudioFocusRequest focus;
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        int rate=getIntent().getIntExtra("rate",48000);
        if(rate!=44100&&rate!=48000&&rate!=192000){finish();return;}
        int duration=Math.min(20,Math.max(6,getIntent().getIntExtra("seconds",12)));
        TextView label=new TextView(this);label.setText("音频链路测试\n\n"+rate+" Hz / PCM32\n低电平测试信号 · 不改音量\n测试结束后自动返回");
        label.setTextSize(20);label.setPadding(60,150,60,40);setContentView(label);
        manager=(AudioManager)getSystemService(AUDIO_SERVICE);
        AudioAttributes attributes=new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build();
        focus=new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT).setAudioAttributes(attributes).setOnAudioFocusChangeListener(change->{}).build();
        if(manager.requestAudioFocus(focus)!=AudioManager.AUDIOFOCUS_REQUEST_GRANTED){finish();return;}
        final int sampleRate=rate;
        final boolean floating=getIntent().getBooleanExtra("float",false);
        final int encoding=floating?AudioFormat.ENCODING_PCM_FLOAT:AudioFormat.ENCODING_PCM_32BIT;
        new Thread(()->{
            try {
                AudioFormat f=new AudioFormat.Builder().setSampleRate(sampleRate).setChannelMask(AudioFormat.CHANNEL_OUT_STEREO).setEncoding(encoding).build();
                int min=AudioTrack.getMinBufferSize(sampleRate,AudioFormat.CHANNEL_OUT_STEREO,encoding);
                track=new AudioTrack.Builder().setAudioAttributes(attributes).setAudioFormat(f).setTransferMode(AudioTrack.MODE_STREAM).setBufferSizeInBytes(Math.max(min,sampleRate*8/5)).build();
                track.play();
                int block=sampleRate/50;
                ByteBuffer data=ByteBuffer.allocateDirect(block*8).order(ByteOrder.LITTLE_ENDIAN);
                for(int position=0;position<sampleRate*duration&&!cancel;position+=block){
                    data.clear();
                    for(int i=0;i<block;i++){
                        double t=(position+i)/(double)sampleRate;
                        // One-second silence permits route settling, then coherent
                        // 997 Hz left / 1999 Hz right at -40 dBFS peak.
                        double fade=Math.min(1,Math.max(0,(t-1)*10));
                        if(t>duration-0.1)fade*=Math.max(0,(duration-t)*10);
                        int left=(int)Math.round(2147483647.0*.01*fade*Math.sin(2*Math.PI*997*t));
                        int right=(int)Math.round(2147483647.0*.01*fade*Math.sin(2*Math.PI*1999*t));
                        if(floating){data.putFloat((float)(left/2147483648.0));data.putFloat((float)(right/2147483648.0));}
                        else {data.putInt(left);data.putInt(right);}
                    }
                    data.flip();while(data.hasRemaining()&&!cancel){int n=track.write(data,data.remaining(),AudioTrack.WRITE_BLOCKING);if(n<0)throw new IllegalStateException("AudioTrack.write="+n);}
                }
                if(!cancel)Thread.sleep(250);
            }catch(Exception e){android.util.Log.e("DiscToneTest","Test failed",e);}
            finally {if(track!=null){track.release();track=null;}manager.abandonAudioFocusRequest(focus);runOnUiThread(()->finish());}
        },"disc-test-tone").start();
    }
    protected void onDestroy(){cancel=true;super.onDestroy();}
}
