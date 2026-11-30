#include "dsp.h"
#include "traducao.h"

#include <algorithm>
#include <cmath>
#include <QtAlgorithms>

namespace {

constexpr double Pi = 3.14159265358979323846;

qint16 saturar(double x)
{
    const long v = std::lround(x);
    return qint16(std::clamp(v, -32768L, 32767L));
}

// FFT complexa radix-2 no lugar; inversa já dividida por n (igual à do app)
void fft(std::vector<float> &re, std::vector<float> &im, bool inversa)
{
    const int n = int(re.size());
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j) {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const double ang = 2 * Pi / len * (inversa ? 1 : -1);
        const float wr = float(std::cos(ang)), wi = float(std::sin(ang));
        for (int i = 0; i < n; i += len) {
            float cr = 1, ci = 0;
            for (int k = 0; k < len / 2; k++) {
                const int a = i + k, b = a + len / 2;
                const float xr = re[b] * cr - im[b] * ci, xi = re[b] * ci + im[b] * cr;
                re[b] = re[a] - xr;
                im[b] = im[a] - xi;
                re[a] += xr;
                im[a] += xi;
                const float t = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = t;
            }
        }
    }
    if (inversa)
        for (int i = 0; i < n; i++) {
            re[i] /= n;
            im[i] /= n;
        }
}

}

// ------------------------------------------------------------------ filtro de graves

const std::array<int, 4> FiltroGraves::Cortes = {0, 80, 150, 250};

QStringList FiltroGraves::nomes()
{
    return {T("Desligado"), T("Leve (corta abaixo de 80 Hz)"), T("Médio (abaixo de 150 Hz)"), T("Forte (abaixo de 250 Hz)")};
}

FiltroGraves::FiltroGraves(int taxa, int canais, int corte)
    : m_taxa(taxa), m_canais(canais), m_corte(corte), m_estado(canais)
{
    static const double Qs[2] = {0.54119610, 1.30656296};
    for (auto &c : m_estado)
        for (auto &s : c)
            s.fill(0);
    for (int s = 0; s < 2; s++) {
        const double w = 2 * Pi * corte / taxa;
        const double cs = std::cos(w), alfa = std::sin(w) / (2 * Qs[s]);
        const double a0 = 1 + alfa;
        m_coef[s][0] = (1 + cs) / 2 / a0;
        m_coef[s][1] = -(1 + cs) / a0;
        m_coef[s][2] = (1 + cs) / 2 / a0;
        m_coef[s][3] = -2 * cs / a0;
        m_coef[s][4] = (1 - alfa) / a0;
    }
}

bool FiltroGraves::serve(int taxa, int canais, int corte) const
{
    return m_taxa == taxa && m_canais == canais && m_corte == corte;
}

void FiltroGraves::aplicar(qint16 *a, int quadros)
{
    for (int i = 0; i < quadros; i++)
        for (int c = 0; c < m_canais; c++) {
            double x = a[i * m_canais + c];
            for (int s = 0; s < 2; s++) {
                const double *k = m_coef[s];
                auto &e = m_estado[c][s];
                const double y = k[0] * x + k[1] * e[0] + k[2] * e[1] - k[3] * e[2] - k[4] * e[3];
                e[1] = e[0];
                e[0] = x;
                e[3] = e[2];
                e[2] = y;
                x = y;
            }
            a[i * m_canais + c] = saturar(x);
        }
}

// ------------------------------------------------------------------ redutor de chiado

namespace {
constexpr int N = 1024, Salto = N / 2, Bins = N / 2 + 1;
constexpr float Excesso[4] = {0, 1.0f, 1.6f, 2.5f};
constexpr float Piso[4] = {1, 0.30f, 0.16f, 0.08f};

const std::vector<float> &janela()
{
    static std::vector<float> j = [] {
        std::vector<float> v(N);
        for (int i = 0; i < N; i++)
            v[i] = float(std::sqrt(0.5 - 0.5 * std::cos(2 * Pi * i / N)));   // Hann periódica
        return v;
    }();
    return j;
}
}

