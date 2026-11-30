package com.alexandre.miccast;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioTrack;
import android.net.wifi.WifiManager;
import android.os.IBinder;
import android.os.PowerManager;
import android.os.SystemClock;

import java.io.DataInputStream;
import java.io.EOFException;
import java.io.IOException;
import java.net.HttpURLConnection;
import java.net.URL;
import java.util.List;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.TimeUnit;

/**
 * Recebe o áudio do servidor, toca e grava. Roda em primeiro plano (notificação fixa)
 * para continuar com a tela apagada; reconecta sozinho, tentando LAN e Tailscale.
 */
public class AudioService extends Service {
    static final String OUVIR = "ouvir", PARAR = "parar", GRAVAR = "gravar", PARAR_GRAVACAO = "pararGravacao",
            TROCAR = "trocar";
    private static final String CANAL = "miccast";
    private static final int ID_NOTIF = 1;
    private static final int MAX_FILA = 30;   // blocos de 20 ms = 0,6 s; acima disso descarta (atraso não cresce)

    private volatile boolean ativo;
    private Thread rede, tocador;
    private final ArrayBlockingQueue<byte[]> fila = new ArrayBlockingQueue<>(MAX_FILA + 5);
    private volatile int taxa = 48000, canais = 1;
    private volatile HttpURLConnection conexao;
    // só na 1ª conexão depois de tocar em Ouvir (ou trocar de servidor): reconexões não mexem no microfone
    private volatile boolean aplicarAoConectar;
    private Filtro filtro;            // só usados pela thread de rede
    private RedutorChiado redutor;

    private final Object travaGravacao = new Object();
    private Gravador gravador;          // WAV
    private GravadorOpus gravadorOpus;  // Opus (opcional)

    private PowerManager.WakeLock wake;
    private WifiManager.WifiLock wifi;
    private String ultimaNotif = "";

    static void enviar(Context c, String acao) {
        Intent i = new Intent(c, AudioService.class).setAction(acao);
        c.startForegroundService(i);
    }

