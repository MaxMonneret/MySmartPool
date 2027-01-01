package com.mysmartpool.v3;

import android.app.Activity;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.net.Uri;
import android.os.Build;
import android.os.Bundle;
import android.view.WindowManager;
import android.webkit.JavascriptInterface;
import android.webkit.WebSettings;
import android.webkit.WebView;
import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import org.json.JSONObject;

/** Fenêtre unique : l'interface est en HTML (assets), le Bluetooth et les fichiers en Java. */
public class MainActivity extends Activity implements Ble.Listener {
    private static final int REQ_PERM = 1, REQ_SAVE = 2, REQ_OPEN = 3, REQ_BT = 4;
    private static final int MAX_IMPORT = 40 * 1024 * 1024;
    private WebView web;
    private Ble ble;
    private NetLink net;
    private String pendingSave;

    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        ble = new Ble(this, this);
        net = new NetLink(new NetLink.Listener() {
            @Override public void onState(String state, String detail) {
                try { js("onNetState", new JSONObject().put("state", state).put("detail", detail).toString()); } catch (Exception e) { /* impossible */ }
            }
            @Override public void onData(String text) { js("onBleData", text); }
        }, new Finder(this));
        web = new WebView(this);
        WebSettings s = web.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);
        s.setAllowFileAccess(true);
        s.setTextZoom(100);
        web.addJavascriptInterface(new Bridge(), "Android");
        setContentView(web);
        web.loadUrl("file:///android_asset/index.html");
    }
    @Override protected void onResume() { super.onResume(); web.onResume(); js("onForeground", "true"); }
    @Override protected void onPause() { js("onForeground", "false"); super.onPause(); }
    @Override protected void onDestroy() { net.disconnect(); ble.disconnect(); web.destroy(); super.onDestroy(); }
    @Override public void onBackPressed() {
        web.evaluateJavascript("window.goBack&&goBack()", new android.webkit.ValueCallback<String>() {
            @Override public void onReceiveValue(String v) { if (!"true".equals(v)) moveTaskToBack(true); }
        });
    }

    /** Appelle une fonction de la page ; l'argument est toujours passé comme texte JSON échappé. */
    void js(final String fn, final String arg) {
        runOnUiThread(new Runnable() { @Override public void run() {
            web.evaluateJavascript("window." + fn + "&&" + fn + "(" + JSONObject.quote(arg) + ")", null);
        } });
    }
    @Override public void onBleState(String state, String detail) {
        try { js("onBleState", new JSONObject().put("state", state).put("detail", detail).toString()); } catch (Exception e) { /* impossible */ }
    }
    @Override public void onBleFound(String addr, String name, int rssi) {
        try { js("onBleFound", new JSONObject().put("addr", addr).put("name", name).put("rssi", rssi).toString()); } catch (Exception e) { /* impossible */ }
    }
    @Override public void onBleData(String text) { js("onBleData", text); }

    private String[] neededPermissions() {
        return Build.VERSION.SDK_INT >= 31
            ? new String[] { "android.permission.BLUETOOTH_SCAN", "android.permission.BLUETOOTH_CONNECT" }
            : new String[] { "android.permission.ACCESS_FINE_LOCATION" };
    }
    private boolean askPermissions() {     // true si tout est déjà accordé
        ArrayList<String> miss = new ArrayList<String>();
        for (String p : neededPermissions()) if (checkSelfPermission(p) != PackageManager.PERMISSION_GRANTED) miss.add(p);
        if (miss.isEmpty()) return true;
        requestPermissions(miss.toArray(new String[0]), REQ_PERM);
        return false;
    }
    private void startScan() {
        if (!askPermissions()) return;
        if (!ble.isEnabled()) { startActivityForResult(new Intent("android.bluetooth.adapter.action.REQUEST_ENABLE"), REQ_BT); return; }
        ble.scan();
    }
    @Override public void onRequestPermissionsResult(int req, String[] perms, int[] res) {
        boolean ok = res.length > 0;
        for (int r : res) ok &= r == PackageManager.PERMISSION_GRANTED;
        if (ok) startScan(); else onBleState("error", "permission");
    }
    @Override protected void onActivityResult(int req, int result, Intent data) {
        if (req == REQ_BT) { if (result == RESULT_OK) startScan(); else onBleState("error", "bluetooth"); return; }
        if (result != RESULT_OK || data == null || data.getData() == null) return;
        final Uri uri = data.getData();
        try {
            if (req == REQ_SAVE && pendingSave != null) {
                OutputStream o = getContentResolver().openOutputStream(uri, "w");
                o.write(pendingSave.getBytes("UTF-8")); o.close(); pendingSave = null;
                js("onFile", "saved");
            } else if (req == REQ_OPEN) {
                InputStream in = getContentResolver().openInputStream(uri);
                byte[] b = readAll(in);
                // Transmis en base64 : la page reconnaît le CSV ou les anciens fichiers .dat
                js("onImport", android.util.Base64.encodeToString(b, android.util.Base64.NO_WRAP));
            }
        } catch (Exception e) { js("onFile", "error"); }
    }
    private static byte[] readAll(InputStream in) throws java.io.IOException {
        ByteArrayOutputStream o = new ByteArrayOutputStream(); byte[] b = new byte[16384]; int n;
        while ((n = in.read(b)) > 0) { o.write(b, 0, n); if (o.size() > MAX_IMPORT) throw new java.io.IOException("trop gros"); }
        in.close(); return o.toByteArray();
    }

    private File history() { return new File(getFilesDir(), "history.csv"); }

    /** Fonctions appelées par la page. */
    class Bridge {
        @JavascriptInterface public void scan() { runOnUiThread(new Runnable() { @Override public void run() { startScan(); } }); }
        @JavascriptInterface public void connect(final String addr) { runOnUiThread(new Runnable() { @Override public void run() { net.disconnect(); if (askPermissions()) ble.connect(addr); } }); }
        @JavascriptInterface public void disconnect() { runOnUiThread(new Runnable() { @Override public void run() { net.disconnect(); ble.disconnect(); } }); }
        @JavascriptInterface public void connectWifi(final String host, final int port, final String key) { runOnUiThread(new Runnable() { @Override public void run() { ble.drop(); net.connect(host, port, key); } }); }
        @JavascriptInterface public boolean send(String json) { return net.isReady() ? net.send(json) : ble.send(json); }
        @JavascriptInterface public synchronized boolean appendHistory(String lines) {
            try { FileOutputStream o = new FileOutputStream(history(), true); o.write(lines.getBytes("UTF-8")); o.getFD().sync(); o.close(); return true; }
            catch (Exception e) { return false; }
        }
        @JavascriptInterface public synchronized String readHistory() {
            try { return new String(readAll(new FileInputStream(history())), "UTF-8"); } catch (Exception e) { return ""; }
        }
        @JavascriptInterface public void saveFile(final String name, final String text) { runOnUiThread(new Runnable() { @Override public void run() {
            pendingSave = text;
            Intent i = new Intent(Intent.ACTION_CREATE_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("text/csv").putExtra(Intent.EXTRA_TITLE, name);
            try { startActivityForResult(i, REQ_SAVE); } catch (Exception e) { js("onFile", "error"); }
        } }); }
        @JavascriptInterface public void openFile() { runOnUiThread(new Runnable() { @Override public void run() {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
            try { startActivityForResult(i, REQ_OPEN); } catch (Exception e) { js("onFile", "error"); }
        } }); }
        /** Ouvre le canal dans l'appli ntfy (ce qui abonne le téléphone), ou sa page du Play Store si elle manque. */
        @JavascriptInterface public void openNtfy(final String topic) { runOnUiThread(new Runnable() { @Override public void run() {
            if (!topic.matches("[A-Za-z0-9_-]{1,64}")) return;
            try { startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse("ntfy://ntfy.sh/" + topic + "?display=MySmartPool"))); }
            catch (Exception e) {
                try { startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse("https://play.google.com/store/apps/details?id=io.heckel.ntfy"))); js("onNtfyMissing", ""); } catch (Exception x) { /* aucun navigateur */ }
            }
        } }); }
        @JavascriptInterface public void keepScreenOn(final boolean on) { runOnUiThread(new Runnable() { @Override public void run() {
            if (on) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON); else getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        } }); }
    }
}