struct RedutorChiado::Canal
{
    float excesso, piso, subida;
    std::vector<float> hist = std::vector<float>(N, 0), ola = std::vector<float>(N, 0),
                       saida = std::vector<float>(2 * N, 0), re = std::vector<float>(N),
                       im = std::vector<float>(N), suave = std::vector<float>(Bins, 0),
                       ruido = std::vector<float>(Bins, 0), ganho = std::vector<float>(Bins, 1),
                       gamaAnt = std::vector<float>(Bins, 1);
    int posHist = 0, contagem = 0, ini = 0, tam = Salto, quadros = 0;

    float amostra(float x)
    {
        hist[posHist] = x;
        posHist = (posHist + 1) % N;
        if (++contagem == Salto) {
            contagem = 0;
            processar();
        }
        const float y = saida[ini];
        ini = (ini + 1) % int(saida.size());
        tam--;
        return y;
    }

    void processar()
    {
        const auto &jan = janela();
        for (int i = 0; i < N; i++) {
            re[i] = hist[(posHist + i) % N] * jan[i];
            im[i] = 0;
        }
        fft(re, im, false);
        for (int k = 0; k < Bins; k++) {
            const float pot = re[k] * re[k] + im[k] * im[k] + 1e-3f;
            if (quadros < 8) {
                ruido[k] = (ruido[k] * quadros + pot) / (quadros + 1);
                suave[k] = ruido[k];
            } else {
                suave[k] = 0.8f * suave[k] + 0.2f * pot;
                if (pot < 3.f * ruido[k])
                    ruido[k] = 0.96f * ruido[k] + 0.04f * pot;
                else
                    ruido[k] *= subida;
                if (suave[k] < ruido[k])
                    ruido[k] = suave[k];
            }
            const float lambda = excesso * ruido[k];
            const float gama = pot / lambda;
            const float xi = 0.98f * ganho[k] * ganho[k] * gamaAnt[k] + 0.02f * std::max(gama - 1.f, 0.f);
            float g = xi / (1.f + xi);
            if (g < piso)
                g = piso;
            ganho[k] = g;
            gamaAnt[k] = gama;
            re[k] *= g;
            im[k] *= g;
            if (k > 0 && k < N / 2) {
                re[N - k] = re[k];
                im[N - k] = -im[k];
            }
        }
        quadros++;
        fft(re, im, true);
        for (int i = 0; i < N; i++)
            ola[i] += re[i] * jan[i];
        int fim = (ini + tam) % int(saida.size());
        for (int i = 0; i < Salto; i++) {
            saida[fim] = ola[i];
            fim = (fim + 1) % int(saida.size());
        }
        tam += Salto;
        std::copy(ola.begin() + Salto, ola.end(), ola.begin());
        std::fill(ola.end() - Salto, ola.end(), 0.f);
    }
};

QStringList RedutorChiado::nomes()
{
    return {T("Desligado"), T("Leve"), T("Médio"), T("Forte")};
}

RedutorChiado::RedutorChiado(int taxa, int canais, int nivel)
    : m_taxa(taxa), m_canais(canais), m_nivel(nivel)
{
    const float subida = float(std::pow(2.0, 1.0 / (taxa / double(Salto))));
    for (int c = 0; c < canais; c++)
        m_canaisDados.push_back(new Canal{Excesso[nivel], Piso[nivel], subida});
}

RedutorChiado::~RedutorChiado()
{
    qDeleteAll(m_canaisDados);
}

bool RedutorChiado::serve(int taxa, int canais, int nivel) const
{
    return m_taxa == taxa && m_canais == canais && m_nivel == nivel;
}

void RedutorChiado::aplicar(qint16 *a, int quadros)
{
    for (int i = 0; i < quadros; i++)
        for (int c = 0; c < m_canais; c++) {
            const int p = i * m_canais + c;
            a[p] = saturar(m_canaisDados[c]->amostra(a[p]));
        }
}
