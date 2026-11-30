package com.alexandre.miccast;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.net.Uri;
import android.content.pm.PackageManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.InputType;
import android.view.Menu;
import android.view.MenuItem;
import android.view.View;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.AdapterView;
import android.widget.ArrayAdapter;
import android.widget.SeekBar;
import android.widget.Spinner;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.Toast;

import org.json.JSONObject;

import java.io.IOException;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

public class MainActivity extends Activity {
    private TextView estado, potencia, fonte, tempo, ultima;
    private ProgressBar nivel;
    private Button ouvir, gravar;
    private SeekBar volume;
    private CheckBox mudo;
    private Switch som;
    private Spinner servidor;
    private List<Config.Perfil> listaPerfis;
    private boolean preenchendoLista;

    private final Handler h = new Handler(Looper.getMainLooper());
    private final ExecutorService exec = Executors.newSingleThreadExecutor();
    private volatile boolean pedindo;
    private boolean arrastando;
    private int volumeMax = 150;
    private long ultimoStatus;
    private float nivelMostrado;
    private boolean visivel;

    private final Runnable tique = new Runnable() {
        @Override
        public void run() {
            atualizarTela();
            if (System.currentTimeMillis() - ultimoStatus > 3000) lerStatus();
            if (visivel) h.postDelayed(this, 200);
        }
    };

    @Override
    protected void onCreate(Bundle b) {
        super.onCreate(b);
        setContentView(R.layout.principal);
        estado = findViewById(R.id.estado);
        nivel = findViewById(R.id.nivel);
        ouvir = findViewById(R.id.ouvir);
        som = findViewById(R.id.som);
        potencia = findViewById(R.id.potencia);
        volume = findViewById(R.id.volume);
        mudo = findViewById(R.id.mudo);
        fonte = findViewById(R.id.fonte);
        gravar = findViewById(R.id.gravar);
        tempo = findViewById(R.id.tempo);
        ultima = findViewById(R.id.ultima);

        servidor = findViewById(R.id.servidor);
        servidor.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> a, View v, int pos, long id) {
                if (preenchendoLista || listaPerfis == null || pos >= listaPerfis.size()) return;
                Config.Perfil p = listaPerfis.get(pos);
                Config.Perfil atual = Config.ativo(MainActivity.this);
                if (atual != null && atual.id == p.id) return;
                trocarPara(p);
            }

