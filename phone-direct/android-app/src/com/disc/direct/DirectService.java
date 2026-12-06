package com.disc.direct;

import android.Manifest;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.graphics.Color;
import android.net.NetworkInfo;
import android.net.wifi.WpsInfo;
import android.net.wifi.p2p.WifiP2pConfig;
import android.net.wifi.p2p.WifiP2pDevice;
import android.net.wifi.p2p.WifiP2pDeviceList;
import android.net.wifi.p2p.WifiP2pInfo;
import android.net.wifi.p2p.WifiP2pManager;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.service.quicksettings.TileService;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.Inet4Address;
import java.net.InetAddress;
import java.net.NetworkInterface;
import java.net.SocketException;
import java.net.URL;
import java.nio.charset.Charset;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Collections;
import java.util.Date;
import java.util.Enumeration;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.CopyOnWriteArrayList;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Owns the Wi-Fi Direct channel, module lifecycle, and fixed-port audio HTTP client. */
public final class DirectService extends Service {
    public static final String ACTION_TOGGLE = "com.disc.direct.action.TOGGLE";
    public static final String ACTION_SHUTDOWN = "com.disc.direct.action.SHUTDOWN";
    public static final String EXTRA_OPEN_PAIRING = "com.disc.direct.extra.OPEN_PAIRING";

    private static final String PREFS = "direct-state";
    private static final String PREF_PEER_ADDRESS = "peer-address";
    private static final String PREF_PEER_NAME = "peer-name";
    private static final String PREF_RECONNECT = "reconnect-saved-peer";
    private static final String NOTIFICATION_CHANNEL = "direct-service";
    private static final int NOTIFICATION_ID = 39484;
    private static final int MAX_LOG_LINES = 160;
    private static final long ROOT_SYNC_INTERVAL_MS = 2500;
    private static final long REMOVE_GROUP_TIMEOUT_MS = 2200;

    public interface StateListener {
        void onStateChanged();
    }

    public final class LocalBinder extends android.os.Binder {
        public DirectService getService() {
            return DirectService.this;
        }
    }

    private interface HttpCompletion {
        void onComplete(boolean success, String result);
    }

    private static final class HttpResult {
        final boolean success;
        final String text;

        HttpResult(boolean success, String text) {
            this.success = success;
            this.text = text;
        }
    }

    private static volatile DirectService instance;
    private final IBinder binder = new LocalBinder();
    private final CopyOnWriteArrayList<StateListener> listeners = new CopyOnWriteArrayList<>();
    private final ExecutorService httpExecutor = Executors.newSingleThreadExecutor();
    private final ArrayList<String> logs = new ArrayList<>();
    private final Handler main = new Handler(Looper.getMainLooper());

    private WifiP2pManager p2pManager;
    private WifiP2pManager.Channel channel;
    private BroadcastReceiver p2pReceiver;
    private boolean receiverRegistered;
    private boolean channelLost;
    private boolean p2pEnabled = true;
    private boolean p2pStateKnown;
    private boolean connecting;
    private boolean disconnecting;
    private boolean connected;
    private boolean p2pNetworkConnected;
    private boolean peersFreshForConnection;
    private boolean shuttingDown;
    private boolean shutdownFinished;
    private boolean playbackBusy;
    private boolean systemStreaming;
    private boolean autoRouteWanted=true;
    private boolean autoRouteFailed;
    private int routeAttempts;
    private String transferMessage="连接后，手机媒体声音自动切换至 DISC";
    private int playbackGeneration;
    private int addressGeneration;
    private WifiP2pInfo connectionInfo;
    private WifiP2pDevice thisDevice;
    private List<WifiP2pDevice> peers = new ArrayList<>();
    private String phoneIp;
    private String discIp;
    private String lastHttpResult = "尚未发送 HTTP 请求";
    private SharedPreferences preferences;
    private RootController root;
    private NotificationManager notificationManager;
    private boolean connectionInfoFromRoot;
    private boolean rootSyncInFlight;
    private boolean rootSyncPending;
    private boolean rootPeersInFlight;
    private boolean rootDiscoveryInFlight;
    private boolean rootRemoveInFlight;
    private boolean rootDisconnectApplied;
    private boolean destroyed;
    private int removeGroupGeneration;
    private int savedAttemptGeneration;
    private boolean p2pSnapshotReady;
    private boolean reconnectScheduled;
    private long reconnectDelayMs = 4000L;
    private final Runnable reconnectSavedPeer = () -> {
        reconnectScheduled = false;
        connectSavedPeer(false);
    };
    private String lastRootSyncError = "";
    private String lastRootConnectedSignature = "";

    private final Runnable rootSyncPoller = new Runnable() {
        @Override
        public void run() {
            if (destroyed) return;
            if (!shuttingDown && hasP2pPermission()
                    && (connectionInfo == null || connectionInfoFromRoot
                    || !p2pNetworkConnected || !isConnected() || !isReadyForPlayback())) {
                requestRootSync(false);
            }
            main.postDelayed(this, listeners.isEmpty() && !connecting ? 10000 : ROOT_SYNC_INTERVAL_MS);
        }
    };

    public static DirectService getInstance() {
        return instance;
    }

    static boolean shouldReconnect(Context context) {
        SharedPreferences saved = context.getSharedPreferences(PREFS, MODE_PRIVATE);
        return saved.getBoolean(PREF_RECONNECT, true)
                && RootController.normalizeMac(saved.getString(PREF_PEER_ADDRESS, "")) != null;
    }

    private void setReconnectEnabled(boolean enabled) {
        preferences.edit().putBoolean(PREF_RECONNECT, enabled).apply();
        cancelReconnect();
        reconnectDelayMs = 4000L;
    }

    private void cancelReconnect() {
        main.removeCallbacks(reconnectSavedPeer);
        reconnectScheduled = false;
    }

    private void scheduleReconnect() {
        if (destroyed || shuttingDown || !p2pSnapshotReady || !shouldReconnect(this)
                || !hasP2pPermission() || !isP2pUsable() || isConnected() || connecting || disconnecting
                || reconnectScheduled) return;
        reconnectScheduled = true;
        main.postDelayed(reconnectSavedPeer, reconnectDelayMs);
    }

