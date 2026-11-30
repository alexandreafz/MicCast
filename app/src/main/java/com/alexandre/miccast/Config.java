package com.alexandre.miccast;

import android.content.Context;
import android.content.SharedPreferences;

import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

import java.util.ArrayList;
import java.util.List;

/** Perfis de servidor (um por computador) e opções guardadas no celular. */
final class Config {
    static final int PORTA_PADRAO = 8765;

    private Config() {}

    static final class Perfil {
        long id;
        String nome = "", lan = "", tailscale = "", token = "";
        int porta = PORTA_PADRAO;

        JSONObject json() throws JSONException {
            return new JSONObject().put("id", id).put("nome", nome).put("lan", lan)
                    .put("tailscale", tailscale).put("porta", porta).put("token", token);
        }

        static Perfil de(JSONObject j) {
            Perfil p = new Perfil();
            p.id = j.optLong("id");
            p.nome = j.optString("nome");
            p.lan = j.optString("lan");
            p.tailscale = j.optString("tailscale");
            p.porta = j.optInt("porta", PORTA_PADRAO);
            p.token = j.optString("token");
            return p;
        }

        boolean completo() {
            return !token.isEmpty() && (!lan.isEmpty() || !tailscale.isEmpty());
        }

        @Override
        public String toString() { return nome.isEmpty() ? "—" : nome; }
    }

    static SharedPreferences prefs(Context c) {
        return c.getSharedPreferences("config", Context.MODE_PRIVATE);
    }

    // ---------------------------------------------------------------- perfis

    static List<Perfil> perfis(Context c) {
        SharedPreferences p = prefs(c);
        migrar(c, p);
        List<Perfil> l = new ArrayList<>();
        try {
            JSONArray a = new JSONArray(p.getString("perfis", "[]"));
            for (int i = 0; i < a.length(); i++) l.add(Perfil.de(a.getJSONObject(i)));
        } catch (JSONException ignored) {
        }
        return l;
    }

    static void salvarPerfis(Context c, List<Perfil> l) {
        JSONArray a = new JSONArray();
        try {
            for (Perfil p : l) a.put(p.json());
        } catch (JSONException ignored) {
        }
        prefs(c).edit().putString("perfis", a.toString()).apply();
    }

    static Perfil ativo(Context c) {
        List<Perfil> l = perfis(c);
        long id = prefs(c).getLong("ativo", -1);
        for (Perfil p : l) if (p.id == id) return p;
        return l.isEmpty() ? null : l.get(0);
    }

    static void definirAtivo(Context c, long id) {
        prefs(c).edit().putLong("ativo", id).apply();
        Estado.enderecoBom = null;
    }

    /** Versão 1.0 guardava um servidor só: vira o perfil "Servidor 1". */
    private static void migrar(Context c, SharedPreferences p) {
        if (p.contains("perfis") || !p.contains("token")) return;
        Perfil x = new Perfil();
        x.id = System.currentTimeMillis();
        x.nome = c.getString(R.string.servidor_1);
        x.lan = p.getString("lan", "");
        x.tailscale = p.getString("tailscale", "");
        x.porta = p.getInt("porta", PORTA_PADRAO);
        x.token = p.getString("token", "");
        JSONArray a = new JSONArray();
        try {
            a.put(x.json());
        } catch (JSONException ignored) {
        }
        p.edit().putString("perfis", a.toString()).putLong("ativo", x.id)
                .remove("lan").remove("tailscale").remove("porta").remove("token").apply();
    }

    // ---------------------------------------------------------------- perfil ativo

    static String nomeServidor(Context c) { Perfil p = ativo(c); return p == null ? "" : p.toString(); }
    static String lan(Context c) { Perfil p = ativo(c); return p == null ? "" : p.lan.trim(); }
    static String tailscale(Context c) { Perfil p = ativo(c); return p == null ? "" : p.tailscale.trim(); }
    static int porta(Context c) { Perfil p = ativo(c); return p == null ? PORTA_PADRAO : p.porta; }
    static String token(Context c) { Perfil p = ativo(c); return p == null ? "" : p.token.trim(); }

    static boolean configurado(Context c) {
        Perfil p = ativo(c);
        return p != null && p.completo();
    }

    // ---------------------------------------------------------------- opções

    static boolean somNoCelular(Context c) { return prefs(c).getBoolean("som", true); }
    /** Filtro de ruído grave: índice em Filtro.CORTES (0 = desligado). */
    static int nivelFiltro(Context c) {
        int n = prefs(c).getInt("filtro", 0);
        return n >= 0 && n < Filtro.CORTES.length ? n : 0;
    }
    /** Redutor de chiado: índice em RedutorChiado.NOMES (0 = desligado). */
    static int nivelRedutor(Context c) {
        int n = prefs(c).getInt("redutor", 0);
        return n >= 0 && n < RedutorChiado.NOMES.length ? n : 0;
    }
    /** Formato da gravação: 0 = WAV (padrão), 1 = Opus. */
    static int formatoGravacao(Context c) { return prefs(c).getInt("formato", 0) == 1 ? 1 : 0; }
    /** Ao tocar em Ouvir: tirar o mudo do microfone do computador. */
    static boolean desmutarAoOuvir(Context c) { return prefs(c).getBoolean("desmutar", true); }
    /** Ao tocar em Ouvir: começar com a potência em 0%. */
    static boolean zerarAoOuvir(Context c) { return prefs(c).getBoolean("zerar", true); }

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
        if (endereco.equals(lan(c))) return c.getString(R.string.rede_local);
        if (endereco.equals(tailscale(c))) return "Tailscale";
        return endereco;
    }

    /** "host:porta" para URL, com colchetes se for IPv6. */
    static String hostPorta(Context c, String endereco) {
        return hostPorta(endereco, porta(c));
    }

    static String hostPorta(String endereco, int porta) {
        String h = endereco.contains(":") && !endereco.startsWith("[") ? "[" + endereco + "]" : endereco;
        return h + ":" + porta;
    }
}