            @Override
            public void onNothingSelected(AdapterView<?> a) {}
        });
        findViewById(R.id.servidores).setOnClickListener(v -> gerenciarServidores());

        CheckBox desmutar = findViewById(R.id.desmutar), zerar = findViewById(R.id.zerar);
        desmutar.setChecked(Config.desmutarAoOuvir(this));
        zerar.setChecked(Config.zerarAoOuvir(this));
        desmutar.setOnCheckedChangeListener((v, on) -> Config.prefs(this).edit().putBoolean("desmutar", on).apply());
        zerar.setOnCheckedChangeListener((v, on) -> Config.prefs(this).edit().putBoolean("zerar", on).apply());

        Spinner filtro = findViewById(R.id.filtro);
        ArrayAdapter<String> adFiltro = new ArrayAdapter<>(this, android.R.layout.simple_spinner_item,
                getResources().getStringArray(R.array.filtro_niveis));
        adFiltro.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        filtro.setAdapter(adFiltro);
        filtro.setSelection(Config.nivelFiltro(this), false);
        filtro.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> a, View v, int pos, long id) {
                Config.prefs(MainActivity.this).edit().putInt("filtro", pos).apply();
            }

            @Override
            public void onNothingSelected(AdapterView<?> a) {}
        });

        Spinner formato = findViewById(R.id.formato);
        ArrayAdapter<String> adFmt = new ArrayAdapter<>(this, android.R.layout.simple_spinner_item,
                getResources().getStringArray(R.array.formatos));
        adFmt.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        formato.setAdapter(adFmt);
        formato.setSelection(Config.formatoGravacao(this), false);
        formato.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> a, View v, int pos, long id) {
                Config.prefs(MainActivity.this).edit().putInt("formato", pos).apply();
            }

            @Override
            public void onNothingSelected(AdapterView<?> a) {}
        });

        Spinner redutor = findViewById(R.id.redutor);
        ArrayAdapter<String> adRed = new ArrayAdapter<>(this, android.R.layout.simple_spinner_item,
                getResources().getStringArray(R.array.redutor_niveis));
        adRed.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        redutor.setAdapter(adRed);
        redutor.setSelection(Config.nivelRedutor(this), false);
        redutor.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener() {
            @Override
            public void onItemSelected(AdapterView<?> a, View v, int pos, long id) {
                Config.prefs(MainActivity.this).edit().putInt("redutor", pos).apply();
            }

            @Override
            public void onNothingSelected(AdapterView<?> a) {}
        });

        som.setChecked(Config.somNoCelular(this));
        som.setOnCheckedChangeListener((v, on) -> Config.prefs(this).edit().putBoolean("som", on).apply());

        ouvir.setOnClickListener(v -> {
            if (Estado.rodando) {
                AudioService.enviar(this, AudioService.PARAR);
            } else if (precisaConfigurar()) {
                AudioService.enviar(this, AudioService.OUVIR);
            }
        });
        gravar.setOnClickListener(v -> {
            if (Estado.querGravar) {
                AudioService.enviar(this, AudioService.PARAR_GRAVACAO);
            } else if (precisaConfigurar()) {
                AudioService.enviar(this, AudioService.GRAVAR);
            }
        });

        volume.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar s, int p, boolean user) {
                if (user) potencia.setText(textoPotencia(p));
            }

            @Override
            public void onStartTrackingTouch(SeekBar s) { arrastando = true; }

            @Override
            public void onStopTrackingTouch(SeekBar s) {
                arrastando = false;
                mandarVolume(s.getProgress());
            }
        });
        findViewById(R.id.menos).setOnClickListener(v -> mandarVolume(Math.max(0, volume.getProgress() - 5)));
        findViewById(R.id.mais).setOnClickListener(v -> mandarVolume(Math.min(volumeMax, volume.getProgress() + 5)));
        mudo.setOnClickListener(v -> {
            boolean m = mudo.isChecked();
            comando(() -> Api.mudo(this, m));
        });
        ultima.setOnClickListener(v -> abrirUltima());

        if (Build.VERSION.SDK_INT >= 33
                && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS}, 1);
        }
        preencherServidores();
        if (Config.perfis(this).isEmpty()) editarPerfil(null);
    }

    @Override
    protected void onResume() {
        super.onResume();
        visivel = true;
        ultimoStatus = 0;
        h.post(tique);
    }

    @Override
    protected void onPause() {
        visivel = false;
        h.removeCallbacks(tique);
        super.onPause();
    }

    @Override
    protected void onDestroy() {
        exec.shutdownNow();
        super.onDestroy();
    }

    private boolean precisaConfigurar() {
        if (Config.configurado(this)) return true;
        Config.Perfil p = Config.ativo(this);
        if (p == null) editarPerfil(null);
        else editarPerfil(p);
        return false;
    }

    // ---------------------------------------------------------------- tela

    private void atualizarTela() {
        estado.setText(Estado.rodando ? Estado.mensagem : getString(R.string.parado));
        float n = Estado.conectado ? Estado.nivel : 0;
        nivelMostrado = Math.max(n, nivelMostrado * 0.8f);   // cai devagar, fácil de ler
        nivel.setProgress(Math.round(nivelMostrado * 100));
        ouvir.setText(Estado.rodando ? R.string.parar : R.string.ouvir);
        gravar.setText(Estado.querGravar ? R.string.parar_gravacao : R.string.gravar);
        if (Estado.querGravar) {
            long s = (System.currentTimeMillis() - Estado.inicioGravacao) / 1000;
            String t = String.format(Locale.US, "%02d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
            double mb = Estado.bytesGravados / 1048576.0;
            tempo.setText(Estado.conectado ? String.format(Locale.US, getString(R.string.tempo_gravando), t, mb)
                    : getString(R.string.tempo_aguardando, t));
            tempo.setVisibility(View.VISIBLE);
        } else {
            tempo.setVisibility(View.GONE);
        }
        String u = Estado.ultimaGravacao;
        ultima.setText(u == null ? getString(R.string.gravacoes_em, Gravador.pasta())
                : getString(R.string.ultima_gravacao, u, Gravador.pasta()));
    }

    private String textoPotencia(int v) {
        return getString(v > 100 ? R.string.potencia_amplificada : R.string.potencia_fmt, v);
    }

    private void mostrarStatus(JSONObject j) {
        volumeMax = j.optInt("volumeMax", 150);
        volume.setMax(volumeMax);
        int v = j.optInt("volume", -1);
        if (!arrastando && v >= 0) {
            volume.setProgress(v);
            potencia.setText(textoPotencia(v));
        }
        volume.setEnabled(true);
        mudo.setEnabled(true);
        mudo.setChecked(j.optBoolean("mudo"));
        fonte.setText(getString(R.string.fonte_info, j.optString("fonte"), j.optInt("taxa"),
                getString(j.optInt("canais") == 2 ? R.string.estereo : R.string.mono),
                Config.nomeRede(this, Estado.enderecoBom)));
    }

    private void semServidor(String erro) {
        volume.setEnabled(false);
        mudo.setEnabled(false);
        potencia.setText(R.string.potencia_vazia);
        fonte.setText(getString(R.string.servidor_inacessivel, erro));
    }

    // ---------------------------------------------------------------- servidor

    private void lerStatus() {
        if (pedindo || !Config.configurado(this)) return;
        ultimoStatus = System.currentTimeMillis();
        comando(() -> Api.status(this));
    }

    private void mandarVolume(int v) {
        volume.setProgress(v);
        potencia.setText(textoPotencia(v));
        comando(() -> Api.volume(this, v));
    }

    private interface Pedido {
        JSONObject fazer() throws IOException;
    }

    private void comando(Pedido p) {
        pedindo = true;
        exec.execute(() -> {
            try {
                JSONObject j = p.fazer();
                h.post(() -> mostrarStatus(j));
            } catch (IOException e) {
                String m = AudioService.motivo(this, e);
                h.post(() -> semServidor(m));
            } finally {
                pedindo = false;
                ultimoStatus = System.currentTimeMillis();
            }
        });
    }

    // ---------------------------------------------------------------- menu

    @Override
    public boolean onCreateOptionsMenu(Menu m) {
        getMenuInflater().inflate(R.menu.principal, m);
        return true;
    }

    @Override
    public boolean onOptionsItemSelected(MenuItem i) {
        if (i.getItemId() == R.id.m_config) {
            gerenciarServidores();
            return true;
        }
        if (i.getItemId() == R.id.m_gravacoes) {
            new AlertDialog.Builder(this)
                    .setTitle(R.string.gravacoes_titulo)
                    .setMessage(getString(R.string.gravacoes_msg, Gravador.pasta()))
                    .setPositiveButton(R.string.ok, null).show();
            return true;
        }
        if (i.getItemId() == R.id.m_sobre) {
            mostrarSobre();
            return true;
        }
        return super.onOptionsItemSelected(i);
    }

    /** "Sobre": versão, autor, licença e página do projeto (com o texto completo da licença MIT). */
    private void mostrarSobre() {
        String versao = "";
        try {
            versao = getPackageManager().getPackageInfo(getPackageName(), 0).versionName;
        } catch (PackageManager.NameNotFoundException ignorada) {
        }
        new AlertDialog.Builder(this)
                .setTitle("MicCast " + versao)
                .setMessage(getString(R.string.sobre_texto, SITE))
                .setPositiveButton(R.string.ok, null)
                .setNeutralButton(R.string.sobre_licenca, (d, w) -> new AlertDialog.Builder(this)
                        .setTitle(R.string.sobre_licenca)
                        .setMessage(LICENCA)
                        .setPositiveButton(R.string.ok, null).show())
                .setNegativeButton(R.string.sobre_pagina, (d, w) -> {
                    try {
                        startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse(SITE)));
                    } catch (Exception e) {
                        Toast.makeText(this, SITE, Toast.LENGTH_LONG).show();
                    }
                })
                .show();
    }

    private static final String SITE = "https://github.com/alexandreafz/MicCast";

    private static final String LICENCA = "MIT License\n\n"
            + "Copyright (c) 2026 Alexandre Ferreira (https://github.com/alexandreafz/alexandreafz)\n\n"
            + "Permission is hereby granted, free of charge, to any person obtaining a copy of this software and "
            + "associated documentation files (the \"Software\"), to deal in the Software without restriction, including "
            + "without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell "
            + "copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the "
            + "following conditions:\n\n"
            + "The above copyright notice and this permission notice shall be included in all copies or substantial "
            + "portions of the Software.\n\n"
            + "THE SOFTWARE IS PROVIDED \"AS IS\", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT "
            + "LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO "
            + "EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER "
            + "IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR "
            + "THE USE OR OTHER DEALINGS IN THE SOFTWARE.";

    private void abrirUltima() {
        if (Estado.uriUltimaGravacao == null) return;
        try {
            startActivity(new Intent(Intent.ACTION_VIEW)
                    .setDataAndType(Estado.uriUltimaGravacao,
                            Estado.ultimaGravacao != null && Estado.ultimaGravacao.endsWith(".ogg") ? "audio/ogg" : "audio/x-wav")
                    .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION));
        } catch (Exception e) {
            Toast.makeText(this, R.string.nenhum_app, Toast.LENGTH_SHORT).show();
        }
    }

    // ---------------------------------------------------------------- servidores

    private void preencherServidores() {
        preenchendoLista = true;
        listaPerfis = Config.perfis(this);
        ArrayAdapter<Config.Perfil> ad = new ArrayAdapter<>(this, android.R.layout.simple_spinner_item, listaPerfis);
        ad.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);
        servidor.setAdapter(ad);
        Config.Perfil a = Config.ativo(this);
        for (int i = 0; i < listaPerfis.size(); i++)
            if (a != null && listaPerfis.get(i).id == a.id) servidor.setSelection(i, false);
        preenchendoLista = false;
    }

    private void trocarPara(Config.Perfil p) {
        Config.definirAtivo(this, p.id);
        ultimoStatus = 0;
        semServidor(getString(R.string.conectando_a, p.toString()));
        if (Estado.rodando) AudioService.enviar(this, AudioService.TROCAR);
        Toast.makeText(this, getString(R.string.servidor_toast, p.toString()), Toast.LENGTH_SHORT).show();
    }

    private void gerenciarServidores() {
        List<Config.Perfil> l = Config.perfis(this);
        String[] nomes = new String[l.size()];
        Config.Perfil a = Config.ativo(this);
        for (int i = 0; i < l.size(); i++) {
            Config.Perfil p = l.get(i);
            String end = p.lan.isEmpty() ? p.tailscale : p.lan;
            nomes[i] = (a != null && a.id == p.id ? "● " : "") + p + "  (" + end + ")";
        }
        new AlertDialog.Builder(this)
                .setTitle(l.isEmpty() ? R.string.nenhum_servidor : R.string.servidores_tocar)
                .setItems(nomes, (d, w) -> editarPerfil(l.get(w)))
                .setPositiveButton(R.string.novo_servidor_botao, (d, w) -> editarPerfil(null))
                .setNegativeButton(R.string.fechar, null)
                .show();
    }

    private EditText campo(LinearLayout l, String rotulo, String valor, String dica, int tipo) {
        TextView t = new TextView(this);
        t.setText(rotulo);
        t.setPadding(0, 24, 0, 0);
        l.addView(t);
        EditText e = new EditText(this);
        e.setText(valor);
        e.setHint(dica);
        e.setInputType(tipo);
        e.setSingleLine(true);
        l.addView(e);
        return e;
    }

    /** p == null: novo servidor. */
    private void editarPerfil(Config.Perfil existente) {
        final boolean novo = existente == null;
        final Config.Perfil p = novo ? new Config.Perfil() : existente;
        if (novo) {
            p.id = System.currentTimeMillis();
            p.nome = getString(R.string.computador_n, Config.perfis(this).size() + 1);
        }
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        int pad = (int) (20 * getResources().getDisplayMetrics().density);
        l.setPadding(pad, pad / 2, pad, 0);
        int texto = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI;
        EditText nome = campo(l, getString(R.string.nome), p.nome, getString(R.string.nome_dica), InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES);
        EditText lan = campo(l, getString(R.string.end_lan), p.lan, getString(R.string.end_lan_dica), texto);
        EditText ts = campo(l, getString(R.string.end_ts), p.tailscale, getString(R.string.end_ts_dica), texto);
        EditText porta = campo(l, getString(R.string.porta), String.valueOf(p.porta), "8765", InputType.TYPE_CLASS_NUMBER);
        EditText token = campo(l, getString(R.string.token_rotulo), p.token, "",
                InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        TextView obs = new TextView(this);
        obs.setText(R.string.dica_enderecos);
        obs.setTextColor(getColor(R.color.texto2));
        obs.setPadding(0, 24, 0, 0);
        l.addView(obs);
        ScrollView rolagem = new ScrollView(this);
        rolagem.addView(l);

        AlertDialog.Builder b = new AlertDialog.Builder(this)
                .setTitle(novo ? R.string.novo_servidor : R.string.editar_servidor)
                .setView(rolagem)
                .setNegativeButton(R.string.cancelar, null)
                .setPositiveButton(R.string.salvar_testar, (d, w) -> {
                    p.nome = nome.getText().toString().trim();
                    p.lan = lan.getText().toString().trim();
                    p.tailscale = ts.getText().toString().trim();
                    p.token = token.getText().toString().trim();
                    try {
                        p.porta = Integer.parseInt(porta.getText().toString().trim());
                    } catch (NumberFormatException e) {
                        p.porta = Config.PORTA_PADRAO;
                    }
                    List<Config.Perfil> todos = Config.perfis(this);
                    boolean achou = false;
                    for (int i = 0; i < todos.size(); i++)
                        if (todos.get(i).id == p.id) { todos.set(i, p); achou = true; }
                    if (!achou) todos.add(p);
                    Config.salvarPerfis(this, todos);
                    Config.Perfil ativo = Config.ativo(this);
                    boolean eraAtivo = ativo != null && ativo.id == p.id;
                    if (novo || todos.size() == 1) Config.definirAtivo(this, p.id);
                    else if (eraAtivo) Estado.enderecoBom = null;
                    preencherServidores();
                    if ((novo || eraAtivo) && Estado.rodando) AudioService.enviar(this, AudioService.TROCAR);
                    testar(p);
                });
        if (!novo) {
            b.setNeutralButton(R.string.excluir, (d, w) -> new AlertDialog.Builder(this)
                    .setMessage(getString(R.string.excluir_pergunta, p.toString()))
                    .setNegativeButton(R.string.cancelar, null)
                    .setPositiveButton(R.string.excluir, (d2, w2) -> {
                        Config.Perfil ativo = Config.ativo(this);
                        boolean eraAtivo = ativo != null && ativo.id == p.id;
                        List<Config.Perfil> todos = Config.perfis(this);
                        todos.removeIf(x -> x.id == p.id);
                        Config.salvarPerfis(this, todos);
                        if (eraAtivo) {
                            if (Estado.rodando) AudioService.enviar(this, AudioService.PARAR);
                            if (!todos.isEmpty()) Config.definirAtivo(this, todos.get(0).id);
                        }
                        preencherServidores();
                        ultimoStatus = 0;
                    }).show());
        }
        b.show();
    }

    private void testar(Config.Perfil p) {
        Toast.makeText(this, R.string.testando, Toast.LENGTH_SHORT).show();
        exec.execute(() -> {
            StringBuilder r = new StringBuilder();
            String[][] alvos = {{getString(R.string.rede_local_titulo), p.lan}, {"Tailscale", p.tailscale}};
            for (String[] a : alvos) {
                if (a[1].isEmpty()) continue;
                r.append(a[0]).append(" (").append(a[1]).append("): ");
                try {
                    JSONObject j = Api.pedirEm(this, a[1], p.porta, p.token, "GET", "/status", 3000);
                    r.append(getString(R.string.teste_ok, j.optInt("volume")));
                } catch (Api.ErroToken t) {
                    r.append(getString(R.string.token_errado));
                } catch (IOException e) {
                    r.append(getString(R.string.falhou, AudioService.motivo(this, e)));
                }
                r.append("\n\n");
            }
            h.post(() -> {
                ultimoStatus = 0;
                new AlertDialog.Builder(this).setTitle(getString(R.string.teste_titulo, p.toString()))
                        .setMessage(r.toString().trim()).setPositiveButton(R.string.ok, null).show();
            });
        });
    }
}