    @Override
    public void onCreate() {
        super.onCreate();
        instance = this;
        preferences = getSharedPreferences(PREFS, MODE_PRIVATE);
        autoRouteWanted = shouldReconnect(this);
        notificationManager = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
        createNotificationChannel();
        startForegroundSafely();
        // The session-owned root media helper provides metadata and controls,
        // independently of this app's foreground-service lifetime.
        root = new RootController(this, new RootController.Listener() {
            @Override
            public void onRootStateChanged() {
                notifyChanged();
            }
        });

        p2pManager = (WifiP2pManager) getSystemService(WIFI_P2P_SERVICE);
        if (p2pManager == null) {
            p2pEnabled = false;
            p2pStateKnown = true;
            log("系统不支持 Wi-Fi Direct（WifiP2pManager 不可用）");
        } else {
            channel = p2pManager.initialize(this, getMainLooper(), new WifiP2pManager.ChannelListener() {
                @Override
                public void onChannelDisconnected() {
                    channelLost = true;
                    connected = false;
                    p2pNetworkConnected = false;
                    peersFreshForConnection = false;
                    connecting = false;
                    log("WifiP2pManager.Channel 已断开，请停止并重新打开服务");
                    notifyChanged();
                }
            });
            registerP2pReceiver();
            log("DirectService 已启动，持有 Wi-Fi Direct Channel");
        }
        log("已启用 Root p2p-sync 兼容轮询；官方状态完整时自动暂停");
        main.postDelayed(rootSyncPoller, 300);
        notifyChanged();
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        startForegroundSafely();
        String action = intent == null ? null : intent.getAction();
        if (ACTION_TOGGLE.equals(action)) {
            handleToggle();
        } else if (ACTION_SHUTDOWN.equals(action)) {
            shutdown();
        }
        return START_STICKY;
    }

    @Override
    public IBinder onBind(Intent intent) {
        return binder;
    }

    @Override
    public void onDestroy() {
        destroyed = true;
        main.removeCallbacks(rootSyncPoller);
        cancelReconnect();
        removeGroupGeneration++;
        playbackGeneration++;
        addressGeneration++;
        if (root != null && !shuttingDown) {
            // Best effort for system-initiated service teardown; explicit close waits for ctl stop.
            root.stop(null);
        }
        if (receiverRegistered) {
            try {
                unregisterReceiver(p2pReceiver);
            } catch (IllegalArgumentException ignored) {
            }
            receiverRegistered = false;
        }
        channel = null;
        connected = false;
        if (root != null) root.clearEndpoints();
        instance = null;
        httpExecutor.shutdownNow();
        if (root != null) root.close();
        updateTile();
        super.onDestroy();
    }

    public void addListener(StateListener listener) {
        if (listener != null) listeners.addIfAbsent(listener);
    }

    public void removeListener(StateListener listener) {
        listeners.remove(listener);
    }

    public RootController getRoot() {
        return root;
    }

    private boolean hasGroupFormedNetwork() {
        return connected && p2pNetworkConnected && connectionInfo != null && connectionInfo.groupFormed;
    }

    private boolean hasConnectedPeerEvidence() {
        if (!peersFreshForConnection) return false;
        String saved = RootController.normalizeMac(preferences.getString(PREF_PEER_ADDRESS, ""));
        if (saved == null) return false;
        for (WifiP2pDevice peer : peers) {
            if (peer.status == WifiP2pDevice.CONNECTED && saved.equalsIgnoreCase(peer.deviceAddress)) return true;
        }
        return false;
    }

    /** A formed GO group with no client is not considered a playable DISC connection. */
    public boolean isConnected() {
        return hasGroupFormedNetwork() && hasConnectedPeerEvidence();
    }

    public boolean isReadyForPlayback() {
        return isConnected() && RootController.isValidIPv4(phoneIp) && RootController.isValidIPv4(discIp);
    }

    public boolean isPlaybackBusy() {
        return playbackBusy;
    }

    public boolean isShuttingDown() {
        return shuttingDown;
    }

    public boolean isP2pUsable() {
        return p2pManager != null && channel != null && !channelLost && p2pEnabled;
    }

    public String getPhoneIp() {
        return phoneIp;
    }

    public String getDiscIp() {
        return discIp;
    }

    public String getLastHttpResult() {
        return lastHttpResult;
    }

    public List<WifiP2pDevice> getPeers() {
        return new ArrayList<>(peers);
    }

    public String getP2pStatus() {
        if (p2pManager == null) return "不可用：系统无 Wi-Fi Direct 服务";
        if (channelLost) return "不可用：P2P Channel 已断开";
        if (!p2pEnabled) return "不可用：Wi-Fi Direct/WLAN 已关闭";
        if (shuttingDown) return "正在停止模块并关闭服务…";
        if (disconnecting) return "已提交 removeGroup，等待系统断开…";
        if (hasGroupFormedNetwork()) {
            String role = connectionInfo.isGroupOwner ? "手机 GO" : "手机 GC";
            if (!hasConnectedPeerEvidence()) {
                return "P2P 组已形成（" + role + "），但本次 peers 尚无 CONNECTED 对端"
                        + "\n可能是 GO 空组；未视为 DISC 已连接，播放保持禁用";
            }
            String addresses = isReadyForPlayback()
                    ? "phoneIp=" + phoneIp + "，discIp=" + discIp
                    : "等待本机 p2p IPv4…";
            return "已连接（" + role + "，已确认 CONNECTED peer）\n" + addresses;
        }
        if (connecting) return "连接请求已提交；等待系统授权、配对和 CONNECTION_CHANGED";
        if (!p2pStateKnown) return "未连接；正在读取 Wi-Fi Direct 状态";
        return "未连接";
    }

    public String getThisDeviceStatus() {
        if (thisDevice == null) return "本机 P2P 设备：等待 THIS_DEVICE_CHANGED";
        String name = thisDevice.deviceName == null || thisDevice.deviceName.length() == 0
                ? "未命名设备" : thisDevice.deviceName;
        return "本机：" + name + "\nMAC：" + safeAddress(thisDevice.deviceAddress)
                + "，状态：" + deviceStatus(thisDevice.status);
    }

    public String getSavedPeerStatus() {
        String address = preferences.getString(PREF_PEER_ADDRESS, "");
        if (address.length() == 0) return "已保存 peer：无";
        String name = preferences.getString(PREF_PEER_NAME, "");
        return "已保存 peer：" + (name.length() == 0 ? "未命名设备" : name) + "（" + address + "）";
    }

    public boolean hasSavedPeer() {
        return preferences.getString(PREF_PEER_ADDRESS, "").length() > 0;
    }

