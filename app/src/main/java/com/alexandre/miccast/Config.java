package com.alexandre.miccast;

import android.content.Context;
import android.content.SharedPreferences;

import java.util.ArrayList;
import java.util.List;

/** Dados do servidor guardados no celular. */
final class Config {
    static final int PORTA_PADRAO = 8765;

    private Config() {}

    static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences("config", Context.MODE_PRIVATE);
    }

    static String lan(Context c) { return prefs(c).getString("lan", "").trim(); }
    static String tailscale(Context c) { return prefs(c).getString("tailscale", "").trim(); }
    static int porta(Context c) { return prefs(c).getInt("porta", PORTA_PADRAO); }
    static String token(Context c) { return prefs(c).getString("token", "").trim(); }
    static boolean somNoCelular(Context c) { return prefs(c).getBoolean("som", true); }

    static boolean configurado(Context c) {
        return !token(c).isEmpty() && (!lan(c).isEmpty() || !tailscale(c).isEmpty());
    }

    /** Endereços na ordem de tentativa: o último que funcionou primeiro, depois LAN, depois Tailscale. */
    static List<String> enderecos(Context c) {
        List<String> l = new ArrayList<>();
        String pref = Estado.enderecoBom;
        String lan = lan(c), ts = tailscale(c);
        if (pref != null && (pref.equals(lan) || pref.equals(ts))) l.add(pref);
        if (!lan.isEmpty() && !l.contains(lan)) l.add(lan);
        if (!ts.isEmpty() && !l.contains(ts)) l.add(ts);
        return l;
    }

    static String nomeRede(Context c, String endereco) {
        if (endereco == null) return "";
        if (endereco.equals(lan(c))) return "rede local";
        if (endereco.equals(tailscale(c))) return "Tailscale";
        return endereco;
    }

    /** "host:porta" para URL, com colchetes se for IPv6. */
    static String hostPorta(Context c, String endereco) {
        String h = endereco.contains(":") && !endereco.startsWith("[") ? "[" + endereco + "]" : endereco;
        return h + ":" + porta(c);
    }
}
