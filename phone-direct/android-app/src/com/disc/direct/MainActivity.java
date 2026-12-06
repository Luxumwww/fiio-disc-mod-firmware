package com.disc.direct;

import android.Manifest;
import android.app.*;
import android.content.*;
import android.content.pm.PackageManager;
import android.content.res.ColorStateList;
import android.graphics.*;
import android.graphics.drawable.*;
import android.net.wifi.p2p.WifiP2pDevice;
import android.os.*;
import android.provider.Settings;
import android.view.*;
import android.widget.*;
import java.util.*;

/** A connection remote for system audio. Diagnostics stay outside daily use. */
public final class MainActivity extends Activity implements DirectService.StateListener {
    static final int BG=0xfff3f4ef,INK=0xff162b25,MUTED=0xff697771,GREEN=0xff26745d,LIME=0xffd0eeab;
    DirectService service;boolean bound,updating;
    TextView badge,connectionTitle,connectionHint,transferHint,formatText,sourceNote;
    Button connectButton;Switch audioSwitch;
    AlertDialog devicesDialog,diagnostics;LinearLayout deviceList;
    String deviceSignature="";
    TextView deviceEmpty,diagnosticStatus;
    final ServiceConnection connection=new ServiceConnection(){
        public void onServiceConnected(ComponentName n,IBinder b){service=((DirectService.LocalBinder)b).getService();service.addListener(MainActivity.this);refresh();
            if(getIntent().getBooleanExtra(DirectService.EXTRA_OPEN_PAIRING,false)){getIntent().removeExtra(DirectService.EXTRA_OPEN_PAIRING);showDevices();}}
        public void onServiceDisconnected(ComponentName n){service=null;refresh();}
    };
    public void onCreate(Bundle b){super.onCreate(b);getWindow().setStatusBarColor(BG);getWindow().setNavigationBarColor(BG);
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR|View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR);buildUi();}
    protected void onStart(){super.onStart();Intent i=new Intent(this,DirectService.class);startForegroundService(i);bound=bindService(i,connection,BIND_AUTO_CREATE);}
    protected void onStop(){if(service!=null)service.removeListener(this);if(bound)unbindService(connection);bound=false;service=null;super.onStop();}
    protected void onNewIntent(Intent i){super.onNewIntent(i);setIntent(i);if(service!=null&&i.getBooleanExtra(DirectService.EXTRA_OPEN_PAIRING,false)){i.removeExtra(DirectService.EXTRA_OPEN_PAIRING);showDevices();}}
    public void onStateChanged(){if(!isDestroyed())refresh();}
    int dp(int v){return Math.round(v*getResources().getDisplayMetrics().density);}
    TextView text(String s,int size,int color){TextView t=new TextView(this);t.setText(s);t.setTextSize(size);t.setTextColor(color);t.setIncludeFontPadding(false);return t;}
    void bold(TextView t){t.setTypeface(Typeface.create("sans-serif-medium",Typeface.NORMAL));}
    LinearLayout column(){LinearLayout l=new LinearLayout(this);l.setOrientation(LinearLayout.VERTICAL);return l;}
    LinearLayout row(){LinearLayout l=new LinearLayout(this);l.setGravity(Gravity.CENTER_VERTICAL);l.setOrientation(LinearLayout.HORIZONTAL);return l;}
    GradientDrawable background(int color,int radius){GradientDrawable d=new GradientDrawable();d.setColor(color);d.setCornerRadius(dp(radius));return d;}
    void gap(LinearLayout p,int h){p.addView(new View(this),new LinearLayout.LayoutParams(1,dp(h)));}
    void add(LinearLayout p,View v,int top){LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(-1,-2);lp.topMargin=dp(top);p.addView(v,lp);}
    Button button(String s,boolean primary,View.OnClickListener click){Button b=new Button(this);b.setText(s);b.setTextSize(15);b.setAllCaps(false);bold(b);b.setMinHeight(dp(50));b.setMinimumHeight(dp(50));b.setPadding(dp(15),dp(8),dp(15),dp(8));b.setTextColor(primary?INK:GREEN);
        b.setBackground(new RippleDrawable(ColorStateList.valueOf(0x22306b53),background(primary?LIME:0xffe9eee7,16),null));b.setStateListAnimator(null);b.setOnClickListener(click);return b;}
    void buildUi(){
        ScrollView scroll=new ScrollView(this);scroll.setBackgroundColor(BG);scroll.setFillViewport(true);scroll.setClipToPadding(false);
        scroll.setOnApplyWindowInsetsListener((v,insets)->{v.setPadding(dp(22),insets.getSystemWindowInsetTop()+dp(12),dp(22),insets.getSystemWindowInsetBottom()+dp(22));return insets;});
        LinearLayout page=column();scroll.addView(page,new ScrollView.LayoutParams(-1,-2));
        LinearLayout header=row();LinearLayout titles=column();TextView brand=text("DISC",30,INK);brand.setTypeface(Typeface.create("sans-serif-black",0));brand.setLetterSpacing(.03f);titles.addView(brand);gap(titles,5);titles.addView(text("无线音频",13,MUTED));header.addView(titles,new LinearLayout.LayoutParams(0,-2,1));
        Icon settings=new Icon(this,2,INK);settings.setBackground(new RippleDrawable(ColorStateList.valueOf(0x22306b53),background(0xffe7ebe3,24),null));settings.setContentDescription("设置与诊断");settings.setOnClickListener(v->showDiagnostics());header.addView(settings,new LinearLayout.LayoutParams(dp(46),dp(46)));page.addView(header);gap(page,26);
        LinearLayout hero=column();hero.setPadding(dp(22),dp(22),dp(22),dp(22));hero.setBackground(background(INK,26));
        LinearLayout top=row();View space=new View(this);top.addView(space,new LinearLayout.LayoutParams(0,1,1));badge=text("未连接",11,LIME);badge.setPadding(dp(10),dp(6),dp(10),dp(6));badge.setBackground(background(0xff2a4036,12));top.addView(badge);hero.addView(top);gap(hero,20);
        TextView headline=text("手机声音，\n直达 DISC。",28,0xfff3f6ed);bold(headline);headline.setLineSpacing(dp(3),1);hero.addView(headline);gap(hero,10);
        hero.addView(text("无需路由器，连接后传输系统音频",12,0xffb5c8bd));
        LinkArt art=new LinkArt(this);hero.addView(art,new LinearLayout.LayoutParams(-1,dp(72)));
        connectionTitle=text("连接你的播放器",18,0xfff3f6ed);bold(connectionTitle);hero.addView(connectionTitle);gap(hero,7);
        connectionHint=text("在 DISC 上进入「2.4g Direct」",12,0xffb5c8bd);connectionHint.setLineSpacing(dp(3),1);hero.addView(connectionHint);gap(hero,18);
        connectButton=button("连接播放器",true,v->{if(service!=null&&service.isConnected())confirmDisconnect();else if(service!=null&&service.isConnecting())service.disconnect();else if(service!=null&&service.hasSavedPeer())service.connectSavedPeer();else showDevices();});hero.addView(connectButton,new LinearLayout.LayoutParams(-1,dp(50)));page.addView(hero);
        Button other=button("查找其他播放器",false,v->showDevices());add(page,other,10);gap(page,18);
        LinearLayout audio=column();audio.setPadding(dp(20),dp(20),dp(20),dp(20));audio.setBackground(background(Color.WHITE,23));
        LinearLayout audioRow=row();LinearLayout labels=column();TextView title=text("系统音频",18,INK);bold(title);labels.addView(title);gap(labels,7);labels.addView(text("音乐 · 视频 · 游戏",12,MUTED));audioRow.addView(labels,new LinearLayout.LayoutParams(0,-2,1));
        audioSwitch=new Switch(this);audioSwitch.setShowText(false);audioSwitch.setContentDescription("传输系统音频");audioSwitch.setThumbTintList(new ColorStateList(new int[][]{new int[]{android.R.attr.state_checked},new int[]{}},new int[]{GREEN,0xff919e95}));audioSwitch.setTrackTintList(new ColorStateList(new int[][]{new int[]{android.R.attr.state_checked},new int[]{}},new int[]{0xffbdd8bc,0xffdce2da}));
        audioSwitch.setOnCheckedChangeListener((b,on)->{if(updating||service==null)return;if(on){requestNotification();service.startSystemAudio();}else service.stopSystemAudio();});audioRow.addView(audioSwitch);audio.addView(audioRow);gap(audio,21);
        View line=new View(this);line.setBackgroundColor(0xffedf0e9);audio.addView(line,new LinearLayout.LayoutParams(-1,dp(1)));gap(audio,16);
        LinearLayout format=row();formatText=text("48 kHz  /  16 bit  /  立体声",13,INK);bold(formatText);format.addView(formatText,new LinearLayout.LayoutParams(0,-2,1));TextView pcm=text("PCM",10,GREEN);bold(pcm);pcm.setPadding(dp(8),dp(5),dp(8),dp(5));pcm.setBackground(background(0xffedf3e7,7));format.addView(pcm);audio.addView(format);gap(audio,12);
        transferHint=text("连接后，手机媒体声音自动切换至 DISC",12,MUTED);transferHint.setLineSpacing(dp(3),1);audio.addView(transferHint);page.addView(audio);
        gap(page,20);TextView foot=text("连上即接管，在常用 App 中正常播放。\n断开后，声音恢复到手机。",12,MUTED);foot.setLineSpacing(dp(5),1);foot.setGravity(Gravity.CENTER);page.addView(foot);gap(page,18);
        sourceNote=text("按实际音轨格式传输，未升采样冒充高规格",10,0xff8a958c);sourceNote.setGravity(Gravity.CENTER);sourceNote.setLineSpacing(dp(3),1);page.addView(sourceNote);setContentView(scroll);refresh();
    }
    void refresh(){
        if(connectionTitle==null)return;boolean ready=service!=null&&service.isReadyForPlayback(),connected=service!=null&&service.isConnected();boolean working=service!=null&&(service.isConnecting()||service.isShuttingDown());
        badge.setText(ready?"已连接":connected?"准备中":working?"连接中":"未连接");
        connectionTitle.setText(connected?service.getConnectedName():working?"正在连接播放器":"连接你的播放器");
        connectionHint.setText(ready?"点对点连接已建立，系统声音自动切换":connected?"正在准备音频通道…":working?"正在等待播放器加入，已记住的设备自动确认":"在 DISC 上进入「2.4g Direct」");
        connectButton.setText(connected?"断开连接":working?"取消连接":"连接播放器");connectButton.setEnabled(service!=null&&!service.isDisconnecting());
        updating=true;audioSwitch.setChecked(service!=null&&service.isSystemStreaming());audioSwitch.setEnabled(ready&&!service.isPlaybackBusy()&&!service.isShuttingDown());audioSwitch.setAlpha(audioSwitch.isEnabled()?1f:.4f);updating=false;
        transferHint.setText(service==null?"正在准备连接服务…":service.getTransferMessage());
        if(service!=null){formatText.setText(service.getRoot().getSourceCaption());sourceNote.setText(service.getRoot().getSourceNote());}
        if(devicesDialog!=null&&devicesDialog.isShowing())updateDevices();
        if(diagnostics!=null&&diagnostics.isShowing()&&diagnosticStatus!=null)diagnosticStatus.setText(diagnosticText());
    }
    void showDevices(){
        if(service==null)return;
        if(!service.hasP2pPermission()){requestPermissions(new String[]{Build.VERSION.SDK_INT>=33?Manifest.permission.NEARBY_WIFI_DEVICES:Manifest.permission.ACCESS_FINE_LOCATION},40);return;}
        if(devicesDialog!=null&&devicesDialog.isShowing())return;
        LinearLayout body=column();body.setPadding(dp(24),dp(8),dp(24),dp(12));TextView guide=text("让 DISC 停留在「2.4g Direct」，然后选择播放器。",14,MUTED);guide.setLineSpacing(dp(4),1);body.addView(guide);gap(body,14);
        deviceEmpty=text("正在查找附近的播放器…",14,MUTED);body.addView(deviceEmpty);deviceList=column();body.addView(deviceList);deviceSignature="";
        devicesDialog=new AlertDialog.Builder(this).setTitle("连接播放器").setView(body).setNegativeButton("取消",null).setNeutralButton("重新查找",null).create();
        devicesDialog.setOnShowListener(d->{devicesDialog.getButton(-3).setOnClickListener(v->{service.discoverPeers();service.requestPeers();});updateDevices();});devicesDialog.show();service.discoverPeers();service.requestPeers();
    }
    void updateDevices(){
        if(service==null||deviceList==null)return;List<WifiP2pDevice> peers=service.getPeers();StringBuilder signature=new StringBuilder();for(WifiP2pDevice p:peers)signature.append(p.deviceAddress).append(p.deviceName).append(p.status);
        if(signature.toString().equals(deviceSignature))return;deviceSignature=signature.toString();deviceList.removeAllViews();deviceEmpty.setVisibility(peers.isEmpty()?View.VISIBLE:View.GONE);
        for(WifiP2pDevice p:peers){String name=p.deviceName==null||p.deviceName.isEmpty()?"DISC 播放器":p.deviceName;Button item=button(name+"  ·  "+DirectService.deviceStatus(p.status),false,v->{service.connect(p);devicesDialog.dismiss();});add(deviceList,item,8);}
    }
    void confirmDisconnect(){new AlertDialog.Builder(this).setTitle("断开播放器？").setMessage("系统声音将恢复到手机。").setNegativeButton("取消",null).setPositiveButton("断开",(d,w)->service.disconnect()).show();}
    void requestNotification(){if(Build.VERSION.SDK_INT>=33&&checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)!=PackageManager.PERMISSION_GRANTED)requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS},42);}
    public void onRequestPermissionsResult(int c,String[] p,int[] g){super.onRequestPermissionsResult(c,p,g);if(c==40&&service!=null){service.onPermissionsChanged();if(service.hasP2pPermission())showDevices();else new AlertDialog.Builder(this).setMessage("连接播放器需要附近设备权限，请在系统设置中允许。").setPositiveButton("知道了",null).show();}}
    String diagnosticText(){if(service==null)return "服务尚未连接";return "连接状态\n"+service.getP2pStatus()+"\n\n音频模块\n"+service.getRoot().getStatus()+"\n\n最近操作\n"+service.getLastHttpResult();}
    void showDiagnostics(){
        LinearLayout box=column();box.setPadding(dp(22),dp(8),dp(22),dp(16));TextView intro=text("DISC 直连 0.6.1\n优先在混音、重采样前读取媒体音轨。\n采样率和位深取决于播放 App 实际提交的格式。",13,MUTED);intro.setLineSpacing(dp(4),1);box.addView(intro);gap(box,18);
        diagnosticStatus=text(diagnosticText(),12,INK);diagnosticStatus.setTextIsSelectable(true);box.addView(diagnosticStatus);
        add(box,button("检查 Root 与音频模块",false,v->{if(service!=null)service.checkRootStatus();}),16);
        add(box,button("查看详细日志",false,v->{if(service!=null)new AlertDialog.Builder(this).setTitle("连接日志").setMessage(service.getLogsText()).setPositiveButton("关闭",null).setNeutralButton("复制",(d,w)->{((ClipboardManager)getSystemService(CLIPBOARD_SERVICE)).setPrimaryClip(ClipData.newPlainText("DISC 连接日志",service.getLogsText()));}).show();}),8);
        add(box,button("关闭直连服务",false,v->{if(service!=null){service.shutdown();diagnostics.dismiss();finish();}}),8);
        ScrollView scroll=new ScrollView(this);scroll.addView(box);diagnostics=new AlertDialog.Builder(this).setTitle("设置与诊断").setView(scroll).setPositiveButton("完成",null).create();diagnostics.show();
    }
    static final class Icon extends View {
        final Paint p=new Paint(3);final int color;Icon(Context c,int kind,int color){super(c);this.color=color;}
        protected void onDraw(Canvas c){float x=getWidth()/2f,y=getHeight()/2f,s=getWidth()/46f;p.setColor(color);p.setStyle(Paint.Style.STROKE);p.setStrokeWidth(1.7f*s);
            c.drawCircle(x,y,9*s,p);c.drawCircle(x,y,3*s,p);for(int i=0;i<8;i++){double a=i*Math.PI/4;c.drawLine(x+(float)Math.cos(a)*10*s,y+(float)Math.sin(a)*10*s,x+(float)Math.cos(a)*13*s,y+(float)Math.sin(a)*13*s,p);}}
    }
    static final class LinkArt extends View {
        final Paint p=new Paint(3);LinkArt(Context c){super(c);setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO);}
        protected void onDraw(Canvas canvas){float density=getResources().getDisplayMetrics().density;canvas.save();canvas.scale(density,density);float w=getWidth()/density,y=getHeight()/density/2;
            p.setStyle(Paint.Style.STROKE);p.setStrokeWidth(1.5f);p.setColor(0xff8aa995);canvas.drawRoundRect(12,y-21,36,y+21,5,5,p);canvas.drawLine(20,y+15,28,y+15,p);
            p.setColor(0xffc4e5a0);canvas.drawCircle(w-28,y,26,p);canvas.drawCircle(w-28,y,11,p);p.setStyle(Paint.Style.FILL);canvas.drawCircle(w-28,y,3,p);
            p.setColor(0xff6b9178);for(float x=52;x<w-64;x+=8)canvas.drawCircle(x,y,1.3f,p);
            p.setColor(0xffc4e5a0);Path arrow=new Path();arrow.moveTo(w-68,y-4);arrow.lineTo(w-63,y);arrow.lineTo(w-68,y+4);p.setStyle(Paint.Style.STROKE);canvas.drawPath(arrow,p);canvas.restore();}
    }
}