    public boolean hasP2pPermission() {
        if (Build.VERSION.SDK_INT >= 33) {
            return checkSelfPermission(Manifest.permission.NEARBY_WIFI_DEVICES) == PackageManager.PERMISSION_GRANTED;
        }
        return checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION) == PackageManager.PERMISSION_GRANTED;
    }

    public String getMissingPermissionText() {
        if (hasP2pPermission()) return "";
        return Build.VERSION.SDK_INT >= 33
                ? "缺少“附近设备”权限，无法发现或连接 P2P 设备"
                : "缺少“精确位置”权限，无法发现或连接 P2P 设备";
    }

    public void onPermissionsChanged() {
        if (hasP2pPermission()) {
            log("P2P 运行时权限已授予");
            discoverPeers();
        } else {
            log(getMissingPermissionText() + "；可在系统设置中重新授权");
            notifyChanged();
        }
    }

    public void discoverPeers() {
        if (!checkP2pReady(true)) return;
        try {
            p2pManager.discoverPeers(channel, new WifiP2pManager.ActionListener() {
                @Override
                public void onSuccess() {
                    log("系统已接受 discoverPeers；扫描结果通过 PEERS_CHANGED 返回");
                }

                @Override
                public void onFailure(int reason) {
                    log("discoverPeers 请求失败：" + actionFailure(reason));
                    if (reason == WifiP2pManager.ERROR) {
                        startRootDiscovery("官方接口失败，已使用Root fallback：discoverPeers 内部错误(0)");
                    } else {
                        notifyChanged();
                    }
                }
            });
        } catch (SecurityException error) {
            startRootDiscovery("官方接口失败，已使用Root fallback：discoverPeers 权限异常 " + error.getMessage());
        }
    }

    public void requestPeers() {
        if (!checkP2pReady(true)) return;
        try {
            p2pManager.requestPeers(channel, new WifiP2pManager.PeerListListener() {
                @Override
                public void onPeersAvailable(WifiP2pDeviceList peerList) {
                    peers = new ArrayList<>(peerList.getDeviceList());
                    if (p2pNetworkConnected) peersFreshForConnection = true;
                    if (peers.isEmpty()) {
                        log("官方 requestPeers 返回 0 个设备");
                        notifyChanged();
                        requestRootPeers();
                        return;
                    }
                    log("requestPeers 返回 " + peers.size() + " 个设备"
                            + (hasGroupFormedNetwork() && !hasConnectedPeerEvidence()
                            ? "；当前没有 CONNECTED 对端，按空组/未就绪处理" : ""));
                    notifyChanged();
                }
            });
        } catch (SecurityException error) {
            log("读取设备列表被系统拒绝：" + error.getMessage());
            requestRootPeers();
        }
    }

    /** PBC + groupOwnerIntent=15; success callback means request accepted, never connected. */
    public void connect(final WifiP2pDevice device) {
        if (device == null || device.deviceAddress == null || device.deviceAddress.length() == 0) {
            log("未选择有效 P2P 设备");
            return;
        }
        if (isConnected()) {
            log("当前组仍连接，请先断开再选择其他设备");
            return;
        }
        if (!checkP2pReady(true)) return;
        final String mac = RootController.normalizeMac(device.deviceAddress);
        if (mac == null) {
            log("设备 MAC 格式无效，已拒绝官方/Root 连接");
            return;
        }
        autoRouteWanted=true;autoRouteFailed=false;routeAttempts=0;
        final WifiP2pConfig config = new WifiP2pConfig();
        config.deviceAddress = mac;
        config.wps.setup = WpsInfo.PBC;
        config.groupOwnerIntent = 15;
        connecting = true;
        disconnecting = false;
        preferences.edit()
                .putString(PREF_PEER_ADDRESS, mac)
                .putString(PREF_PEER_NAME, device.deviceName == null ? "" : device.deviceName)
                .apply();
        setReconnectEnabled(true);
        log("提交 PBC 配对/连接请求，groupOwnerIntent=15；请留意系统授权弹窗");
        notifyChanged();
        try {
            p2pManager.connect(channel, config, new WifiP2pManager.ActionListener() {
                @Override
                public void onSuccess() {
                    log("系统已接受 connect 请求（尚不代表已连接）");
                    notifyChanged();
                }

                @Override
                public void onFailure(int reason) {
                    startRootConnect(mac, "官方接口失败，已使用Root fallback：connect "
                            + actionFailure(reason));
                }
            });
        } catch (SecurityException error) {
            startRootConnect(mac, "官方接口失败，已使用Root fallback：connect 权限异常 "
                    + error.getMessage());
        }
    }

    private void startRootDiscovery(String reason) {
        log(reason);
        if (rootDiscoveryInFlight) {
            log("Root p2p-discover 已在执行，等待本次结果");
            return;
        }
        rootDiscoveryInFlight = true;
        root.p2pDiscover(new RootController.CommandCompletion() {
            @Override
            public void onComplete(RootController.CommandResult result) {
                rootDiscoveryInFlight = false;
                if (destroyed) return;
                if (!result.success) {
                    log("Root p2p-discover 失败：\n" + result.message);
                    notifyChanged();
                    return;
                }
                log("Root p2p-discover 已执行，继续 p2p-sync 获取真实列表；不代表已连接");
                requestRootSync(true);
            }
        });
    }

    private void requestRootPeers() {
        if (rootPeersInFlight) return;
        rootPeersInFlight = true;
        log("官方接口失败，已使用Root fallback：requestPeers=0，执行 p2p-peers");
        root.p2pPeers(new RootController.CommandCompletion() {
            @Override
            public void onComplete(RootController.CommandResult result) {
                rootPeersInFlight = false;
                if (destroyed) return;
                if (!result.success) {
                    log("Root p2p-peers 失败：\n" + result.message);
                } else {
                    peers = RootP2pParser.parsePeers(result.output);
                    if (p2pNetworkConnected) peersFreshForConnection = true;
                    log("Root p2p-peers 返回 " + peers.size() + " 个设备"
                            + (peers.isEmpty() ? "；Root 列表也为空，显示未发现设备" : "；已补充到发现列表"));
                }
                notifyChanged();
            }
        });
    }

    private void startRootConnect(String mac, String reason) {
        log(reason);
        connecting = true;
        notifyChanged();
        root.p2pConnect(mac, new RootController.CommandCompletion() {
            @Override
            public void onComplete(RootController.CommandResult result) {
                if (destroyed) return;
                if (result.success) {
                    connecting = true;
                    log("Root p2p-connect 已返回；等待广播/p2p-sync，尚不代表已连接");
                    requestRootSync(true);
                } else {
                    connecting = false;
                    log("Root p2p-connect 失败：\n" + result.message);
                }
                notifyChanged();
            }
        });
    }

    private void requestRootSync(boolean force) {
        if (destroyed || shuttingDown || !hasP2pPermission()) return;
        if (rootSyncInFlight) {
            if (force) rootSyncPending = true;
            return;
        }
        rootSyncInFlight = true;
        root.p2pSync(new RootController.CommandCompletion() {
            @Override
            public void onComplete(RootController.CommandResult result) {
                rootSyncInFlight = false;
                if (destroyed) return;
                if (!result.success) {
                    if (!result.message.equals(lastRootSyncError)) {
                        log("Root p2p-sync 失败：\n" + result.message);
                        lastRootSyncError = result.message;
                    }
                } else {
                    if (lastRootSyncError.length() > 0) log("Root p2p-sync 已恢复");
                    lastRootSyncError = "";
                    try {
                        root.updateSourceInfo(result.output);
                        applyRootSync(RootP2pParser.parseSync(result.output));
                    } catch (RuntimeException error) {
                        log("Root p2p-sync 解析失败：" + error.getMessage());
                    }
                }
                notifyChanged();
                if (rootSyncPending) {
                    rootSyncPending = false;
                    requestRootSync(true);
                }
            }
        });
    }

    /** Adopts real existing connections when the vendor's official callbacks are absent. */
    private void applyRootSync(RootP2pParser.Sync sync) {
        peers = sync.peers;
        p2pSnapshotReady = sync.networkKnown;
        if (sync.networkKnown && !sync.networkConnected) {
            peersFreshForConnection = false;
            if (rootDisconnectApplied && connectionInfo == null && !p2pNetworkConnected) return;
            rootDisconnectApplied = true;
            lastRootConnectedSignature = "";
            log("Root p2p-sync 确认 NETWORK 已断开，以更新的网络断开事实清除旧官方状态");
            if (!connecting) clearConnectionState(true);
            return;
        }
        if (!sync.networkKnown) {
            if (connectionInfoFromRoot) peersFreshForConnection = false;
            if (connectionInfo == null) log("Root p2p-sync 暂未识别 NETWORK 状态；仅更新 peer 列表");
            return;
        }

        rootDisconnectApplied = false;
        p2pNetworkConnected = true;
        p2pStateKnown = true;
        peersFreshForConnection = true;
        String signature = rootSyncSignature(sync);
        if (signature.equals(lastRootConnectedSignature) && connectionInfoFromRoot) return;
        lastRootConnectedSignature = signature;

        if (!sync.groupKnown) {
            log("Root NETWORK=CONNECTED，但 groupFormed 状态不明；播放保持禁用");
            invalidatePlaybackForStateChange();
            connected = false;
            connectionInfo = null;
            connectionInfoFromRoot = true;
            phoneIp = null;
            discIp = null;
            return;
        }
        if (!sync.groupFormed) {
            log("Root p2p-sync 返回 groupFormed=false，保持未连接");
            invalidatePlaybackForStateChange();
            connected = false;
            connectionInfo = null;
            connectionInfoFromRoot = true;
            phoneIp = null;
            discIp = null;
            return;
        }

        boolean wasReady = isReadyForPlayback();
        boolean hadModule = root.isModuleStarted() || systemStreaming;
        WifiP2pInfo rootInfo = new WifiP2pInfo();
        rootInfo.groupFormed = true;
        rootInfo.isGroupOwner = sync.isGroupOwner;
        connectionInfo = rootInfo;
        connectionInfoFromRoot = true;
        connected = true;
        if (hasConnectedPeerEvidence()) connecting = false;
        disconnecting = false;

        if (!hasConnectedPeerEvidence()) {
            if (wasReady || hadModule) {
                playbackGeneration++;
                playbackBusy = false;
                systemStreaming = false;
                autoRouteFailed = false;
                routeAttempts = 0;
                if (hadModule) root.stop(null);
            }
            phoneIp = null;
            discIp = null;
            root.clearEndpoints();
            log("Root p2p-sync：组已形成但 peers 无 CONNECTED 对端；空组不可播放");
            return;
        }

        String newPhone = sync.p2pIpv4;
        if (!RootController.isValidIPv4(newPhone)) newPhone = findP2pIpv4();
        String newDisc = null;
        if (sync.isGroupOwner) {
            newDisc = addressWithLastOctet(newPhone, "2");
        } else if (RootController.isValidIPv4(sync.groupOwnerIpv4)) {
            newDisc = sync.groupOwnerIpv4;
        }
        boolean validAddresses = RootController.isValidIPv4(newPhone)
                && RootController.isValidIPv4(newDisc);
        if (!validAddresses) {
            playbackGeneration++;
            playbackBusy = false;
            systemStreaming = false;
            if (hadModule) root.stop(null);
            phoneIp = null;
            discIp = null;
            root.clearEndpoints();
            if (!RootController.isValidIPv4(newPhone)) {
                log("Root p2p-sync 已有 CONNECTED peer，但 p2p0 IPv4 无效/缺失；播放禁用");
            } else {
                log("Root p2p-sync：GC 的 GO IPv4 缺失或被厂商掩码（星号值不会使用）；播放禁用");
            }
            return;
        }

        boolean changed = !newPhone.equals(phoneIp) || !newDisc.equals(discIp) || !wasReady;
        if (changed) {
            playbackGeneration++;
            playbackBusy = false;
            systemStreaming = false;
            if (hadModule) root.stop(null);
            phoneIp = newPhone;
            discIp = newDisc;
            root.setEndpoints(phoneIp, discIp);
            log("Root p2p-sync 采用真实连接（" + (sync.isGroupOwner ? "手机 GO" : "手机 GC")
                    + "）：phoneIp=" + phoneIp + "，discIp=" + discIp
                    + (sync.isGroupOwner ? "，GO 对端按 /24 .2" : "，GO 地址来自未掩码 CONNECTION"));
        }
    }

    private void invalidatePlaybackForStateChange() {
        playbackGeneration++;
        playbackBusy = false;
        systemStreaming=false;
        if (root.isModuleStarted()) root.stop(null);
        root.clearEndpoints();
    }

    private static String rootSyncSignature(RootP2pParser.Sync sync) {
        StringBuilder value = new StringBuilder();
        value.append(sync.networkConnected).append('|').append(sync.groupKnown).append('|')
                .append(sync.groupFormed).append('|').append(sync.isGroupOwner).append('|')
                .append(sync.groupOwnerIpv4).append('|').append(sync.p2pIpv4).append('|');
        for (WifiP2pDevice peer : sync.peers) {
            value.append(peer.deviceAddress).append(':').append(peer.status).append(';');
        }
        return value.toString();
    }

    private static String addressWithLastOctet(String ipv4, String lastOctet) {
        if (!RootController.isValidIPv4(ipv4)) return null;
        int lastDot = ipv4.lastIndexOf('.');
        String result = lastDot > 0 ? ipv4.substring(0, lastDot + 1) + lastOctet : null;
        return RootController.isValidIPv4(result) ? result : null;
    }

    public void checkRootStatus() {
        if (root != null) root.status();
    }

    public boolean isSystemStreaming() { return systemStreaming && isReadyForPlayback(); }
    public boolean isConnecting() { return connecting || disconnecting; }
    public boolean isDisconnecting() { return disconnecting || shuttingDown; }
    public String getTransferMessage() { return transferMessage; }
    public String getConnectedName() {
        for(WifiP2pDevice peer:peers)if(peer.status==WifiP2pDevice.CONNECTED)
            return peer.deviceName==null||peer.deviceName.isEmpty()?"DISC 播放器":peer.deviceName;
        return "DISC 播放器";
    }
    public void startSystemAudio() {
        if(!canControlPlayback())return;
        autoRouteWanted=true;autoRouteFailed=false;
        final int generation=++playbackGeneration;
        playbackBusy=true;routeAttempts++;transferMessage="正在接管系统声音…";notifyChanged();
        root.startSystem(new RootController.Completion(){
            public void onComplete(boolean ok,String message){
                if(generation!=playbackGeneration||shuttingDown)return;
                if(!ok){playbackBusy=false;autoRouteFailed=true;transferMessage="暂未接通音频，正在等待播放器";retryAudioRoute();notifyChanged();return;}
                playbackBusy=false;systemStreaming=true;autoRouteFailed=false;routeAttempts=0;
                transferMessage="系统音频已开启，前往音乐或视频 App 播放";
                notifyChanged();
            }
        });
    }
    private void retryAudioRoute() {
        if(routeAttempts>=3){transferMessage="音频未接通，请确认 DISC 已进入直连模式后重试";return;}
        final int generation=playbackGeneration;
        main.postDelayed(()->{if(generation==playbackGeneration&&autoRouteWanted&&isReadyForPlayback()&&!shuttingDown){autoRouteFailed=false;notifyChanged();}},3000L*routeAttempts);
    }
    public void stopSystemAudio() {
        if(shuttingDown||playbackBusy)return;
        autoRouteWanted=false;
        stopAudioThen(new Runnable(){public void run(){systemStreaming=false;transferMessage="已停止传输，连接保持";notifyChanged();}});
    }
    public void disconnect() {
        if(shuttingDown||disconnecting)return;
        setReconnectEnabled(false);
        autoRouteWanted=false;
        savedAttemptGeneration++;
        if(connecting)root.p2pCancel(null);
        stopAudioThen(new Runnable(){public void run(){removeGroup(false);}});
    }

    public void play() {
        if (!canControlPlayback()) return;
        if (!WavStoreFileExists()) {
            log("播放前请选择一个可解析的 WAV 文件");
            return;
        }
        final int generation = ++playbackGeneration;
        playbackBusy = true;
        log("play 前先用当前 phoneIp、discIp 和固定 WAV 执行 ctl start");
        notifyChanged();
        root.start(new RootController.Completion() {
            @Override
            public void onComplete(boolean success, String message) {
                if (generation != playbackGeneration || shuttingDown) return;
                if (!success) {
                    playbackBusy = false;
                    log("ctl start 失败，未发送 /play");
                    notifyChanged();
                    return;
                }
                requestHttp("play", new HttpCompletion() {
                    @Override
                    public void onComplete(boolean httpSuccess, String result) {
                        if (generation != playbackGeneration) return;
                        playbackBusy = false;
                        log(httpSuccess ? "播放请求获得成功 HTTP 响应" : "播放请求未成功，请查看真实 HTTP/错误结果");
                        notifyChanged();
                    }
                });
            }
        });
    }

    public void pause() {
        if (!canControlPlayback()) return;
        if (!root.isModuleStarted()) {
            log("模块尚未通过 ctl start 启动，已阻止 pause");
            return;
        }
        final int generation = ++playbackGeneration;
        playbackBusy = true;
        notifyChanged();
        requestHttp("pause", new HttpCompletion() {
            @Override
            public void onComplete(boolean success, String result) {
                if (generation != playbackGeneration) return;
                playbackBusy = false;
                notifyChanged();
            }
        });
    }

    public void stopPlayback() {
        if (!canControlPlayback()) return;
        if (!root.isModuleStarted()) {
            log("模块尚未通过 ctl start 启动，已阻止 stop");
            return;
        }
        stopAudioThen(null);
    }

    /** Stop capture and the owned DWP2 session, then optionally disconnect. */
    private void stopAudioThen(final Runnable after) {
        final int generation = ++playbackGeneration;
        playbackBusy = true;
        notifyChanged();
        // Stop the capture process immediately; waiting for a remote HTTP reply
        // would leave the phone muted during a failed/disappearing connection.
        stopRootForAudio(generation, after);
    }

    private void stopRootForAudio(final int generation, final Runnable after) {
        root.stop(new RootController.Completion() {
            @Override
            public void onComplete(boolean success, String message) {
                if (generation == playbackGeneration) {
                    playbackBusy = false;
                    notifyChanged();
                }
                if (after != null) after.run();
            }
        });
    }

    public void shutdown() {
        if (shuttingDown) return;
        shuttingDown = true;
        setReconnectEnabled(false);
        autoRouteWanted=false;
        log("关闭音频会话并断开直连");
        notifyChanged();
        stopAudioThen(new Runnable() {
            @Override
            public void run() {
                removeGroup(true);
            }
        });
    }

    private void handleToggle() {
        if (shuttingDown) return;
        if (!hasP2pPermission()) {
            log(getMissingPermissionText() + "；打开配对页请求授权");
            openPairingActivity();
            return;
        }
        if (hasGroupFormedNetwork() || connecting) {
            setReconnectEnabled(false);
            autoRouteWanted=false;
            log("磁贴切换：停止音频并断开当前 P2P 组（包括空组），不触发播放");
            stopAudioThen(new Runnable() {
                @Override
                public void run() {
                    removeGroup(false);
                }
            });
        } else if (hasSavedPeer()) {
            connectSavedPeer();
        } else {
            log("没有已保存 peer，打开配对页");
            openPairingActivity();
        }
    }

    public void connectSavedPeer() {
        connectSavedPeer(true);
    }

    private void connectSavedPeer(boolean requested) {
        if (!requested && (destroyed || shuttingDown || !shouldReconnect(this))) return;
        if (!hasP2pPermission() || !isP2pUsable()) {
            if (requested) openPairingActivity();
            return;
        }
        String address = RootController.normalizeMac(preferences.getString(PREF_PEER_ADDRESS, ""));
        if (address == null) {
            if (requested) openPairingActivity();
            return;
        }
        if (isConnected() || connecting || disconnecting) return;
        if (requested) setReconnectEnabled(true);
        autoRouteWanted=true;autoRouteFailed=false;routeAttempts=0;
        connecting=true;disconnecting=false;
        final int generation=++savedAttemptGeneration;
        byte[] random=new byte[12];new java.security.SecureRandom().nextBytes(random);
        StringBuilder secret=new StringBuilder();for(byte b:random)secret.append(String.format(Locale.US,"%02x",b&255));
        log("正在建立直连，等待已保存的播放器加入");
        root.p2pCreateGroup(address, secret.toString(), result->{
            if(destroyed || generation!=savedAttemptGeneration)return;
            if(!result.success || result.output.contains("FAILED")) {
                savedConnectFailed("暂未接通，等待已保存的播放器");
                return;
            }
            requestRootSync(true);notifyChanged();
        });
        main.postDelayed(()->{
            if(destroyed || generation!=savedAttemptGeneration || isConnected())return;
            savedConnectFailed("连接超时，等待已保存的播放器");
        },60000);
        notifyChanged();
    }

    private void savedConnectFailed(String message) {
        connecting = false;
        reconnectDelayMs = Math.min(60000L, 2 * reconnectDelayMs);
        transferMessage = message;
        notifyChanged();
    }

    private void openPairingActivity() {
        Intent launch = new Intent(this, MainActivity.class);
        launch.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP);
        launch.putExtra(EXTRA_OPEN_PAIRING, true);
        try {
            startActivity(launch);
        } catch (RuntimeException error) {
            log("无法打开配对页：" + error.getMessage());
        }
    }

    private void removeGroup(final boolean stopServiceAfter) {
        savedAttemptGeneration++;
        disconnecting=true;connecting=false;systemStreaming=false;
        final int generation=++removeGroupGeneration;notifyChanged();
        Runnable fallback=()->{
            if(generation!=removeGroupGeneration||destroyed)return;
            root.p2pRemoveGroup(result->{
                if(generation!=removeGroupGeneration||destroyed)return;
                rootRemoveInFlight=false;
                if(result.success){clearConnectionState(false);if(stopServiceAfter)finishShutdown();else requestRootSync(true);}
                else{disconnecting=false;log("断开失败："+result.message);notifyChanged();}
            });
        };
        if(p2pManager==null||channel==null||channelLost){fallback.run();return;}
        try {
            p2pManager.removeGroup(channel,new WifiP2pManager.ActionListener(){
                public void onSuccess(){
                    main.postDelayed(()->{if(generation==removeGroupGeneration&&disconnecting)fallback.run();},REMOVE_GROUP_TIMEOUT_MS);
                }
                public void onFailure(int reason){fallback.run();}
            });
        }catch(RuntimeException e){fallback.run();}
        if(stopServiceAfter)main.postDelayed(()->{if(generation==removeGroupGeneration&&!disconnecting)finishShutdown();},REMOVE_GROUP_TIMEOUT_MS+100);
    }

    private void finishShutdown() {
        if (shutdownFinished) return;
        shutdownFinished = true;
        stopForeground(true);
        stopSelf();
    }

    private boolean canControlPlayback() {
        if (shuttingDown) {
            log("服务正在关闭，已阻止播放控制");
            return false;
        }
        if (playbackBusy) {
            log("上一项播放/停止操作尚未完成");
            return false;
        }
        if (!isReadyForPlayback()) {
            log("P2P 未连接或 IP 尚未就绪，已阻止 HTTP 播放控制");
            return false;
        }
        return true;
    }

    private boolean WavStoreFileExists() {
        try {
            return WavStore.getInputFile(this).isFile();
        } catch (IOException error) {
            log(error.getMessage());
            return false;
        }
    }

    /** Only fixed endpoint names and a validated numeric IPv4 are accepted. */
    private void requestHttp(final String endpoint, final HttpCompletion completion) {
        if (!("play".equals(endpoint) || "pause".equals(endpoint) || "stop".equals(endpoint))) {
            throw new IllegalArgumentException("Unsupported endpoint");
        }
        final String ip = phoneIp;
        if (!RootController.isValidIPv4(ip)) {
            lastHttpResult = "未发送 /" + endpoint + "：phoneIp 无效";
            log(lastHttpResult);
            if (completion != null) completion.onComplete(false, lastHttpResult);
            return;
        }
        lastHttpResult = "正在 POST http://" + ip + ":39484/" + endpoint + " …";
        notifyChanged();
        httpExecutor.execute(new Runnable() {
            @Override
            public void run() {
                final HttpResult result = executeHttp(ip, endpoint);
                main.post(new Runnable() {
                    @Override
                    public void run() {
                        lastHttpResult = result.text;
                        log(result.text);
                        if (completion != null) completion.onComplete(result.success, result.text);
                        notifyChanged();
                    }
                });
            }
        });
    }

    private static HttpResult executeHttp(String ip, String endpoint) {
        HttpURLConnection connection = null;
        String request = "POST http://" + ip + ":39484/" + endpoint;
        try {
            URL url = new URL("http://" + ip + ":39484/" + endpoint);
            connection = (HttpURLConnection) url.openConnection();
            connection.setRequestMethod("POST");
            connection.setConnectTimeout(3500);
            connection.setReadTimeout(12000);
            connection.setUseCaches(false);
            connection.setDoOutput(true);
            connection.setFixedLengthStreamingMode(0);
            connection.setRequestProperty("Connection", "close");
            int code = connection.getResponseCode();
            InputStream body = code >= 400 ? connection.getErrorStream() : connection.getInputStream();
            String response = body == null ? "" : readLimited(body, 4096);
            StringBuilder text = new StringBuilder(request)
                    .append("\nHTTP ").append(code).append(' ')
                    .append(String.valueOf(connection.getResponseMessage()));
            if (response.trim().length() > 0) text.append('\n').append(response.trim());
            return new HttpResult(code >= 200 && code < 300, text.toString());
        } catch (IOException error) {
            return new HttpResult(false, request + "\n请求失败：" + error.getClass().getSimpleName()
                    + ": " + String.valueOf(error.getMessage()));
        } finally {
            if (connection != null) connection.disconnect();
        }
    }

    private static String readLimited(InputStream input, int limit) throws IOException {
        try {
            ByteArrayOutputStream output = new ByteArrayOutputStream();
            byte[] buffer = new byte[1024];
            int count;
            int total = 0;
            while ((count = input.read(buffer)) != -1) {
                if (total < limit) {
                    int amount = Math.min(count, limit - total);
                    output.write(buffer, 0, amount);
                    total += amount;
                }
            }
            String result = new String(output.toByteArray(), Charset.forName("UTF-8"));
            return total >= limit ? result + "\n…（响应已截断）" : result;
        } finally {
            input.close();
        }
    }

    private boolean checkP2pReady(boolean logFailure) {
        if (!hasP2pPermission()) {
            if (logFailure) log(getMissingPermissionText());
            notifyChanged();
            return false;
        }
        if (!isP2pUsable()) {
            if (logFailure) log("Wi-Fi Direct 当前不可用，请开启 WLAN 并重新打开服务");
            return false;
        }
        return true;
    }

    private void registerP2pReceiver() {
        p2pReceiver = new BroadcastReceiver() {
            @Override
            public void onReceive(Context context, Intent intent) {
                handleP2pBroadcast(intent);
            }
        };
        IntentFilter filter = new IntentFilter();
        filter.addAction(WifiP2pManager.WIFI_P2P_STATE_CHANGED_ACTION);
        filter.addAction(WifiP2pManager.WIFI_P2P_PEERS_CHANGED_ACTION);
        filter.addAction(WifiP2pManager.WIFI_P2P_CONNECTION_CHANGED_ACTION);
        filter.addAction(WifiP2pManager.WIFI_P2P_THIS_DEVICE_CHANGED_ACTION);
        if (Build.VERSION.SDK_INT >= 33) {
            registerReceiver(p2pReceiver, filter, Context.RECEIVER_NOT_EXPORTED);
        } else {
            registerReceiver(p2pReceiver, filter);
        }
        receiverRegistered = true;
    }

    private void handleP2pBroadcast(Intent intent) {
        String action = intent.getAction();
        if (WifiP2pManager.WIFI_P2P_STATE_CHANGED_ACTION.equals(action)) {
            int state = intent.getIntExtra(WifiP2pManager.EXTRA_WIFI_STATE,
                    WifiP2pManager.WIFI_P2P_STATE_DISABLED);
            p2pStateKnown = true;
            p2pEnabled = state == WifiP2pManager.WIFI_P2P_STATE_ENABLED;
            log("Wi-Fi Direct 状态：" + (p2pEnabled ? "已启用" : "已禁用"));
            if (!p2pEnabled) clearConnectionState(true);
            notifyChanged();
        } else if (WifiP2pManager.WIFI_P2P_PEERS_CHANGED_ACTION.equals(action)) {
            requestPeers();
        } else if (WifiP2pManager.WIFI_P2P_CONNECTION_CHANGED_ACTION.equals(action)) {
            NetworkInfo network = intent.getParcelableExtra(WifiP2pManager.EXTRA_NETWORK_INFO);
            p2pNetworkConnected = network != null && network.isConnected();
            peersFreshForConnection = false;
            if (p2pNetworkConnected && hasP2pPermission()) {
                // Refresh peer evidence for this specific NetworkInfo-connected group.
                requestPeers();
                try {
                    p2pManager.requestConnectionInfo(channel, new WifiP2pManager.ConnectionInfoListener() {
                        @Override
                        public void onConnectionInfoAvailable(WifiP2pInfo info) {
                            handleConnectionInfo(info);
                        }
                    });
                } catch (RuntimeException error) {
                    log("requestConnectionInfo 失败：" + error.getMessage());
                }
            } else {
                if (!connecting) clearConnectionState(true);
                log(connecting?"等待播放器加入直连":"P2P 网络已断开");
            }
        } else if (WifiP2pManager.WIFI_P2P_THIS_DEVICE_CHANGED_ACTION.equals(action)) {
            thisDevice = intent.getParcelableExtra(WifiP2pManager.EXTRA_WIFI_P2P_DEVICE);
            log("收到 THIS_DEVICE_CHANGED");
            notifyChanged();
        }
    }

    private void handleConnectionInfo(WifiP2pInfo info) {
        if (!p2pNetworkConnected || info == null || !info.groupFormed || info.groupOwnerAddress == null) {
            if (!connecting) clearConnectionState(true);
            log("ConnectionInfo 未形成有效组，或 NetworkInfo 已断开");
            return;
        }
        boolean wasConnected = isConnected();
        if(wasConnected && connectionInfo!=null && connectionInfo.isGroupOwner==info.isGroupOwner
                && phoneIp!=null && discIp!=null
                && (info.isGroupOwner?phoneIp:discIp).equals(info.groupOwnerAddress.getHostAddress())) {
            connectionInfo=info;connectionInfoFromRoot=false;notifyChanged();return;
        }
        if (wasConnected) {
            // Invalidate a pending play and stop the old endpoint configuration before replacing it.
            playbackGeneration++;
            playbackBusy = false;
            systemStreaming = false;
            root.stop(null);
        }
        connectionInfo = info;
        connected = true;
        if (hasConnectedPeerEvidence()) connecting = false;
        disconnecting = false;
        phoneIp = null;
        discIp = null;
        root.clearEndpoints();
        final int generation = ++addressGeneration;
        String owner = info.groupOwnerAddress.getHostAddress();
        if (!RootController.isValidIPv4(owner)) {
            log("groupOwnerAddress 不是约定的 IPv4：" + owner);
            notifyChanged();
            return;
        }
        if (info.isGroupOwner) {
            int lastDot = owner.lastIndexOf('.');
            String peer = lastDot > 0 ? owner.substring(0, lastDot + 1) + "2" : null;
            if (!RootController.isValidIPv4(peer)) {
                log("无法按 /24 .2 约定计算 discIp");
                notifyChanged();
                return;
            }
            applyAddresses(owner, peer, generation);
        } else {
            discIp = owner;
            log("手机为 GC，groupOwnerAddress/discIp=" + owner + "；开始查找本机 p2p IPv4");
            resolveGcAddress(generation, 0);
        }
        if (wasConnected) log("P2P 组参数已更新，旧模块不会自动恢复播放");
        notifyChanged();
    }

    private void resolveGcAddress(final int generation, final int attempt) {
        if (generation != addressGeneration || !hasGroupFormedNetwork() || connectionInfo.isGroupOwner) return;
        String local = findP2pIpv4();
        if (local != null) {
            applyAddresses(local, discIp, generation);
            return;
        }
        if (attempt >= 19) {
            log("10 秒内未找到本机 p2p 接口 IPv4；播放控制保持禁用");
            notifyChanged();
            return;
        }
        main.postDelayed(new Runnable() {
            @Override
            public void run() {
                resolveGcAddress(generation, attempt + 1);
            }
        }, 500);
    }

    private void applyAddresses(String phone, String disc, int generation) {
        if (generation != addressGeneration || !RootController.isValidIPv4(phone)
                || !RootController.isValidIPv4(disc)) return;
        phoneIp = phone;
        discIp = disc;
        root.setEndpoints(phoneIp, discIp);
        log("P2P 地址已传给 Root 模块控制器：phoneIp=" + phoneIp + "，discIp=" + discIp
                + (connectionInfo.isGroupOwner ? "（GO 对端按同 /24 的 .2）" : "（GC 本机 p2p IPv4）"));
        notifyChanged();
    }

    private static String findP2pIpv4() {
        try {
            Enumeration<NetworkInterface> interfaces = NetworkInterface.getNetworkInterfaces();
            if (interfaces == null) return null;
            while (interfaces.hasMoreElements()) {
                NetworkInterface network = interfaces.nextElement();
                String name = network.getName();
                if (name == null || !name.toLowerCase(Locale.US).startsWith("p2p")) continue;
                try {
                    if (!network.isUp() || network.isLoopback()) continue;
                } catch (SocketException ignored) {
                    continue;
                }
                Enumeration<InetAddress> addresses = network.getInetAddresses();
                while (addresses.hasMoreElements()) {
                    InetAddress address = addresses.nextElement();
                    if (address instanceof Inet4Address && !address.isLoopbackAddress()
                            && !address.isLinkLocalAddress() && !address.isAnyLocalAddress()) {
                        return address.getHostAddress();
                    }
                }
            }
        } catch (SocketException | SecurityException ignored) {
        }
        return null;
    }

    private void clearConnectionState(boolean stopModule) {
        boolean shouldStop = stopModule && (connected || connecting || root.isModuleStarted());
        systemStreaming=false;playbackBusy=false;autoRouteFailed=false;routeAttempts=0;transferMessage="连接后，手机媒体声音自动切换至 DISC";
        playbackGeneration++;
        addressGeneration++;
        connected = false;
        p2pNetworkConnected = false;
        peersFreshForConnection = false;
        connecting = false;
        disconnecting = false;
        connectionInfo = null;
        phoneIp = null;
        discIp = null;
        root.clearEndpoints();
        if (shouldStop) root.stop(null);
        notifyChanged();
    }

    private void startForegroundSafely() {
        Notification notification = buildNotification();
        try {
            if (Build.VERSION.SDK_INT >= 29) {
                startForeground(NOTIFICATION_ID, notification, ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE);
            } else {
                startForeground(NOTIFICATION_ID, notification);
            }
        } catch (RuntimeException error) {
            log("前台服务启动受限：" + error.getMessage());
        }
    }

    private void createNotificationChannel() {
        if (Build.VERSION.SDK_INT >= 26) {
            NotificationChannel channel = new NotificationChannel(NOTIFICATION_CHANNEL,
                    "DISC 直连服务", NotificationManager.IMPORTANCE_LOW);
            channel.setDescription("显示 Wi-Fi Direct 与 Root 模块控制状态");
            notificationManager.createNotificationChannel(channel);
        }
    }

    private Notification buildNotification() {
        Intent open = new Intent(this, MainActivity.class);
        PendingIntent openIntent = PendingIntent.getActivity(this, 0, open,
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
        Intent stop = new Intent(this, DirectService.class).setAction(ACTION_SHUTDOWN);
        PendingIntent stopIntent = PendingIntent.getService(this, 1, stop,
                PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);
        String text = isSystemStreaming()?"手机系统音频 → DISC":isConnected()?"播放器已连接":"等待连接播放器";
        return new Notification.Builder(this, NOTIFICATION_CHANNEL)
                .setSmallIcon(R.drawable.ic_direct)
                .setContentTitle("DISC 直连")
                .setContentText(text)
                .setStyle(new Notification.BigTextStyle().bigText(text))
                .setContentIntent(openIntent)
                .setOngoing(true)
                .setCategory(Notification.CATEGORY_SERVICE)
                .setColor(Color.rgb(21, 101, 192))
                .addAction(0, "停止并关闭", stopIntent)
                .build();
    }

    private void updateNotification() {
        if (notificationManager == null) return;
        if (Build.VERSION.SDK_INT >= 33
                && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            return;
        }
        try {
            notificationManager.notify(NOTIFICATION_ID, buildNotification());
        } catch (RuntimeException ignored) {
        }
    }

    private void log(final String message) {
        if (Looper.myLooper() != Looper.getMainLooper()) {
            main.post(new Runnable() {
                @Override
                public void run() {
                    log(message);
                }
            });
            return;
        }
        String time = new SimpleDateFormat("HH:mm:ss", Locale.getDefault()).format(new Date());
        synchronized (logs) {
            logs.add(time + "  " + String.valueOf(message));
            while (logs.size() > MAX_LOG_LINES) logs.remove(0);
        }
        notifyChanged();
    }

    public String getLogsText() {
        synchronized (logs) {
            StringBuilder text = new StringBuilder();
            for (String line : logs) {
                if (text.length() > 0) text.append('\n');
                text.append(line);
            }
            return text.length() == 0 ? "暂无日志" : text.toString();
        }
    }

    private void notifyChanged() {
        if (Looper.myLooper() != Looper.getMainLooper()) {
            main.post(new Runnable() {
                @Override
                public void run() {
                    notifyChanged();
                }
            });
            return;
        }
        if(autoRouteWanted&&!autoRouteFailed&&!systemStreaming&&!playbackBusy&&!shuttingDown&&!disconnecting&&isReadyForPlayback()){startSystemAudio();return;}
        if (isConnected()) {
            cancelReconnect();
            reconnectDelayMs = 4000L;
        } else {
            scheduleReconnect();
        }
        for (StateListener listener : listeners) listener.onStateChanged();
        updateNotification();
        updateTile();
    }

    private void updateTile() {
        try {
            TileService.requestListeningState(this, DirectTileService.COMPONENT);
        } catch (RuntimeException ignored) {
        }
    }

    private static String safeAddress(String address) {
        return address == null || address.length() == 0 ? "未知" : address;
    }

    public static String deviceStatus(int status) {
        switch (status) {
            case WifiP2pDevice.AVAILABLE: return "可连接";
            case WifiP2pDevice.INVITED: return "已邀请";
            case WifiP2pDevice.CONNECTED: return "已连接";
            case WifiP2pDevice.FAILED: return "失败";
            case WifiP2pDevice.UNAVAILABLE: return "不可用";
            default: return "未知(" + status + ")";
        }
    }

    private static String actionFailure(int reason) {
        switch (reason) {
            case WifiP2pManager.ERROR: return "内部错误(0)";
            case WifiP2pManager.P2P_UNSUPPORTED: return "设备不支持 P2P(1)";
            case WifiP2pManager.BUSY: return "系统忙(2)，请稍后重试";
            default: return "reason=" + reason;
        }
    }
}
