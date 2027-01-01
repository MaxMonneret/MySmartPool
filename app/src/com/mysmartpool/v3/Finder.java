package com.mysmartpool.v3;

import android.content.Context;
import android.net.nsd.NsdManager;
import android.net.nsd.NsdServiceInfo;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

/** Cherche la carte sur le réseau Wi-Fi (service _mysmartpool._tcp) quand la box lui a donné une autre adresse. */
class Finder implements NetLink.Finder {
    private final Context ctx;
    Finder(Context c) { ctx = c; }
    @Override public String find() {
        final NsdManager m = (NsdManager) ctx.getSystemService(Context.NSD_SERVICE);
        if (m == null) return null;
        final CountDownLatch done = new CountDownLatch(1); final String[] found = new String[1]; final boolean[] asked = new boolean[1];
        NsdManager.DiscoveryListener l = new NsdManager.DiscoveryListener() {
            @Override public void onStartDiscoveryFailed(String t, int e) { done.countDown(); }
            @Override public void onStopDiscoveryFailed(String t, int e) { }
            @Override public void onDiscoveryStarted(String t) { }
            @Override public void onDiscoveryStopped(String t) { }
            @Override public void onServiceLost(NsdServiceInfo i) { }
            @Override public void onServiceFound(NsdServiceInfo i) {
                if (asked[0]) return;
                asked[0] = true;
                try { m.resolveService(i, new NsdManager.ResolveListener() {
                    @Override public void onResolveFailed(NsdServiceInfo s, int e) { done.countDown(); }
                    @Override public void onServiceResolved(NsdServiceInfo s) { if (s.getHost() != null) found[0] = s.getHost().getHostAddress(); done.countDown(); }
                }); } catch (Exception e) { done.countDown(); }
            }
        };
        try {
            m.discoverServices("_mysmartpool._tcp", NsdManager.PROTOCOL_DNS_SD, l);
            done.await(6, TimeUnit.SECONDS);
            m.stopServiceDiscovery(l);
        } catch (Exception e) { /* recherche indisponible */ }
        return found[0];
    }
}
