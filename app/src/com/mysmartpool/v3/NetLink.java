package com.mysmartpool.v3;

import java.io.BufferedReader;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.security.MessageDigest;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.TimeUnit;

/**
 * Liaison Wi-Fi avec la carte : les mêmes messages JSON que le Bluetooth, un par ligne.
 * Java pur, sans Android, pour pouvoir être testé sur PC contre le vrai firmware.
 */
class NetLink {
    interface Listener { void onState(String state, String detail); void onData(String text); }
    /** Retrouve la carte si son adresse a changé ; retourne "adresse" ou null. */
    interface Finder { String find(); }

    private final Listener out; private final Finder finder;
    private volatile Session cur;

    NetLink(Listener l, Finder f) { out = l; finder = f; }
    boolean isReady() { Session s = cur; return s != null && s.ready; }

    synchronized void connect(String host, int port, String key) {
        disconnect(); Session s = new Session(host, port, key); cur = s; out.onState("connecting", ""); s.start();
    }
    synchronized void disconnect() { Session s = cur; cur = null; if (s != null) s.close(); }
    boolean send(String json) { Session s = cur; return s != null && s.ready && s.write(json); }

    static String sha256(String t) throws Exception {
        StringBuilder b = new StringBuilder();
        for (byte x : MessageDigest.getInstance("SHA-256").digest(t.getBytes("UTF-8"))) b.append(String.format("%02x", x & 255));
        return b.toString();
    }

    private class Session extends Thread {
        final String host, key; final int port; volatile boolean ready = false, closed = false;
        volatile Socket sock; final ScheduledExecutorService tx = Executors.newSingleThreadScheduledExecutor();
        Session(String h, int p, String k) { host = h; port = p; key = k; setDaemon(true); }

        private Socket open(String h) {
            Socket s = new Socket();
            try { sock = s; s.connect(new InetSocketAddress(h, port), 3000); s.setTcpNoDelay(true); s.setSoTimeout(25000); return s; }
            catch (Exception e) { try { s.close(); } catch (Exception x) { /* déjà fermé */ } return null; }
        }
        @Override public void run() {
            String why = "wifi_introuvable";
            try {
                Socket s = host.length() > 0 ? open(host) : null; String at = host;
                if (s == null && !closed) { at = finder.find(); if (at != null && !closed) s = open(at); }
                if (s != null && !closed) {
                    why = "wifi_coupe";
                    BufferedReader in = new BufferedReader(new InputStreamReader(s.getInputStream(), "UTF-8"));
                    String hello = in.readLine(); int i = hello == null ? -1 : hello.indexOf("\"nonce\":\"");
                    if (i < 0) throw new Exception("carte inconnue");
                    String nonce = hello.substring(i + 9, hello.indexOf('"', i + 9));
                    raw(s, "{\"auth\":\"" + sha256(key + nonce) + "\"}");
                    String r = in.readLine();
                    if (r == null || !r.contains("\"ok\"")) { why = "wifi_cle"; throw new Exception("refus"); }
                    ready = true; if (cur == this) out.onState("connected", at);
                    tx.scheduleWithFixedDelay(new Runnable() { @Override public void run() { push("{\"cmd\":\"ping\"}"); } }, 10, 10, TimeUnit.SECONDS);
                    String l;
                    while ((l = in.readLine()) != null) if (l.equals("{\"auth\":\"pris\"}")) { why = "wifi_pris"; break; } else if (cur == this && !l.startsWith("{\"resp\":\"ping\"")) out.onData(l);
                }
            } catch (Exception e) { /* coupure : signalée ci-dessous */ }
            boolean told = closed || cur != this; close();
            if (!told) out.onState("disconnected", why);
        }
        private void raw(Socket s, String t) throws Exception { OutputStream o = s.getOutputStream(); o.write((t + "\n").getBytes("UTF-8")); o.flush(); }
        private void push(String t) { try { raw(sock, t); } catch (Exception e) { shut(); } }
        boolean write(final String t) { try { tx.execute(new Runnable() { @Override public void run() { push(t); } }); return true; } catch (Exception e) { return false; } }
        private void shut() { Socket s = sock; if (s != null) try { s.close(); } catch (Exception e) { /* déjà fermé */ } }
        void close() { closed = true; ready = false; tx.shutdownNow(); new Thread(new Runnable() { @Override public void run() { shut(); } }).start(); }
    }
}
