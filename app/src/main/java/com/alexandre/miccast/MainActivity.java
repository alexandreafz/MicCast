package com.alexandre.miccast;

import android.Manifest;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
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
        ArrayAdapter<String> adFiltro = new ArrayAdapter<>(this, android.R.layout.simple_spinner_item, Filtro.NOMES);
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
                new String[]{"WAV (sem perda, ~340 MB por hora)", "Opus (compacto, ~14 MB por hora)"});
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
        ArrayAdapter<String> adRed = new ArrayAdapter<>(this, android.R.layout.simple_spinner_item, RedutorChiado.NOMES);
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
        estado.setText(Estado.rodando ? Estado.mensagem : "Parado");
        float n = Estado.conectado ? Estado.nivel : 0;
        nivelMostrado = Math.max(n, nivelMostrado * 0.8f);   // cai devagar, fácil de ler
        nivel.setProgress(Math.round(nivelMostrado * 100));
        ouvir.setText(Estado.rodando ? "■ Parar" : "▶ Ouvir");
        gravar.setText(Estado.querGravar ? "■ Parar gravação" : "● Gravar");
        if (Estado.querGravar) {
            long s = (System.currentTimeMillis() - Estado.inicioGravacao) / 1000;
            String t = String.format(Locale.US, "%02d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
            double mb = Estado.bytesGravados / 1048576.0;
            tempo.setText(Estado.conectado ? String.format(Locale.US, "● %s   %.1f MB", t, mb)
                    : "● " + t + "   (aguardando áudio…)");
            tempo.setVisibility(View.VISIBLE);
        } else {
            tempo.setVisibility(View.GONE);
        }
        String u = Estado.ultimaGravacao;
        ultima.setText(u == null ? "Gravações em " + Gravador.pasta()
                : "Última: " + u + "  (toque para ouvir)\nem " + Gravador.pasta());
    }

    private String textoPotencia(int v) {
        return "Potência: " + v + "%" + (v > 100 ? " (amplificado)" : "");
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
        fonte.setText(j.optString("fonte") + " · " + j.optInt("taxa") + " Hz · "
                + (j.optInt("canais") == 2 ? "estéreo" : "mono")
                + " · via " + Config.nomeRede(this, Estado.enderecoBom));
    }

    private void semServidor(String erro) {
        volume.setEnabled(false);
        mudo.setEnabled(false);
        potencia.setText("Potência: —");
        fonte.setText("Servidor inacessível: " + erro);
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
                String m = AudioService.motivo(e);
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
                    .setTitle("Gravações")
                    .setMessage("As gravações (WAV ou Opus) ficam em\n\n" + Gravador.pasta()
                            + "\n\nna memória interna do celular. Aparecem em qualquer app de música "
                            + "ou gerenciador de arquivos.\n\nTamanho por hora (48 kHz mono): WAV ~340 MB, Opus ~14 MB.")
                    .setPositiveButton("OK", null).show();
            return true;
        }
        return super.onOptionsItemSelected(i);
    }

    private void abrirUltima() {
        if (Estado.uriUltimaGravacao == null) return;
        try {
            startActivity(new Intent(Intent.ACTION_VIEW)
                    .setDataAndType(Estado.uriUltimaGravacao,
                            Estado.ultimaGravacao != null && Estado.ultimaGravacao.endsWith(".ogg") ? "audio/ogg" : "audio/x-wav")
                    .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION));
        } catch (Exception e) {
            Toast.makeText(this, "Nenhum app para tocar WAV", Toast.LENGTH_SHORT).show();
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
        semServidor("conectando a " + p);
        if (Estado.rodando) AudioService.enviar(this, AudioService.TROCAR);
        Toast.makeText(this, "Servidor: " + p, Toast.LENGTH_SHORT).show();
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
                .setTitle(l.isEmpty() ? "Nenhum servidor salvo" : "Servidores — toque para editar")
                .setItems(nomes, (d, w) -> editarPerfil(l.get(w)))
                .setPositiveButton("＋ Novo servidor", (d, w) -> editarPerfil(null))
                .setNegativeButton("Fechar", null)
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
            p.nome = "Computador " + (Config.perfis(this).size() + 1);
        }
        LinearLayout l = new LinearLayout(this);
        l.setOrientation(LinearLayout.VERTICAL);
        int pad = (int) (20 * getResources().getDisplayMetrics().density);
        l.setPadding(pad, pad / 2, pad, 0);
        int texto = InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_URI;
        EditText nome = campo(l, "Nome", p.nome, "ex.: legion", InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES);
        EditText lan = campo(l, "Endereço na rede local (Wi-Fi)", p.lan, "ex.: 192.168.0.101", texto);
        EditText ts = campo(l, "Endereço no Tailscale", p.tailscale, "ex.: 100.105.19.64 ou legion", texto);
        EditText porta = campo(l, "Porta", String.valueOf(p.porta), "8765", InputType.TYPE_CLASS_NUMBER);
        EditText token = campo(l, "Token (aparece na janela do MicCast no computador)", p.token, "",
                InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        TextView obs = new TextView(this);
        obs.setText("Preencha um ou os dois endereços. O app tenta o que funcionou por último e depois o outro.");
        obs.setTextColor(getColor(R.color.texto2));
        obs.setPadding(0, 24, 0, 0);
        l.addView(obs);
        ScrollView rolagem = new ScrollView(this);
        rolagem.addView(l);

        AlertDialog.Builder b = new AlertDialog.Builder(this)
                .setTitle(novo ? "Novo servidor" : "Editar servidor")
                .setView(rolagem)
                .setNegativeButton("Cancelar", null)
                .setPositiveButton("Salvar e testar", (d, w) -> {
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
            b.setNeutralButton("Excluir", (d, w) -> new AlertDialog.Builder(this)
                    .setMessage("Excluir o servidor \"" + p + "\"?")
                    .setNegativeButton("Cancelar", null)
                    .setPositiveButton("Excluir", (d2, w2) -> {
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
        Toast.makeText(this, "Testando…", Toast.LENGTH_SHORT).show();
        exec.execute(() -> {
            StringBuilder r = new StringBuilder();
            String[][] alvos = {{"Rede local", p.lan}, {"Tailscale", p.tailscale}};
            for (String[] a : alvos) {
                if (a[1].isEmpty()) continue;
                r.append(a[0]).append(" (").append(a[1]).append("): ");
                try {
                    JSONObject j = Api.pedirEm(a[1], p.porta, p.token, "GET", "/status", 3000);
                    r.append("OK ✓  microfone em ").append(j.optInt("volume")).append("%");
                } catch (Api.ErroToken t) {
                    r.append("token errado");
                } catch (IOException e) {
                    r.append("falhou — ").append(AudioService.motivo(e));
                }
                r.append("\n\n");
            }
            h.post(() -> {
                ultimoStatus = 0;
                new AlertDialog.Builder(this).setTitle("Teste — " + p)
                        .setMessage(r.toString().trim()).setPositiveButton("OK", null).show();
            });
        });
    }
}
