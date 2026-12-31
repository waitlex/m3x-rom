package com.m3x.imsnet;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.LinkProperties;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.NetworkRequest;
import android.os.Looper;

public class ImsNetRequest {
    public static void main(String[] args) throws Exception {
        Looper.prepareMainLooper();
        Class<?> at = Class.forName("android.app.ActivityThread");
        java.lang.reflect.Method sm = at.getDeclaredMethod("systemMain");
        sm.setAccessible(true);
        Object thread = sm.invoke(null);
        java.lang.reflect.Method gsc = at.getDeclaredMethod("getSystemContext");
        gsc.setAccessible(true);
        final Context ctx = (Context) gsc.invoke(thread);
        System.out.println("imsnet: ctx=" + ctx);
        final ConnectivityManager cm = (ConnectivityManager) ctx.getSystemService(Context.CONNECTIVITY_SERVICE);
        System.out.println("imsnet: cm=" + cm);
        NetworkRequest req = new NetworkRequest.Builder()
                .addCapability(NetworkCapabilities.NET_CAPABILITY_IMS)
                .addTransportType(NetworkCapabilities.TRANSPORT_CELLULAR)
                .build();
        System.out.println("imsnet: request=" + req);
        ConnectivityManager.NetworkCallback cb = new ConnectivityManager.NetworkCallback() {
            private void dump(String tag, Network n) {
                LinkProperties lp = null;
                try { lp = cm.getLinkProperties(n); } catch (Throwable t) {}
                String iface = (lp != null && lp.getInterfaceName() != null) ? lp.getInterfaceName() : "?";
                StringBuilder addrs = new StringBuilder();
                if (lp != null) {
                    for (android.net.LinkAddress la : lp.getLinkAddresses()) {
                        if (addrs.length() > 0) addrs.append(",");
                        addrs.append(la.getAddress().getHostAddress()).append("/").append(la.getPrefixLength());
                    }
                }
                System.out.println(tag + " " + n + " InterfaceName: " + iface + " Addrs: " + addrs);
                System.out.flush();
            }
            @Override public void onAvailable(Network n) { dump("imsnet: onAvailable", n); }
            @Override public void onLost(Network n) { System.out.println("imsnet: onLost " + n); System.out.flush(); }
            @Override public void onUnavailable() { System.out.println("imsnet: onUnavailable"); System.out.flush(); }
            @Override public void onCapabilitiesChanged(Network n, NetworkCapabilities c) {}
            @Override public void onLinkPropertiesChanged(Network n, LinkProperties lp) { dump("imsnet: lp", n); }
        };
        cm.requestNetwork(req, cb);
        System.out.println("imsnet: requested");
        System.out.flush();
        Looper.loop();
    }
}
