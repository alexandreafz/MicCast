#pragma once

#include <QByteArray>
#include <QFile>
#include <QString>

struct OpusEncoder;

// Grava Ogg Opus (.opus) com libopus + libogg. As páginas vão para o disco a cada ~1 s,
// então um arquivo interrompido (queda de energia, programa morto) toca até o último segundo.
class OggOpus
{
public:
    static constexpr int BitrateVoz = 32000;   // ~14 MB por hora em mono

    OggOpus() = default;
    ~OggOpus();

    // taxa: 8000, 12000, 16000, 24000 ou 48000
    bool abrir(const QString &caminho, int taxa, int canais, QString *erro);
    bool escrever(const qint16 *amostras, int quadros);   // PCM intercalado
    void fechar();
    qint64 bytes() const { return m_bytes; }

private:
    bool codificarQuadro(const qint16 *pcm, bool fim);
    bool gravarPaginas(bool forcar);

    QFile m_arq;
    OpusEncoder *m_enc = nullptr;
    void *m_stream = nullptr;   // ogg_stream_state (escondido para não puxar ogg.h)
    int m_taxa = 48000, m_canais = 1, m_quadro = 960, m_preSkip = 0;
    QByteArray m_pendente;      // amostras que ainda não completam um quadro de 20 ms
    qint64 m_granulo = 0, m_pacote = 0, m_bytes = 0;
    int m_pacotesNaPagina = 0;
};
