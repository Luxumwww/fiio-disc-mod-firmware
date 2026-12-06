package com.disc.pairing;

import android.content.Context;
import android.net.MacAddress;
import android.net.wifi.p2p.WifiP2pConfig;
import android.net.wifi.p2p.WifiP2pDevice;
import android.net.wifi.p2p.WifiP2pManager;
import android.os.Handler;
import android.os.Looper;
import android.util.Xml;

import org.xmlpull.v1.XmlPullParser;
import java.io.File;
import java.io.FileInputStream;

/** Uses Android's per-peer Wi-Fi Direct approval path for DISC auto reconnect. */
public final class PairApprover implements WifiP2pManager.ExternalApproverRequestListener {
    private static final String SETTINGS = "/data/user/0/com.disc.direct/shared_prefs/direct-state.xml";
    private static final String MODULE = "/data/adb/modules/disc-direct/";
    private static final String GROUP = "DIRECT-DISC-AUDIO";
    private final WifiP2pManager manager;
    private final WifiP2pManager.Channel channel;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private MacAddress registered;

    private PairApprover(Context context) {
        manager = context.getSystemService(WifiP2pManager.class);
        if (manager == null) throw new IllegalStateException("Wi-Fi Direct service unavailable");
        channel = manager.initialize(context, Looper.getMainLooper(), () -> System.exit(1));
        if (channel == null) throw new IllegalStateException("Wi-Fi Direct channel unavailable");
    }

    private static MacAddress savedPeer() {
        if (new File(MODULE + "disable").exists() || new File(MODULE + "remove").exists()) return null;
        boolean enabled = true;
        String address = null;
        try (FileInputStream settings = new FileInputStream(SETTINGS)) {
            XmlPullParser parser = Xml.newPullParser();
            parser.setInput(settings, "UTF-8");
            for (int event = parser.next(); event != XmlPullParser.END_DOCUMENT; event = parser.next()) {
                if (event != XmlPullParser.START_TAG || parser.getDepth() != 2) continue;
                String key = parser.getAttributeValue(null, "name");
                if ("reconnect-saved-peer".equals(key)) {
                    enabled = "true".equals(parser.getAttributeValue(null, "value"));
                } else if ("peer-address".equals(key) && "string".equals(parser.getName())) {
                    address = parser.nextText();
                }
            }
            if (!enabled || address == null) return null;
            MacAddress peer = MacAddress.fromString(address);
            return peer.getAddressType() == MacAddress.TYPE_UNICAST ? peer : null;
        } catch (Exception error) {
            return null;
        }
    }

    private void refresh() {
        MacAddress wanted = savedPeer();
        if (registered != null && !registered.equals(wanted)) {
            MacAddress previous = registered;
            registered = null;
            manager.removeExternalApprover(channel, previous, null);
        }
        if (wanted != null && registered == null) {
            registered = wanted;
            manager.addExternalApprover(channel, wanted, this);
        }
    }

    private void poll() {
        refresh();
        handler.postDelayed(this::poll, 3000);
    }

    @Override public void onAttached(MacAddress address) {
        if (address.equals(registered)) System.err.println("DISC Wi-Fi Direct approver attached");
    }

    @Override public void onConnectionRequested(int type, WifiP2pConfig config, WifiP2pDevice device) {
        MacAddress peer = registered;
        if (peer == null || config == null || !peer.toString().equalsIgnoreCase(config.deviceAddress)) return;
        if (type != REQUEST_TYPE_JOIN || !peer.equals(savedPeer())) {
            manager.setConnectionRequestResult(channel, peer, WifiP2pManager.CONNECTION_REQUEST_DEFER_TO_SERVICE, null);
            return;
        }
        manager.requestGroupInfo(channel, group -> {
            boolean accept = group != null && group.isGroupOwner() && GROUP.equals(group.getNetworkName())
                    && peer.equals(registered) && peer.equals(savedPeer());
            manager.setConnectionRequestResult(channel, peer,
                    accept ? WifiP2pManager.CONNECTION_REQUEST_ACCEPT : WifiP2pManager.CONNECTION_REQUEST_DEFER_TO_SERVICE,
                    new WifiP2pManager.ActionListener() {
                        @Override public void onSuccess() {
                            if (accept) System.err.println("Saved DISC join accepted by Android");
                        }
                        @Override public void onFailure(int reason) {
                            System.err.println("Android could not complete DISC approval: " + reason);
                        }
                    });
        });
    }

    @Override public void onDetached(MacAddress address, int reason) {
        if (!address.equals(registered)) return;
        registered = null;
        if (reason == APPROVER_DETACH_REASON_FAILURE || reason == APPROVER_DETACH_REASON_REPLACE) {
            System.err.println("DISC Wi-Fi Direct approver registration failed: " + reason);
            System.exit(1);
        }
        handler.post(this::refresh);
    }

    @Override public void onPinGenerated(MacAddress address, String pin) {
        if (address.equals(registered)) manager.setConnectionRequestResult(channel, address,
                WifiP2pManager.CONNECTION_REQUEST_DEFER_SHOW_PIN_TO_SERVICE, null);
    }

    public static void main(String[] args) throws Exception {
        if (savedPeer() == null) return;
        Looper.prepareMainLooper();
        Class<?> thread = Class.forName("android.app.ActivityThread");
        Object owner = thread.getMethod("systemMain").invoke(null);
        Context context = ((Context) thread.getMethod("getSystemContext").invoke(owner))
                .createPackageContext("com.android.shell", 0);
        new PairApprover(context).poll();
        Looper.loop();
    }
}
