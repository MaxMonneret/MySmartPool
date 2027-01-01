package com.mysmartpool.v3;

import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothDevice;
import android.bluetooth.BluetoothGatt;
import android.bluetooth.BluetoothGattCallback;
import android.bluetooth.BluetoothGattCharacteristic;
import android.bluetooth.BluetoothGattDescriptor;
import android.bluetooth.BluetoothGattService;
import android.bluetooth.BluetoothManager;
import android.bluetooth.le.BluetoothLeScanner;
import android.bluetooth.le.ScanCallback;
import android.bluetooth.le.ScanFilter;
import android.bluetooth.le.ScanResult;
import android.bluetooth.le.ScanSettings;
import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.UUID;

/**
 * Liaison Bluetooth. Android n'accepte qu'UNE opération GATT à la fois : tout passe
 * par une file, et chaque étape a un délai maximal (MTU compris : certains téléphones
 * Xiaomi ne répondent jamais à la demande de MTU).
 */
class Ble {
    interface Listener {
        void onBleState(String state, String detail);
        void onBleFound(String addr, String name, int rssi);
        void onBleData(String text);
    }
    private static UUID u(String tail) { return UUID.fromString("0fd7a1d0-1f4a-4c6e-9b2a-7e3c5a1b" + tail); }
    private static final UUID SVC = u("0001"), CMD = u("0006"), RESP = u("0007");
    // Module HM-10 (ou AT-09, BT05) branché sur un Arduino Nano classique
    private static final UUID HM_SVC = UUID.fromString("0000ffe0-0000-1000-8000-00805f9b34fb"), HM_CHR = UUID.fromString("0000ffe1-0000-1000-8000-00805f9b34fb");
    private static final int HM_CHUNK = 20;
    private UUID respUuid = RESP; private boolean hm = false;
    private static final UUID CCCD = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb");

    private final Context ctx; private final Listener out;
    private final Handler h = new Handler(Looper.getMainLooper());
    private final BluetoothAdapter adapter;
    private BluetoothLeScanner scanner;
    private BluetoothGatt gatt; private BluetoothGattCharacteristic cmd;
    private final ArrayDeque<byte[]> queue = new ArrayDeque<byte[]>();
    private boolean writing = false, ready = false, mtuDone = false, discovering = false; private int attempt = 0; private volatile boolean readyFlag = false;
    private String address;

    Ble(Context c, Listener l) {
        ctx = c; out = l;
        adapter = ((BluetoothManager) c.getSystemService(Context.BLUETOOTH_SERVICE)).getAdapter();
    }
    boolean isEnabled() { return adapter != null && adapter.isEnabled(); }

    // ---- Recherche ----
    private final Runnable scanEnd = new Runnable() { @Override public void run() { stopScan(); out.onBleState("scan_end", ""); } };
    private final ScanCallback scanCb = new ScanCallback() {
        @Override public void onScanResult(int type, ScanResult r) {
            String n = r.getScanRecord() != null ? r.getScanRecord().getDeviceName() : null;
            boolean nano = r.getScanRecord() != null && r.getScanRecord().getServiceUuids() != null && r.getScanRecord().getServiceUuids().contains(new android.os.ParcelUuid(HM_SVC));
            out.onBleFound(r.getDevice().getAddress(), nano ? "Nano (" + (n == null ? "HM-10" : n.trim()) + ")" : n == null ? "MySmartPool" : n, r.getRssi());
        }
        @Override public void onScanFailed(int code) { out.onBleState("error", "scan " + code); }
    };
    void scan() {
        stopScan();
        scanner = adapter.getBluetoothLeScanner();
        if (scanner == null) { out.onBleState("error", "bluetooth"); return; }
        ArrayList<ScanFilter> f = new ArrayList<ScanFilter>();
        f.add(new ScanFilter.Builder().setServiceUuid(new android.os.ParcelUuid(SVC)).build());
        f.add(new ScanFilter.Builder().setServiceUuid(new android.os.ParcelUuid(HM_SVC)).build());
        try { scanner.startScan(f, new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build(), scanCb); }
        catch (Exception e) { out.onBleState("error", "permission"); return; }
        out.onBleState("scanning", "");
        h.postDelayed(scanEnd, 10000);
    }
    private void stopScan() {
        h.removeCallbacks(scanEnd);
        if (scanner != null) { try { scanner.stopScan(scanCb); } catch (Exception e) { /* Bluetooth coupé */ } scanner = null; }
    }

    // ---- Connexion ----
    void connect(String addr) {
        stopScan(); close(); address = addr; attempt = 0;
        if (!isEnabled()) { out.onBleState("error", "bluetooth"); return; }
        open();
    }
    private void open() {
        attempt++;
        out.onBleState("connecting", "");
        try {
            BluetoothDevice d = adapter.getRemoteDevice(address);
            gatt = d.connectGatt(ctx, false, cb, BluetoothDevice.TRANSPORT_LE);
        } catch (Exception e) { out.onBleState("error", "connexion"); return; }
        arm(connectTimeout, 15000);
    }
    /** Coupe sans prévenir la page : le Wi-Fi prend le relais. */
    void drop() { stopScan(); address = null; close(); }
    void disconnect() { stopScan(); address = null; close(); out.onBleState("disconnected", "user"); }
    private void close() {
        reset();
        disarm(); ready = readyFlag = writing = mtuDone = discovering = false; cmd = null; queue.clear();
        if (gatt != null) { try { gatt.disconnect(); gatt.close(); } catch (Exception e) { /* déjà fermé */ } gatt = null; }
    }
    private void retryOrFail(String why) {
        boolean was = ready; close();
        if (address == null) return;
        if (!was && attempt < 3) { h.postDelayed(new Runnable() { @Override public void run() { if (address != null && gatt == null) open(); } }, 800); return; }
        out.onBleState("disconnected", why);
    }
    private Runnable armed;
    private void arm(Runnable r, long ms) { disarm(); armed = r; h.postDelayed(r, ms); }
    private void disarm() { if (armed != null) h.removeCallbacks(armed); armed = null; }
    private final Runnable connectTimeout = new Runnable() { @Override public void run() { retryOrFail("delai"); } };
    private final Runnable mtuTimeout = new Runnable() { @Override public void run() { discover(); } };
    private final Runnable writeTimeout = new Runnable() { @Override public void run() { retryOrFail("ecriture"); } };

