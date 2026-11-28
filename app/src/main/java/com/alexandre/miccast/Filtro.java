package com.alexandre.miccast;

/**
 * Filtro passa-altas Butterworth de 4ª ordem (duas biquads em série) para tirar o ronco grave
 * de vento, ar-condicionado, ventilador e trepidação. A voz quase não tem energia abaixo de ~150 Hz.
 * Atua sobre PCM 16 bits little-endian intercalado, no próprio buffer.
 */
final class Filtro {
    /** Frequências de corte por nível (0 = desligado). */
    static final int[] CORTES = {0, 80, 150, 250};
    static final String[] NOMES = {"Desligado", "Leve (corta abaixo de 80 Hz)",
            "Médio (abaixo de 150 Hz)", "Forte (abaixo de 250 Hz)"};

    // Q das duas seções de um Butterworth de 4ª ordem
    private static final double[] QS = {0.54119610, 1.30656296};

    private final int taxa, canais, corte;
    private final double[][] coef = new double[2][5];   // b0 b1 b2 a1 a2 (normalizados)
    private final double[][][] estado;                   // [canal][seção][x1 x2 y1 y2]

    Filtro(int taxa, int canais, int corte) {
        this.taxa = taxa;
        this.canais = canais;
        this.corte = corte;
        estado = new double[canais][2][4];
        for (int s = 0; s < 2; s++) {
            double w = 2 * Math.PI * corte / taxa;
            double cos = Math.cos(w), alfa = Math.sin(w) / (2 * QS[s]);
            double a0 = 1 + alfa;
            coef[s][0] = (1 + cos) / 2 / a0;
            coef[s][1] = -(1 + cos) / a0;
            coef[s][2] = (1 + cos) / 2 / a0;
            coef[s][3] = -2 * cos / a0;
            coef[s][4] = (1 - alfa) / a0;
        }
    }

    boolean serve(int taxa, int canais, int corte) {
        return this.taxa == taxa && this.canais == canais && this.corte == corte;
    }

    void aplicar(byte[] b, int n) {
        int quadro = 2 * canais;
        for (int i = 0; i + quadro <= n; i += quadro) {
            for (int c = 0; c < canais; c++) {
                int p = i + 2 * c;
                double x = (short) ((b[p] & 0xff) | (b[p + 1] << 8));
                for (int s = 0; s < 2; s++) {
                    double[] k = coef[s], e = estado[c][s];
                    double y = k[0] * x + k[1] * e[0] + k[2] * e[1] - k[3] * e[2] - k[4] * e[3];
                    e[1] = e[0];
                    e[0] = x;
                    e[3] = e[2];
                    e[2] = y;
                    x = y;
                }
                int v = (int) Math.round(x);
                if (v > 32767) v = 32767;
                else if (v < -32768) v = -32768;
                b[p] = (byte) v;
                b[p + 1] = (byte) (v >> 8);
            }
        }
    }
}
