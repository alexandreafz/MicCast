package com.alexandre.miccast;

import android.content.Context;

import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;

/** Pedidos curtos ao servidor (status, volume, mudo). Chamar fora da thread principal. */
final class Api {
    private Api() {}

    static final class ErroToken extends IOException {
        ErroToken() { super("token errado"); }
    }

    static JSONObject status(Context c) throws IOException {
        return pedir(c, "GET", "/status");
    }

    static JSONObject volume(Context c, int v) throws IOException {
        return pedir(c, "POST", "/volume?v=" + v);
    }

    static JSONObject mudo(Context c, boolean m) throws IOException {
        return pedir(c, "POST", "/mudo?v=" + (m ? 1 : 0));
    }

    /** Tenta cada endereço (último bom primeiro). */
    static JSONObject pedir(Context c, String metodo, String caminho) throws IOException {
        IOException ultimo = new IOException(c.getString(R.string.servidor_nao_configurado));
        for (String e : Config.enderecos(c)) {
            try {
                JSONObject j = pedirEm(c, e, metodo, caminho, 2500);
                Estado.enderecoBom = e;
                return j;
            } catch (ErroToken t) {
                throw t;
            } catch (IOException x) {
                ultimo = x;
            }
        }
        throw ultimo;
    }

    static JSONObject pedirEm(Context c, String endereco, String metodo, String caminho, int prazo)
            throws IOException {
        return pedirEm(c, endereco, Config.porta(c), Config.token(c), metodo, caminho, prazo);
    }

    static JSONObject pedirEm(Context c, String endereco, int porta, String token, String metodo, String caminho, int prazo)
            throws IOException {
        URL url = new URL("http://" + Config.hostPorta(endereco, porta) + caminho);
        HttpURLConnection h = (HttpURLConnection) url.openConnection();
        try {
            h.setConnectTimeout(prazo);
            h.setReadTimeout(prazo + 2000);
            h.setRequestMethod(metodo);
            h.setRequestProperty("X-Token", token);
            h.setUseCaches(false);
            if ("POST".equals(metodo)) {
                h.setDoOutput(true);
                h.setFixedLengthStreamingMode(0);
            }
            int codigo = h.getResponseCode();
            if (codigo == 401) throw new ErroToken();
            InputStream in = codigo < 400 ? h.getInputStream() : h.getErrorStream();
            String corpo = ler(in);
            if (codigo >= 400) throw new IOException(c.getString(R.string.erro_http, codigo) + ": " + corpo);
            return new JSONObject(corpo);
        } catch (org.json.JSONException j) {
            throw new IOException(c.getString(R.string.resposta_invalida));
        } finally {
            h.disconnect();
        }
    }

    private static String ler(InputStream in) throws IOException {
        if (in == null) return "";
        ByteArrayOutputStream b = new ByteArrayOutputStream();
        byte[] buf = new byte[4096];
        int n;
        while ((n = in.read(buf)) > 0) b.write(buf, 0, n);
        in.close();
        return b.toString(StandardCharsets.UTF_8.name());
    }
}
