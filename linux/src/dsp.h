#pragma once

// Porte fiel de app/src/main/java/com/alexandre/miccast/Filtro.java e RedutorChiado.java
// (versão 1.3.0 do redutor, a preferida). Atuam sobre PCM 16 bits intercalado, no próprio buffer.

#include <QStringList>
#include <array>
#include <vector>

// Passa-altas Butterworth de 4ª ordem (duas biquads): tira ronco de vento, ar, ventilador.
class FiltroGraves
{
public:
    static const std::array<int, 4> Cortes;   // Hz por nível; 0 = desligado
    static QStringList nomes();

    FiltroGraves(int taxa, int canais, int corte);
    bool serve(int taxa, int canais, int corte) const;
    void aplicar(qint16 *amostras, int quadros);

private:
    int m_taxa, m_canais, m_corte;
    double m_coef[2][5];
    std::vector<std::array<std::array<double, 4>, 2>> m_estado;   // [canal][seção][x1 x2 y1 y2]
};

// Subtração espectral (Wiener com "decisão dirigida") para chiado constante de fundo.
class RedutorChiado
{
public:
    static QStringList nomes();

    RedutorChiado(int taxa, int canais, int nivel);
    ~RedutorChiado();
    bool serve(int taxa, int canais, int nivel) const;
    void aplicar(qint16 *amostras, int quadros);

private:
    struct Canal;
    int m_taxa, m_canais, m_nivel;
    std::vector<Canal *> m_canaisDados;
};