    private void discover() {
        if (discovering || gatt == null) return;
        discovering = true; arm(connectTimeout, 12000);
        if (!gatt.discoverServices()) retryOrFail("services");
    }

    private void ui(Runnable r) { h.post(r); }
    private final BluetoothGattCallback cb = new BluetoothGattCallback() {
        @Override public void onConnectionStateChange(final BluetoothGatt g, final int status, final int st) { ui(new Runnable() { @Override public void run() {
            if (g != gatt) return;
            if (st == BluetoothGatt.STATE_CONNECTED && status == 0) {
                arm(mtuTimeout, 2500);                // sans réponse, on continue avec le MTU par défaut
                if (!gatt.requestMtu(247)) discover();
            } else if (st == BluetoothGatt.STATE_DISCONNECTED || status != 0) retryOrFail("liaison " + status);
        } }); }
        @Override public void onMtuChanged(final BluetoothGatt g, int mtu, int status) { ui(new Runnable() { @Override public void run() { if (g == gatt) discover(); } }); }
        @Override public void onServicesDiscovered(final BluetoothGatt g, final int status) { ui(new Runnable() { @Override public void run() {
            if (g != gatt) return;
            BluetoothGattService s = gatt.getService(SVC); hm = s == null;
            if (hm) s = gatt.getService(HM_SVC);
            respUuid = hm ? HM_CHR : RESP;
            BluetoothGattCharacteristic resp = s == null ? null : s.getCharacteristic(respUuid);
            cmd = s == null ? null : s.getCharacteristic(hm ? HM_CHR : CMD);
            BluetoothGattDescriptor d = resp == null ? null : resp.getDescriptor(CCCD);
            if (cmd == null || d == null) { retryOrFail("profil"); return; }
            gatt.setCharacteristicNotification(resp, true);
            d.setValue(BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE);
            if (!gatt.writeDescriptor(d)) retryOrFail("abonnement");
        } }); }
        @Override public void onDescriptorWrite(final BluetoothGatt g, BluetoothGattDescriptor d, final int status) { ui(new Runnable() { @Override public void run() {
            if (g != gatt) return;
            if (status != 0) { retryOrFail("abonnement"); return; }
            disarm(); ready = readyFlag = true; out.onBleState("connected", address); pump();
        } }); }
        @Override public void onCharacteristicWrite(final BluetoothGatt g, BluetoothGattCharacteristic c, int status) { ui(new Runnable() { @Override public void run() {
            if (g != gatt) return;
            disarm(); writing = false; queue.poll(); pump();
        } }); }
        @Override public void onCharacteristicChanged(final BluetoothGatt g, BluetoothGattCharacteristic c) {
            if (!respUuid.equals(c.getUuid())) return;
            byte[] v = c.getValue(); if (v == null) return;
            final byte[] copy = v.clone();
            ui(new Runnable() { @Override public void run() { if (g == gatt) feed(copy); } });
        }
    };

    // ---- Réception : recolle les messages coupés ----
    private final java.io.ByteArrayOutputStream rx = new java.io.ByteArrayOutputStream(); private long rxAt = 0;
    private int depth = 0; private boolean inStr = false, esc = false;
    private void feed(byte[] v) {
        long now = System.currentTimeMillis();
        if (rx.size() > 0 && now - rxAt > 1500) reset();      // morceau perdu : on repart au message suivant
        rxAt = now;
        for (byte b : v) {
            if (depth == 0 && b != '{') continue;
            rx.write(b);
            if (esc) esc = false;
            else if (inStr) { if (b == '\\') esc = true; else if (b == '"') inStr = false; }
            else if (b == '"') inStr = true;
            else if (b == '{') depth++;
            else if (b == '}' && --depth == 0) {
                try { out.onBleData(rx.toString("UTF-8")); } catch (Exception e) { /* UTF-8 toujours présent */ }
                reset();
            }
        }
        if (rx.size() > 4000) reset();
    }
    private void reset() { rx.reset(); depth = 0; inStr = esc = false; }

    // ---- Envoi ----
    boolean send(final String json) {
        if (!readyFlag) return false;
        h.post(new Runnable() { @Override public void run() {
            if (!ready) return;
            try {
                byte[] b = json.getBytes("UTF-8");
                if (!hm) queue.add(b);        // le HM-10 n'accepte que 20 octets par écriture
                else for (int i = 0; i < b.length; i += HM_CHUNK) queue.add(java.util.Arrays.copyOfRange(b, i, Math.min(b.length, i + HM_CHUNK)));
            } catch (Exception e) { return; }
            pump();
        } });
        return true;
    }
    private void pump() {
        if (!ready || writing || queue.isEmpty()) return;
        writing = true;
        cmd.setValue(queue.peek());
        cmd.setWriteType(hm ? BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE : BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT);
        arm(writeTimeout, 8000);
        if (!gatt.writeCharacteristic(cmd)) {
            disarm(); writing = false;
            h.postDelayed(new Runnable() { @Override public void run() { pump(); } }, 150);
        }
    }
}
