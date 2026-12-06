package com.disc.direct;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.Charset;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.RejectedExecutionException;

/** Serialized, asynchronous access to the disc-direct Magisk module. */
public final class RootController {
    private static final String CTL = "/data/adb/modules/disc-direct/ctl.sh";
    private static final int OUTPUT_LIMIT = 32768;

    public interface Listener {
        void onRootStateChanged();
    }

    /** Original module audio interface, retained unchanged. */
    public interface Completion {
        void onComplete(boolean success, String message);
    }

    /** Raw asynchronous result for P2P parsers and other trusted internal commands. */
    public static final class CommandResult {
        public final boolean success;
        public final int exitCode;
        public final String output;
        public final String failure;
        public final String message;

        CommandResult(boolean success, int exitCode, String output, String failure) {
            this.success = success;
            this.exitCode = exitCode;
            this.output = output == null ? "" : output;
            this.failure = failure;
            this.message = describeResult(this);
        }
    }

    public interface CommandCompletion {
        void onComplete(CommandResult result);
    }

    private final Context context;
    private final Handler main = new Handler(Looper.getMainLooper());
    private final ExecutorService executor = Executors.newSingleThreadExecutor();
    private final Listener listener;
    private volatile String status = "尚未检测 Root/模块";
    private volatile String phoneIp;
    private volatile String discIp;
    private volatile boolean moduleStarted;

    public RootController(Context context, Listener listener) {
        this.context = context.getApplicationContext();
        this.listener = listener;
    }

    public String getStatus() {
        return status;
    }

    private volatile String sourceCaption="48 kHz / 16 bit / 立体声";
    private volatile boolean trackTap;
    private volatile int sourceRate=48000,streamKbps,transportBits=32;
    public int getSourceRate(){return sourceRate;}
    public int getStreamKbps(){return streamKbps;}
    public int getTransportBits(){return transportBits;}
    public String getSourceCaption(){return sourceCaption;}
    public String getSourceNote(){return trackTap?"音轨直取 · 混音与重采样前":"系统回环 · 兼容模式";}
    public void updateSourceInfo(String value){
        if(value==null)return;
        if(value.contains("source=tap"))trackTap=true;
        else if(value.contains("source=system"))trackTap=false;
        String rate=null,format=null,bits=null,floating=null;
        for(String line:value.split("\\r?\\n")){
            if(line.startsWith("rate="))rate=line.substring(5).trim();
            if(line.startsWith("bitrate_kbps="))try{streamKbps=Integer.parseInt(line.substring(13).trim());}catch(Exception ignored){}
            if(line.startsWith("source_format="))format=line.substring(14).trim();
            if(line.startsWith("bits="))bits=line.substring(5).trim();
            if(line.startsWith("float="))floating=line.substring(6).trim();
        }
        try {if(rate!=null){int hz=Integer.parseInt(rate),depth=bits==null?16:Integer.parseInt(bits);sourceRate=hz;transportBits=depth;
            if(format!=null){int f=Integer.parseInt(format);depth=f==1?16:f==2?8:f==4||f==6?24:32;}
            sourceCaption=(hz%1000==0?Integer.toString(hz/1000):String.format(java.util.Locale.US,"%.1f",hz/1000.0))+" kHz / "+depth+("1".equals(floating)?"位浮点":" bit")+" / 立体声";
        }}catch(NumberFormatException ignored){}
    }

    public boolean isModuleStarted() {
        return moduleStarted;
    }

    public void setEndpoints(String phoneIp, String discIp) {
        this.phoneIp = phoneIp;
        this.discIp = discIp;
        notifyListener();
    }

    public void clearEndpoints() {
        phoneIp = null;
        discIp = null;
        moduleStarted = false;
        notifyListener();
    }

    /** Always starts with the current fixed input file and current validated endpoints. */
    public void start(final Completion completion) {
        final String phone = phoneIp;
        final String disc = discIp;
        if (!isValidIPv4(phone) || !isValidIPv4(disc)) {
            failStart("Root 启动被拒绝：phoneIp/discIp 不是有效 IPv4", completion);
            return;
        }
        final File input;
        try {
            input = WavStore.getInputFile(context);
            String expected = input.getCanonicalPath();
            String actual = new File(input.getPath()).getCanonicalPath();
            if (!expected.equals(actual) || !input.isFile()) {
                throw new IOException("固定试听文件不存在或路径校验失败");
            }
        } catch (IOException error) {
            failStart("Root 启动被拒绝：" + error.getMessage(), completion);
            return;
        }

        // No Uri, display name, device name, or other external string is concatenated here.
        final String command = CTL + " start " + phone + " " + disc + " " + shellQuote(input.getPath());
        status = "正在执行 ctl start…";
        moduleStarted = false;
        notifyListener();
        submit(command, new Completion() {
            @Override
            public void onComplete(boolean success, String message) {
                moduleStarted = success;
                status = success
                        ? "ctl start 返回成功（等待 HTTP 播放结果）\n" + message
                        : "Root 模块启动失败\n" + message;
                notifyListener();
                if (completion != null) completion.onComplete(success, message);
            }
        });
    }

