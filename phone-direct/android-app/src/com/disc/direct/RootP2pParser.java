package com.disc.direct;

import android.net.wifi.p2p.WifiP2pDevice;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** Parsers for the text emitted by ctl.sh p2p-peers and p2p-sync. */
final class RootP2pParser {
    private static final Pattern MAC = Pattern.compile(
            "(?i)(?<![0-9A-F])(?:[0-9A-F]{2}[:-]){5}[0-9A-F]{2}(?![0-9A-F])");
    private static final Pattern NAME_ONLY = Pattern.compile("(?i)^Name\\s*[:=]\\s*(.*)$");
    private static final Pattern STATUS = Pattern.compile("(?i)Status\\s*[:=]\\s*([\\p{Alnum}_-]+)");
    private static final Pattern NAME_BEFORE_ADDRESS = Pattern.compile(
            "(?i)Name\\s*[:=]\\s*(.*?)\\s*Address\\s*[:=]?\\s*$");
    private static final Pattern NETWORK_STATE = Pattern.compile(
            "(?i)state\\s*[:=]?\\s*(DISCONNECTED|CONNECTED|CONNECTING|DISCONNECTING|IDLE|UNKNOWN)");
    private static final Pattern GROUP_FORMED = Pattern.compile(
            "(?i)group[ _]*formed\\s*[:=]?\\s*(true|false|yes|no|1|0)");
    private static final Pattern GROUP_OWNER = Pattern.compile(
            "(?i)(?:is[ _]*group[ _]*owner|group[ _]*owner(?!\\s*(?:ip|address)))"
                    + "\\s*[:=]?\\s*(true|false|yes|no|1|0)");
    private static final Pattern OWNER_IPV4 = Pattern.compile(
            "(?i)group[ _]*owner(?:[ _]*(?:ip[ _]*address|address|ip))?"
                    + "\\s*[:=]?\\s*/?((?:\\d{1,3}\\.){3}\\d{1,3})(?:\\b|/)");
    private static final Pattern P2P_IPV4 = Pattern.compile(
            "(?i)\\binet\\s+((?:\\d{1,3}\\.){3}\\d{1,3})(?:/|\\s)");

    private RootP2pParser() {
    }

    static final class Sync {
        boolean networkKnown;
        boolean networkConnected;
        boolean groupKnown;
        boolean groupFormed;
        boolean isGroupOwner;
        String groupOwnerIpv4;
        String p2pIpv4;
        List<WifiP2pDevice> peers = new ArrayList<>();
    }

    static Sync parseSync(String output) {
        String safe = output == null ? "" : output;
        Sync result = new Sync();
        String network = section(safe, "---NETWORK---", "---CONNECTION---");
        String connection = section(safe, "---CONNECTION---", "---PEERS---");
        String peers = section(safe, "---PEERS---", "---ADDRESSES---");
        String addresses = section(safe, "---ADDRESSES---", null);

        Matcher state = NETWORK_STATE.matcher(network);
        if (state.find()) {
            result.networkKnown = true;
            result.networkConnected = "CONNECTED".equalsIgnoreCase(state.group(1));
        } else if (Pattern.compile("(?i)\\bDISCONNECTED\\b").matcher(network).find()) {
            result.networkKnown = true;
            result.networkConnected = false;
        } else if (Pattern.compile("(?i)\\bCONNECTED\\b").matcher(network).find()) {
            result.networkKnown = true;
            result.networkConnected = true;
        }

        Matcher formed = GROUP_FORMED.matcher(connection);
        if (formed.find()) {
            result.groupKnown = true;
            result.groupFormed = parseBoolean(formed.group(1));
        }
        Matcher owner = GROUP_OWNER.matcher(connection);
        if (owner.find()) result.isGroupOwner = parseBoolean(owner.group(1));

        // Masked values such as 192.168.49.*** deliberately do not match this parser.
        Matcher ownerIp = OWNER_IPV4.matcher(connection);
        if (ownerIp.find() && RootController.isValidIPv4(ownerIp.group(1))) {
            result.groupOwnerIpv4 = ownerIp.group(1);
        }
        Matcher localIp = P2P_IPV4.matcher(addresses);
        if (localIp.find() && RootController.isValidIPv4(localIp.group(1))) {
            result.p2pIpv4 = localIp.group(1);
        }
        result.peers = parsePeers(peers);
        return result;
    }

