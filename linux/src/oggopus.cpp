#include "oggopus.h"
#include "traducao.h"

#include <QtEndian>
#include <cstring>
#include <ogg/ogg.h>
#include <opus/opus.h>
#include <random>

namespace {
ogg_stream_state *st(void *p) { return static_cast<ogg_stream_state *>(p); }
}

OggOpus::~OggOpus()
{
    fechar();
}

bool OggOpus::abrir(const QString &caminho, int taxa, int canais, QString *erro)
{
    fechar();
    if (taxa != 8000 && taxa != 12000 && taxa != 16000 && taxa != 24000 && taxa != 48000) {
        *erro = T("Opus não aceita %1 Hz (use 48000)").arg(taxa);
        return false;
    }
    m_taxa = taxa;
    m_canais = canais;
    m_quadro = taxa / 50;   // 20 ms
    int e = 0;
    m_enc = opus_encoder_create(taxa, canais, OPUS_APPLICATION_AUDIO, &e);
    if (e != OPUS_OK || !m_enc) {
        *erro = QString("opus: %1").arg(opus_strerror(e));
        m_enc = nullptr;
        return false;
    }
    opus_encoder_ctl(m_enc, OPUS_SET_BITRATE(BitrateVoz * canais));
    opus_int32 atraso = 0;
    opus_encoder_ctl(m_enc, OPUS_GET_LOOKAHEAD(&atraso));
    m_preSkip = int(atraso * (48000 / taxa));   // pre-skip é sempre em 48 kHz

    m_arq.setFileName(caminho);
    if (!m_arq.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        *erro = T("não foi possível criar ") + caminho;
        opus_encoder_destroy(m_enc);
        m_enc = nullptr;
        return false;
    }
    m_stream = new ogg_stream_state;
    ogg_stream_init(st(m_stream), int(std::random_device{}() & 0x7fffffff));
    m_granulo = 0;
    m_pacote = 0;
    m_bytes = 0;
    m_pendente.clear();
    m_pacotesNaPagina = 0;

    // cabeçalho OpusHead (RFC 7845)
    QByteArray head(19, 0);
    std::memcpy(head.data(), "OpusHead", 8);
    head[8] = 1;
    head[9] = char(canais);
    qToLittleEndian<quint16>(quint16(m_preSkip), head.data() + 10);
    qToLittleEndian<quint32>(quint32(taxa), head.data() + 12);
    // ganho 0, mapeamento 0 (mono/estéreo)
    ogg_packet p{};
    p.packet = reinterpret_cast<unsigned char *>(head.data());
    p.bytes = head.size();
    p.b_o_s = 1;
    p.packetno = m_pacote++;
    ogg_stream_packetin(st(m_stream), &p);
    gravarPaginas(true);   // OpusHead sozinho na 1ª página

    // OpusTags
    const QByteArray fornecedor = "MicCast";
    QByteArray tags = "OpusTags";
    QByteArray n(4, 0);
    qToLittleEndian<quint32>(quint32(fornecedor.size()), n.data());
    tags += n + fornecedor;
    qToLittleEndian<quint32>(0, n.data());   // nenhum comentário
    tags += n;
    ogg_packet t{};
    t.packet = reinterpret_cast<unsigned char *>(tags.data());
    t.bytes = tags.size();
    t.packetno = m_pacote++;
    ogg_stream_packetin(st(m_stream), &t);
    gravarPaginas(true);
    return true;
}

bool OggOpus::escrever(const qint16 *amostras, int quadros)
{
    if (!m_enc)
        return false;
    m_pendente.append(reinterpret_cast<const char *>(amostras), quadros * m_canais * 2);
    const int tamQuadro = m_quadro * m_canais * 2;
    int usado = 0;
    while (m_pendente.size() - usado >= tamQuadro) {
        if (!codificarQuadro(reinterpret_cast<const qint16 *>(m_pendente.constData() + usado), false))
            return false;
        usado += tamQuadro;
    }
    m_pendente.remove(0, usado);
    return true;
}

bool OggOpus::codificarQuadro(const qint16 *pcm, bool fim)
{
    unsigned char saida[4000];
    const int n = opus_encode(m_enc, pcm, m_quadro, saida, sizeof saida);
    if (n < 0)
        return false;
    m_granulo += m_quadro * (48000 / m_taxa);
    ogg_packet p{};
    p.packet = saida;
    p.bytes = n;
    p.e_o_s = fim ? 1 : 0;
    p.granulepos = m_granulo + m_preSkip;
    p.packetno = m_pacote++;
    ogg_stream_packetin(st(m_stream), &p);
    // página a cada 50 pacotes (1 s): o que já foi para o disco continua tocável
    return gravarPaginas(fim || ++m_pacotesNaPagina >= 50);
}

bool OggOpus::gravarPaginas(bool forcar)
{
    ogg_page pg;
    while (forcar ? ogg_stream_flush(st(m_stream), &pg) : ogg_stream_pageout(st(m_stream), &pg)) {
        if (m_arq.write(reinterpret_cast<const char *>(pg.header), pg.header_len) != pg.header_len
            || m_arq.write(reinterpret_cast<const char *>(pg.body), pg.body_len) != pg.body_len)
            return false;
        m_bytes += pg.header_len + pg.body_len;
        m_pacotesNaPagina = 0;
    }
    if (forcar)
        m_arq.flush();
    return true;
}

void OggOpus::fechar()
{
    if (!m_enc)
        return;
    // completa o último quadro com silêncio e marca o fim do fluxo
    const int tamQuadro = m_quadro * m_canais * 2;
    m_pendente.append(QByteArray(tamQuadro - m_pendente.size() % tamQuadro, 0));
    codificarQuadro(reinterpret_cast<const qint16 *>(m_pendente.constData()), true);
    m_pendente.clear();
    opus_encoder_destroy(m_enc);
    m_enc = nullptr;
    ogg_stream_clear(st(m_stream));
    delete st(m_stream);
    m_stream = nullptr;
    m_arq.close();
}