    public void startSystem(final Completion completion) {
        if (!isValidIPv4(phoneIp) || !isValidIPv4(discIp)) {
            failStart("播放器尚未连接", completion);return;
        }
        status="正在开启系统音频…";notifyListener();
        submit(CTL + " system " + phoneIp + " " + discIp, new Completion() {
            public void onComplete(boolean ok,String message) {
                moduleStarted=ok;updateSourceInfo(message);status=ok?"系统音频服务已开启":("开启失败\n"+message);
                notifyListener();if(completion!=null)completion.onComplete(ok,message);
            }
        });
    }

    public void status() {
        status = "正在执行 ctl status…";
        notifyListener();
        submit(CTL + " status", new Completion() {
            @Override
            public void onComplete(boolean success, String message) {
                updateSourceInfo(message);
                status = (success ? "ctl status 返回成功\n" : "Root/模块状态查询失败\n") + message;
                notifyListener();
            }
        });
    }

    public void stop(final Completion completion) {
        status = "正在执行 ctl stop…";
        notifyListener();
        submit(CTL + " stop", new Completion() {
            @Override
            public void onComplete(boolean success, String message) {
                if (success) moduleStarted = false;
                status = (success ? "ctl stop 返回成功\n" : "ctl stop 失败（模块状态未知）\n") + message;
                notifyListener();
                if (completion != null) completion.onComplete(success, message);
            }
        });
    }

    public void p2pCreateGroup(String mac, String passphrase, CommandCompletion completion) {
        String normalized = normalizeMac(mac);
        if (normalized == null) { postResult(new CommandResult(false, -1, "", "已保存设备地址无效"), completion); return; }
        if (passphrase == null || !passphrase.matches("[0-9a-f]{24}")) {
            postResult(new CommandResult(false, -1, "", "直连凭据无效"), completion);return;
        }
        String watch = CTL + " p2p-pair-watch " + normalized;
        execute("cmd wifip2p init && if cmd wifip2p get-group-info | grep -q DIRECT-DISC-AUDIO; then "
                + watch + " && echo group=existing; "
                + "elif cmd wifip2p get-connection-info | grep -q 'groupFormed: true'; then echo other_group_active; exit 1; "
                + "else " + watch + " && cmd wifip2p create-group-with-config DIRECT-DISC-AUDIO "
                + passphrase + " 2412 false; fi", completion);
    }

    public void p2pDiscover(CommandCompletion completion) {
        execute(CTL + " p2p-discover", completion);
    }

    public void p2pPeers(CommandCompletion completion) {
        execute(CTL + " p2p-peers", completion);
    }

    public void p2pConnect(String mac, CommandCompletion completion) {
        String normalized = normalizeMac(mac);
        if (normalized == null) {
            postResult(new CommandResult(false, -1, "", "拒绝 p2p-connect：MAC 格式无效"), completion);
            return;
        }
        execute(CTL + " p2p-connect " + normalized, completion);
    }

    public void p2pRemoveGroup(CommandCompletion completion) {
        execute(CTL + " p2p-remove-group", completion);
    }

    public void p2pAccept(CommandCompletion completion) {
        execute(CTL + " p2p-accept", completion);
    }

    public void p2pListen(CommandCompletion completion) {
        execute(CTL + " p2p-listen", completion);
    }

    public void p2pCancel(CommandCompletion completion) {
        execute(CTL + " p2p-cancel", completion);
    }

    public void p2pSync(CommandCompletion completion) {
        execute(CTL + " p2p-sync", completion);
    }

    /**
     * Generic trusted-command entry with raw output. Callers must only pass module-generated fixed
     * commands; external Uri/device strings are never accepted by this application.
     */
    public void execute(final String command, final CommandCompletion completion) {
        try {
            executor.execute(new Runnable() {
                @Override
                public void run() {
                    final CommandResult result = runProcess(command);
                    main.post(new Runnable() {
                        @Override
                        public void run() {
                            if (completion != null) completion.onComplete(result);
                        }
                    });
                }
            });
        } catch (RejectedExecutionException error) {
            postResult(new CommandResult(false, -1, "", "Root 执行器已关闭"), completion);
        }
    }