    /** Supports one-row tables and multi-line Name:/Address:/Status: records. */
    static List<WifiP2pDevice> parsePeers(String output) {
        LinkedHashMap<String, WifiP2pDevice> devices = new LinkedHashMap<>();
        String pendingName = null;
        String pendingMac = null;
        int pendingStatus = WifiP2pDevice.AVAILABLE;
        String[] lines = (output == null ? "" : output).split("\\r?\\n");
        for (String raw : lines) {
            String line = raw.trim();
            if (line.length() == 0 || line.startsWith("---")) continue;
            Matcher macMatcher = MAC.matcher(line);
            boolean hasMac = macMatcher.find();

            Matcher nameOnly = NAME_ONLY.matcher(line);
            if (!hasMac && nameOnly.matches()) {
                if (pendingMac != null) addPeer(devices, pendingMac, pendingName, pendingStatus);
                pendingName = nameOnly.group(1).trim();
                pendingMac = null;
                pendingStatus = WifiP2pDevice.AVAILABLE;
                continue;
            }
            if (!hasMac && (line.regionMatches(true, 0, "Status", 0, 6)) && pendingMac != null) {
                Matcher statusMatcher = STATUS.matcher(line);
                if (statusMatcher.find()) pendingStatus = parseStatus(statusMatcher.group(1));
                continue;
            }
            if (!hasMac) continue; // Headers and command noise are not devices.

            String mac = RootController.normalizeMac(macMatcher.group());
            if (mac == null) continue;
            boolean addressLedRecord = line.regionMatches(true, 0, "Address", 0, 7);
            if (addressLedRecord) {
                if (pendingMac != null) addPeer(devices, pendingMac, pendingName, pendingStatus);
                pendingMac = mac;
                pendingStatus = statusFromLine(line, macMatcher.end());
                if (pendingName == null) pendingName = "";
                continue;
            }

            String name = "";
            String before = line.substring(0, macMatcher.start()).trim();
            Matcher labeledName = NAME_BEFORE_ADDRESS.matcher(before);
            if (labeledName.matches()) {
                name = labeledName.group(1).trim();
            } else if (before.length() > 0) {
                name = before.replaceFirst("(?i)^Peer\\s*[:=]?\\s*", "").trim();
            }
            int status = statusFromLine(line, macMatcher.end());
            addPeer(devices, mac, name, status);
            pendingName = null;
            pendingMac = null;
            pendingStatus = WifiP2pDevice.AVAILABLE;
        }
        if (pendingMac != null) addPeer(devices, pendingMac, pendingName, pendingStatus);
        return new ArrayList<>(devices.values());
    }

    static boolean hasConnectedPeer(List<WifiP2pDevice> devices) {
        if (devices == null) return false;
        for (WifiP2pDevice device : devices) {
            if (device.status == WifiP2pDevice.CONNECTED) return true;
        }
        return false;
    }

    private static void addPeer(Map<String, WifiP2pDevice> devices, String mac, String name, int status) {
        if (mac == null) return;
        WifiP2pDevice device = new WifiP2pDevice();
        device.deviceAddress = mac;
        String clean = name == null ? "" : name.trim();
        device.deviceName = clean.length() == 0 ? "DISC " + mac : clean;
        device.status = status;
        devices.put(mac, device);
    }

    private static int statusFromLine(String line, int afterMac) {
        Matcher labeled = STATUS.matcher(line);
        if (labeled.find()) return parseStatus(labeled.group(1));
        if (afterMac >= 0 && afterMac < line.length()) {
            String[] fields = line.substring(afterMac).trim().split("\\s+");
            for (int i = fields.length - 1; i >= 0; i--) {
                Integer status = tryParseStatus(fields[i]);
                if (status != null) return status;
            }
        }
        return WifiP2pDevice.AVAILABLE;
    }

    private static int parseStatus(String value) {
        Integer parsed = tryParseStatus(value);
        return parsed == null ? WifiP2pDevice.AVAILABLE : parsed;
    }

    private static Integer tryParseStatus(String value) {
        String normalized = value == null ? "" : value.trim().toLowerCase(Locale.US);
        if ("connected".equals(normalized) || "已连接".equals(normalized) || "0".equals(normalized)) {
            return WifiP2pDevice.CONNECTED;
        }
        if ("invited".equals(normalized) || "1".equals(normalized)) return WifiP2pDevice.INVITED;
        if ("failed".equals(normalized) || "2".equals(normalized)) return WifiP2pDevice.FAILED;
        if ("unavailable".equals(normalized) || "4".equals(normalized)) return WifiP2pDevice.UNAVAILABLE;
        if ("available".equals(normalized) || "3".equals(normalized)) return WifiP2pDevice.AVAILABLE;
        return null;
    }

    private static boolean parseBoolean(String value) {
        return "true".equalsIgnoreCase(value) || "yes".equalsIgnoreCase(value) || "1".equals(value);
    }

    private static String section(String text, String startMarker, String endMarker) {
        int start = text.indexOf(startMarker);
        if (start < 0) return "";
        start += startMarker.length();
        int end = endMarker == null ? text.length() : text.indexOf(endMarker, start);
        if (end < start) end = text.length();
        return text.substring(start, end).trim();
    }
}
