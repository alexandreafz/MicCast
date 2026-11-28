package com.alexandre.miccast;

/**
 * Redutor de chiado (ruído constante de fundo) por subtração espectral.
 *
 * Quadros de 1024 amostras com 75% de sobreposição e janela raiz-de-Hann (reconstrução perfeita).
 * Para cada frequência, o nível do ruído é a média da potência nos momentos em que só há ruído
 * (o chiado está sempre lá; a voz vai e vem), com o mínimo suavizado como trava para baixo.
 * O ganho é o de Wiener com SNR a priori por "decisão dirigida" (Ephraim–Malah), que evita o
 * "ruído musical" (bipes), e tem um piso por nível. O ganho é suavizado entre frequências vizinhas
 * e a sobreposição alta deixa as transições contínuas — sem isso a voz fica "robotizada".
 * Atraso extra: ~1024 amostras (~21 ms a 48 kHz).
 */
final class RedutorChiado {
    static final String[] NOMES = {"Desligado", "Leve", "Médio", "Forte"};
    // por nível: excesso sobre o ruído estimado e piso do ganho (0,30 ≈ −10 dB; 0,08 ≈ −22 dB)
    private static final float[] EXCESSO = {0, 1.0f, 1.4f, 2.0f};
    private static final float[] PISO = {1, 0.35f, 0.20f, 0.11f};

    private static final int N = 1024, SALTO = N / 4, BINS = N / 2 + 1;
    private static final float ESCALA = 0.5f;   // raiz-de-Hann² com 75% de sobreposição soma 2
    private static final float[] JANELA = new float[N];

    static {
        for (int i = 0; i < N; i++)
            JANELA[i] = (float) Math.sqrt(0.5 - 0.5 * Math.cos(2 * Math.PI * i / N));   // Hann periódica
    }

    private final int canais, nivel, taxa;
    private final Canal[] porCanal;

    RedutorChiado(int taxa, int canais, int nivel) {
        this.taxa = taxa;
        this.canais = canais;
        this.nivel = nivel;
        porCanal = new Canal[canais];
        // se o ruído de fundo aumentar, a estimativa sobe até ~3 dB/s mesmo com voz
        float subida = (float) Math.pow(2.0, 1.0 / (taxa / (double) SALTO));
        for (int c = 0; c < canais; c++) porCanal[c] = new Canal(EXCESSO[nivel], PISO[nivel], subida);
    }

    boolean serve(int taxa, int canais, int nivel) {
        return this.taxa == taxa && this.canais == canais && this.nivel == nivel;
    }

    void aplicar(byte[] b, int n) {
        int quadro = 2 * canais;
        for (int i = 0; i + quadro <= n; i += quadro) {
            for (int c = 0; c < canais; c++) {
                int p = i + 2 * c;
                float x = (short) ((b[p] & 0xff) | (b[p + 1] << 8));
                int v = Math.round(porCanal[c].amostra(x));
                if (v > 32767) v = 32767;
                else if (v < -32768) v = -32768;
                b[p] = (byte) v;
                b[p + 1] = (byte) (v >> 8);
            }
        }
    }

    private static final class Canal {
        final float excesso, piso, subida;
        final float[] hist = new float[N];          // últimas N amostras de entrada
        int posHist, contagem;
        final float[] ola = new float[N];           // soma das sobreposições
        final float[] saida = new float[2 * N];     // fila de saída (circular)
        int ini, tam;
        final float[] re = new float[N], im = new float[N];
        final float[] suave = new float[BINS], ruido = new float[BINS], ganho = new float[BINS];
        final float[] gamaAnt = new float[BINS], bruto = new float[BINS];
        int quadros;

        Canal(float excesso, float piso, float subida) {
            this.excesso = excesso;
            this.piso = piso;
            this.subida = subida;
            tam = SALTO;   // começa com SALTO zeros: a fila nunca esvazia
            java.util.Arrays.fill(ganho, 1f);
            java.util.Arrays.fill(gamaAnt, 1f);
        }