    /** Allows an already queued best-effort ctl stop to finish. */
    public void close() {
        executor.shutdown();
    }

    private void submit(String command, final Completion completion) {
        execute(command, new CommandCompletion() {
            @Override
            public void onComplete(CommandResult result) {
                if (completion != null) completion.onComplete(result.success, result.message);
            }
        });
    }

    private void postResult(final CommandResult result, final CommandCompletion completion) {
        main.post(new Runnable() {
            @Override
            public void run() {
                if (completion != null) completion.onComplete(result);
            }
        });
    }

    private void failStart(String message, Completion completion) {
        moduleStarted = false;
        status = message;
        notifyListener();
        if (completion != null) completion.onComplete(false, message);
    }

    private static CommandResult runProcess(String command) {
        Process process = null;
        try {
            process = new ProcessBuilder("su", "-c", command).redirectErrorStream(true).start();
            String output = readAndDrain(process.getInputStream());
            int exit = process.waitFor();
            return new CommandResult(exit == 0, exit, output, null);
        } catch (IOException error) {
            return new CommandResult(false, -1, "", "无法执行 su：" + error.getMessage());
        } catch (InterruptedException error) {
            Thread.currentThread().interrupt();
            return new CommandResult(false, -1, "", "Root 命令被中断");
        } finally {
            if (process != null) process.destroy();
        }
    }

    private static String readAndDrain(InputStream input) throws IOException {
        ByteArrayOutputStream captured = new ByteArrayOutputStream();
        byte[] buffer = new byte[4096];
        int count;
        int stored = 0;
        boolean truncated = false;
        while ((count = input.read(buffer)) != -1) {
            if (stored < OUTPUT_LIMIT) {
                int amount = Math.min(count, OUTPUT_LIMIT - stored);
                captured.write(buffer, 0, amount);
                stored += amount;
            } else {
                truncated = true;
            }
        }
        String text = new String(captured.toByteArray(), Charset.forName("UTF-8")).trim();
        return truncated ? text + "\n…（输出已截断）" : text;
    }

    private static String describeResult(CommandResult result) {
        StringBuilder text = new StringBuilder();
        if (result.failure != null) {
            text.append(result.failure);
            if (result.failure.startsWith("无法执行 su")) text.append("\n设备可能未 Root，或 su 不可用。");
        } else {
            text.append("退出码：").append(result.exitCode);
            if (result.output.length() > 0) text.append('\n').append(result.output);
            if (!result.success && result.output.toLowerCase(Locale.US).contains("not found")) {
                text.append("\n请确认已安装 /data/adb/modules/disc-direct/ 且 ctl.sh 可执行。");
            }
        }
        return text.toString();
    }

    /** Numeric-only validation: no DNS lookup and no shell metacharacters. */
    public static boolean isValidIPv4(String value) {
        if (value == null || value.length() < 7 || value.length() > 15) return false;
        String[] parts = value.split("\\.", -1);
        if (parts.length != 4) return false;
        for (String part : parts) {
            if (part.length() < 1 || part.length() > 3) return false;
            int number = 0;
            for (int i = 0; i < part.length(); i++) {
                char c = part.charAt(i);
                if (c < '0' || c > '9') return false;
                number = number * 10 + (c - '0');
            }
            if (number > 255) return false;
        }
        return !"0.0.0.0".equals(value) && !"255.255.255.255".equals(value);
    }

    /** Returns canonical uppercase colon-separated MAC, or null for any unsafe/invalid input. */
    public static String normalizeMac(String value) {
        if (value == null || value.length() != 17) return null;
        char separator = value.charAt(2);
        if (separator != ':' && separator != '-') return null;
        StringBuilder normalized = new StringBuilder(17);
        for (int i = 0; i < 17; i++) {
            char c = value.charAt(i);
            if (i % 3 == 2) {
                if (c != separator) return null;
                normalized.append(':');
            } else {
                if ((c < '0' || c > '9') && (c < 'a' || c > 'f') && (c < 'A' || c > 'F')) return null;
                normalized.append(Character.toUpperCase(c));
            }
        }
        String result = normalized.toString();
        return "00:00:00:00:00:00".equals(result) || "FF:FF:FF:FF:FF:FF".equals(result) ? null : result;
    }

    private static String shellQuote(String fixedPath) {
        return "'" + fixedPath.replace("'", "'\\''") + "'";
    }

    private void notifyListener() {
        if (listener == null) return;
        if (Looper.myLooper() == Looper.getMainLooper()) {
            listener.onRootStateChanged();
        } else {
            main.post(new Runnable() {
                @Override
                public void run() {
                    listener.onRootStateChanged();
                }
            });
        }
    }
}