    @Override
    public IBinder onBind(Intent intent) { return null; }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        String acao = intent != null && intent.getAction() != null ? intent.getAction() : OUVIR;
        iniciarPrimeiroPlano();
        switch (acao) {
            case PARAR:
                parar();
                return START_NOT_STICKY;
            case GRAVAR:
                Estado.querGravar = true;
                Estado.inicioGravacao = System.currentTimeMillis();
                Estado.bytesGravados = 0;
                break;
            case TROCAR:   // outro servidor escolhido com o áudio ligado
                if (ativo) {
                    Estado.querGravar = false;
                    fecharGravador();
                    aplicarAoConectar = true;
                    Estado.enderecoBom = null;
                    HttpURLConnection h = conexao;
                    if (h != null) h.disconnect();
                }
                break;
            case PARAR_GRAVACAO:
                Estado.querGravar = false;
                fecharGravador();
                break;
            default:
                break;
        }
        if (!ativo) comecar();
        atualizarNotificacao(true);
        return START_STICKY;
    }

    private void comecar() {
        ativo = true;
        aplicarAoConectar = true;
        Estado.rodando = true;
        PowerManager pm = (PowerManager) getSystemService(POWER_SERVICE);
        wake = pm.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "MicCast:audio");
        wake.acquire();
        WifiManager wm = (WifiManager) getApplicationContext().getSystemService(WIFI_SERVICE);
        wifi = wm.createWifiLock(WifiManager.WIFI_MODE_FULL_LOW_LATENCY, "MicCast:wifi");
        wifi.acquire();
        rede = new Thread(this::lacoRede, "miccast-rede");
        tocador = new Thread(this::lacoTocador, "miccast-tocador");
        rede.start();
        tocador.start();
    }

    private void parar() {
        ativo = false;
        Estado.querGravar = false;
        HttpURLConnection h = conexao;
        if (h != null) h.disconnect();
        if (rede != null) rede.interrupt();
        if (tocador != null) tocador.interrupt();
        fecharGravador();
        if (wake != null && wake.isHeld()) wake.release();
        if (wifi != null && wifi.isHeld()) wifi.release();
        Estado.rodando = false;
        Estado.conectado = false;
        Estado.nivel = 0;
        Estado.mensagem = getString(R.string.parado);
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
    }

    @Override
    public void onDestroy() {
        if (ativo) parar();
        super.onDestroy();
    }

    // ---------------------------------------------------------------- rede

    private void lacoRede() {
        int falhas = 0;
        while (ativo) {
            List<String> ends = Config.enderecos(this);
            if (ends.isEmpty() || Config.token(this).isEmpty()) {
                Estado.mensagem = getString(R.string.msg_configure);
                atualizarNotificacao(false);
                dormir(2000);
                continue;
            }
            for (String e : ends) {
                if (!ativo) break;
                try {
                    receber(e);
                    falhas = 0;
                } catch (Api.ErroToken t) {
                    Estado.mensagem = getString(R.string.msg_token_errado);
                } catch (IOException x) {
                    if (ativo) Estado.mensagem = getString(R.string.msg_sem_conexao, Config.nomeRede(this, e), motivo(this, x));
                }
                Estado.conectado = false;
                Estado.nivel = 0;
            }
            if (!ativo) break;
            falhas++;
            atualizarNotificacao(false);
            dormir(Math.min(1000L * falhas, 5000));   // 1 s, 2 s… até 5 s
        }
    }

    private void receber(String endereco) throws IOException {
        Estado.mensagem = getString(R.string.msg_conectando, Config.nomeRede(this, endereco));
        String opcoes = "";
        if (aplicarAoConectar) {
            if (Config.desmutarAoOuvir(this)) opcoes += "&desmutar=1";
            if (Config.zerarAoOuvir(this)) opcoes += "&volume=0";
        }
        URL url = new URL("http://" + Config.hostPorta(this, endereco) + "/audio"
                + (opcoes.isEmpty() ? "" : "?" + opcoes.substring(1)));
        HttpURLConnection h = (HttpURLConnection) url.openConnection();
        conexao = h;
        try {
            h.setConnectTimeout(3000);
            h.setReadTimeout(6000);   // servidor mudo por 6 s = caiu: reconecta
            h.setRequestProperty("X-Token", Config.token(this));
            h.setUseCaches(false);
            int codigo = h.getResponseCode();
            if (codigo == 401) throw new Api.ErroToken();
            if (codigo != 200) throw new IOException(getString(R.string.erro_http, codigo));
            taxa = parseInt(h.getHeaderField("X-Rate"), 48000);
            canais = parseInt(h.getHeaderField("X-Canais"), 1);
            aplicarAoConectar = false;
            Estado.enderecoBom = endereco;
            Estado.conectado = true;
            Estado.mensagem = getString(R.string.msg_ouvindo, Config.nomeServidor(this), Config.nomeRede(this, endereco));
            atualizarNotificacao(false);

            filtro = null;   // conexão nova: filtros sem memória do áudio anterior
            redutor = null;
            DataInputStream in = new DataInputStream(h.getInputStream());
            int bloco = taxa * canais * 2 / 50;   // 20 ms, sempre múltiplo de um quadro
            while (ativo) {
                byte[] b = new byte[bloco];
                in.readFully(b);
                int corte = Filtro.CORTES[Config.nivelFiltro(this)];
                if (corte > 0) {
                    if (filtro == null || !filtro.serve(taxa, canais, corte)) filtro = new Filtro(taxa, canais, corte);
                    filtro.aplicar(b, b.length);
                } else {
                    filtro = null;
                }
                int nr = Config.nivelRedutor(this);
                if (nr > 0) {
                    if (redutor == null || !redutor.serve(taxa, canais, nr)) redutor = new RedutorChiado(taxa, canais, nr);
                    redutor.aplicar(b, b.length);
                } else {
                    redutor = null;
                }
                Estado.nivel = pico(b);
                gravar(b);
                if (Config.somNoCelular(this)) {
                    while (fila.size() >= MAX_FILA) fila.poll();
                    fila.offer(b);
                } else {
                    fila.clear();
                }
            }
        } catch (EOFException e) {
            throw new IOException(getString(R.string.servidor_encerrou));
        } finally {
            conexao = null;
            h.disconnect();
        }
    }

    private static float pico(byte[] b) {
        int max = 0;
        for (int i = 0; i + 1 < b.length; i += 2) {
            int s = Math.abs((short) ((b[i] & 0xff) | (b[i + 1] << 8)));
            if (s > max) max = s;
        }
        return max / 32768f;
    }

    // ---------------------------------------------------------------- som

    private void lacoTocador() {
        AudioTrack track = null;
        int taxaTrack = 0, canaisTrack = 0;
        boolean enchendo = true;
        try {
            while (ativo) {
                if (enchendo) {   // após falta de dados, junta 120 ms antes de tocar (evita picotar)
                    if (fila.size() < 6) {
                        SystemClock.sleep(10);
                        continue;
                    }
                    enchendo = false;
                }
                byte[] b = fila.poll(300, TimeUnit.MILLISECONDS);
                if (b == null) {
                    enchendo = true;
                    continue;
                }
                if (track == null || taxaTrack != taxa || canaisTrack != canais) {
                    if (track != null) track.release();
                    taxaTrack = taxa;
                    canaisTrack = canais;
                    track = novoTrack(taxaTrack, canaisTrack);
                    track.play();
                }
                track.write(b, 0, b.length);
            }
        } catch (InterruptedException ignored) {
        } finally {
            if (track != null) {
                track.pause();
                track.flush();
                track.release();
            }
            fila.clear();
        }
    }

    private static AudioTrack novoTrack(int taxa, int canais) {
        int mascara = canais == 2 ? AudioFormat.CHANNEL_OUT_STEREO : AudioFormat.CHANNEL_OUT_MONO;
        int min = AudioTrack.getMinBufferSize(taxa, mascara, AudioFormat.ENCODING_PCM_16BIT);
        int tam = Math.max(min * 2, taxa * canais * 2 / 5);   // ~200 ms
        return new AudioTrack.Builder()
                .setAudioAttributes(new AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_MEDIA)
                        .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH).build())
                .setAudioFormat(new AudioFormat.Builder()
                        .setSampleRate(taxa).setChannelMask(mascara)
                        .setEncoding(AudioFormat.ENCODING_PCM_16BIT).build())
                .setBufferSizeInBytes(tam)
                .setTransferMode(AudioTrack.MODE_STREAM)
                .build();
    }

    // ---------------------------------------------------------------- gravação

    private void gravar(byte[] b) {
        synchronized (travaGravacao) {
            if (!Estado.querGravar) {
                return;
            }
            try {
                // Opus: escolhido no começo de cada arquivo; o caminho do WAV abaixo fica como era
                if (gravadorOpus != null || (gravador == null && Config.formatoGravacao(this) == 1)) {
                    if (gravadorOpus != null && (gravadorOpus.taxa != taxa || gravadorOpus.canais != canais)) {
                        fecharGravadorTravado();
                    }
                    if (gravadorOpus == null) {
                        gravadorOpus = new GravadorOpus(this, taxa, canais);
                        Estado.nomeGravacao = gravadorOpus.nome;
                        atualizarNotificacao(true);
                    }
                    gravadorOpus.escrever(b, b.length);
                    Estado.bytesGravados = gravadorOpus.bytes();
                    return;
                }
                if (gravador != null && (gravador.taxa != taxa || gravador.canais != canais)) {
                    fecharGravadorTravado();   // formato mudou no servidor: começa outro arquivo
                }
                if (gravador == null) {
                    gravador = new Gravador(this, taxa, canais);
                    Estado.nomeGravacao = gravador.nome;
                    atualizarNotificacao(true);
                }
                gravador.escrever(b, b.length);
                Estado.bytesGravados = gravador.bytes();
            } catch (IOException e) {
                Estado.querGravar = false;
                Estado.mensagem = getString(R.string.erro_gravar, e.getMessage());
                fecharGravadorTravado();
                atualizarNotificacao(true);
            }
        }
    }

    private void fecharGravador() {
        synchronized (travaGravacao) {
            fecharGravadorTravado();
        }
    }

    private void fecharGravadorTravado() {
        if (gravadorOpus != null) {
            gravadorOpus.fechar();
            Estado.ultimaGravacao = gravadorOpus.nome;
            Estado.uriUltimaGravacao = gravadorOpus.uri;
            Estado.nomeGravacao = null;
            gravadorOpus = null;
        }
        if (gravador == null) return;
        gravador.fechar();
        Estado.ultimaGravacao = gravador.nome;
        Estado.uriUltimaGravacao = gravador.uri;
        Estado.nomeGravacao = null;
        gravador = null;
    }

    // ---------------------------------------------------------------- notificação

    private void iniciarPrimeiroPlano() {
        NotificationManager nm = getSystemService(NotificationManager.class);
        if (nm.getNotificationChannel(CANAL) == null) {
            NotificationChannel ch = new NotificationChannel(CANAL, getString(R.string.canal_notif), NotificationManager.IMPORTANCE_LOW);
            ch.setShowBadge(false);
            nm.createNotificationChannel(ch);
        }
        startForeground(ID_NOTIF, notificacao(), ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
    }

    private synchronized void atualizarNotificacao(boolean forcar) {
        String chave = Estado.mensagem + Estado.querGravar;
        if (!forcar && chave.equals(ultimaNotif)) return;
        ultimaNotif = chave;
        if (!ativo && !forcar) return;
        getSystemService(NotificationManager.class).notify(ID_NOTIF, notificacao());
    }

    private Notification notificacao() {
        PendingIntent abrir = PendingIntent.getActivity(this, 0,
                new Intent(this, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP),
                PendingIntent.FLAG_IMMUTABLE);
        boolean grav = Estado.querGravar;
        Notification.Builder b = new Notification.Builder(this, CANAL)
                .setSmallIcon(R.drawable.ic_notif)
                .setContentTitle(grav ? getString(R.string.notif_gravando) : "MicCast")
                .setContentText(Estado.mensagem)
                .setContentIntent(abrir)
                .setOngoing(true)
                .setOnlyAlertOnce(true)
                .setCategory(Notification.CATEGORY_TRANSPORT)
                .setForegroundServiceBehavior(Notification.FOREGROUND_SERVICE_IMMEDIATE)
                .addAction(new Notification.Action.Builder(null, getString(grav ? R.string.acao_parar_gravacao : R.string.acao_gravar),
                        acao(grav ? PARAR_GRAVACAO : GRAVAR, 1)).build())
                .addAction(new Notification.Action.Builder(null, getString(R.string.acao_desligar), acao(PARAR, 2)).build());
        if (grav) b.setUsesChronometer(true).setWhen(Estado.inicioGravacao).setShowWhen(true);
        return b.build();
    }

    private PendingIntent acao(String a, int codigo) {
        return PendingIntent.getForegroundService(this, codigo,
                new Intent(this, AudioService.class).setAction(a), PendingIntent.FLAG_IMMUTABLE);
    }

    // ---------------------------------------------------------------- util

    private void dormir(long ms) {
        try {
            Thread.sleep(ms);
        } catch (InterruptedException ignored) {
        }
    }

    static String motivo(android.content.Context c, IOException x) {
        if (x instanceof java.net.SocketTimeoutException) return c.getString(R.string.motivo_sem_resposta);
        if (x instanceof java.net.ConnectException) return c.getString(R.string.motivo_inacessivel);
        if (x instanceof java.net.UnknownHostException) return c.getString(R.string.motivo_nome);
        String m = x.getMessage();
        return m == null ? x.getClass().getSimpleName() : m;
    }

    private static int parseInt(String s, int padrao) {
        try {
            return s == null ? padrao : Integer.parseInt(s.trim());
        } catch (NumberFormatException e) {
            return padrao;
        }
    }
}