        float amostra(float x) {
            hist[posHist] = x;
            posHist = (posHist + 1) % N;
            if (++contagem == SALTO) {
                contagem = 0;
                processar();
            }
            float y = saida[ini];
            ini = (ini + 1) % saida.length;
            tam--;
            return y;
        }

        private void processar() {
            for (int i = 0; i < N; i++) {
                re[i] = hist[(posHist + i) % N] * JANELA[i];
                im[i] = 0;
            }
            fft(re, im, false);
            for (int k = 0; k < BINS; k++) {
                float pot = re[k] * re[k] + im[k] * im[k] + 1e-3f;
                if (quadros < 16) {   // começo: média dos primeiros quadros
                    ruido[k] = (ruido[k] * quadros + pot) / (quadros + 1);
                    suave[k] = ruido[k];
                } else {
                    suave[k] = 0.9f * suave[k] + 0.1f * pot;
                    if (pot < 3f * ruido[k]) ruido[k] = 0.98f * ruido[k] + 0.02f * pot;   // provável só ruído
                    else ruido[k] *= subida;
                    if (suave[k] < ruido[k]) ruido[k] = suave[k];
                }
                float gama = pot / (excesso * ruido[k]);                     // SNR a posteriori
                float xi = 0.98f * ganho[k] * ganho[k] * gamaAnt[k] + 0.02f * Math.max(gama - 1f, 0f);
                bruto[k] = xi / (1f + xi);                                    // Wiener
                gamaAnt[k] = gama;
            }
            for (int k = 0; k < BINS; k++) {   // suaviza entre vizinhas: harmônicos da voz não picotam
                float g = 0.5f * bruto[k] + 0.25f * bruto[Math.max(k - 1, 0)] + 0.25f * bruto[Math.min(k + 1, BINS - 1)];
                if (g < piso) g = piso;
                ganho[k] = g;
                re[k] *= g;
                im[k] *= g;
                if (k > 0 && k < N / 2) {   // espelho (sinal real)
                    re[N - k] = re[k];
                    im[N - k] = -im[k];
                }
            }
            quadros++;
            fft(re, im, true);
            for (int i = 0; i < N; i++) ola[i] += re[i] * JANELA[i] * ESCALA;
            int fim = (ini + tam) % saida.length;
            for (int i = 0; i < SALTO; i++) {
                saida[fim] = ola[i];
                fim = (fim + 1) % saida.length;
            }
            tam += SALTO;
            System.arraycopy(ola, SALTO, ola, 0, N - SALTO);
            java.util.Arrays.fill(ola, N - SALTO, N, 0f);
        }
    }

    /** FFT complexa radix-2 no lugar; inversa já dividida por N. */
    static void fft(float[] re, float[] im, boolean inversa) {
        int n = re.length;
        for (int i = 1, j = 0; i < n; i++) {
            int bit = n >> 1;
            for (; (j & bit) != 0; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) {
                float t = re[i]; re[i] = re[j]; re[j] = t;
                t = im[i]; im[i] = im[j]; im[j] = t;
            }
        }
        for (int len = 2; len <= n; len <<= 1) {
            double ang = 2 * Math.PI / len * (inversa ? 1 : -1);
            float wr = (float) Math.cos(ang), wi = (float) Math.sin(ang);
            for (int i = 0; i < n; i += len) {
                float cr = 1, ci = 0;
                for (int k = 0; k < len / 2; k++) {
                    int a = i + k, b = a + len / 2;
                    float xr = re[b] * cr - im[b] * ci, xi = re[b] * ci + im[b] * cr;
                    re[b] = re[a] - xr; im[b] = im[a] - xi;
                    re[a] += xr; im[a] += xi;
                    float t = cr * wr - ci * wi;
                    ci = cr * wi + ci * wr;
                    cr = t;
                }
            }
        }
        if (inversa) for (int i = 0; i < n; i++) { re[i] /= n; im[i] /= n; }
    }
}
