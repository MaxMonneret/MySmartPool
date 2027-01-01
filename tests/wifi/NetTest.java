package com.mysmartpool.v3;
import java.util.*; import java.util.concurrent.*;
/** Teste NetLink (le code de l'appli) contre le vrai firmware lancé par serveur_wifi. */
public class NetTest {
    static final LinkedBlockingQueue<String> q = new LinkedBlockingQueue<String>(); static int bad = 0;
    static void ok(boolean c, String m) { System.out.println((c ? "OK     " : "ECHEC  ") + m); if (!c) bad++; }
    static String until(String part, int ms) throws Exception { long e = System.currentTimeMillis() + ms; while (System.currentTimeMillis() < e) { String s = q.poll(200, TimeUnit.MILLISECONDS); if (s != null && s.contains(part)) return s; } return null; }
    static NetLink link(final String found) { return new NetLink(new NetLink.Listener() { public void onState(String s, String d) { q.add("#" + s + ":" + d); } public void onData(String t) { q.add(t); } }, new NetLink.Finder() { public String find() { return found; } }); }
    public static void main(String[] a) throws Exception {
        String k = "00112233445566778899aabbccddeeff"; NetLink n = link(null);
        n.connect("127.0.0.1", 4210, "ffffffffffffffffffffffffffffffff"); ok(until("#disconnected:wifi_cle", 5000) != null, "mauvaise cle refusee");
        n.connect("127.0.0.1", 4210, k); ok(until("#connected", 5000) != null, "connexion Wi-Fi avec la bonne cle");
        n.send("{\"cmd\":\"get_status\"}"); String s = until("\"resp\":\"status\"", 3000); ok(s != null && s.contains("\"fw\":\"3.5\"") && s.contains("\"wifi\":true"), "etat de la carte recu");
        n.send("{\"cmd\":\"get_config\"}"); s = until("\"resp\":\"config\"", 3000); ok(s != null && s.contains("\"ip\":\"127.0.0.1\"") && s.contains(k), "reglages, adresse et cle recus");
        n.send("{\"cmd\":\"live\",\"on\":true}"); ok(until("\"live\":1", 4000) != null, "mesures en direct");
        n.send("{\"cmd\":\"pump\",\"p\":\"chlore\",\"s\":30}"); ok(until("\"resp\":\"pump\",\"status\":\"ok\"", 3000) != null, "pompe commandee en Wi-Fi");
        n.send("{\"cmd\":\"stop\"}"); ok(until("\"resp\":\"stop\"", 3000) != null, "arret des pompes en Wi-Fi");
        q.clear(); Thread.sleep(45000); ok(n.isReady() && until("\"live\":1", 3000) != null, "liaison tenue au-dela de 40 s grace au ping");
        NetLink m = link("127.0.0.1"); m.connect("127.0.0.9x", 4210, k); ok(until("#connected:127.0.0.1", 15000) != null, "adresse changee : carte retrouvee");
        ok(until("#disconnected:wifi_pris", 5000) != null, "le dernier telephone connecte prend la main"); m.disconnect();
        java.net.Socket z = new java.net.Socket("127.0.0.1", 4210); z.getOutputStream().write("{\"cmd\":\"pump\",\"p\":\"chlore\",\"s\":30}\n".getBytes()); z.setSoTimeout(4000); java.io.BufferedReader r = new java.io.BufferedReader(new java.io.InputStreamReader(z.getInputStream())); r.readLine(); ok("{\"auth\":\"no\"}".equals(r.readLine()), "commande sans cle refusee");
        n.connect("127.0.0.1", 4210, k); until("#connected", 5000); System.out.println(bad + " echec(s)"); System.out.flush();
        ok(until("#disconnected:wifi_coupe", 60000) != null, "carte eteinte : coupure signalee"); System.exit(bad);
    }
}
