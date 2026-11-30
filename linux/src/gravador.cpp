#include "gravador.h"
#include "traducao.h"

#include "dsp.h"
#include "oggopus.h"

#include <QDir>
#include <QProcess>
#include <QStandardPaths>
#include <QtEndian>
#include <algorithm>
#include <cstdlib>

Gravador::Gravador(QObject *parent) : QObject(parent) {}

Gravador::~Gravador()
{
    parar();
}

QStringList Gravador::nomesFormatos()
{
    return {T("WAV (sem perda, ~340 MB por hora)"), T("Opus (compacto, ~14 MB por hora)")};
}

QString Gravador::pastaPadrao()
{
    QString musica = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    if (musica.isEmpty())
        musica = QDir::homePath();
    return musica + "/MicCast";
}

bool Gravador::iniciar(const QString &pasta, const QString &fonte, int taxa, int canais, int formato)
{
    parar();
    m_erro.clear();
    m_taxa = taxa;
    m_canais = canais;
    if (!QDir().mkpath(pasta)) {
        m_erro = T("não foi possível criar a pasta ") + pasta;
        emit estadoMudou();
        return false;
    }
    const QString base = "MicCast-" + QDateTime::currentDateTime().toString("yyyy-MM-dd-HHmmss");
    m_opus.reset();
    if (formato == Opus) {
        m_opus = std::make_unique<OggOpus>();
        const QString caminho = QDir(pasta).filePath(base + ".opus");
        m_arquivo.setFileName(caminho);   // só para nome/último arquivo; quem escreve é o OggOpus
        if (!m_opus->abrir(caminho, taxa, canais, &m_erro)) {
            m_opus.reset();
            emit estadoMudou();
            return false;
        }
    }
    const QString nome = base + ".wav";
    if (!m_opus)
        m_arquivo.setFileName(QDir(pasta).filePath(nome));
    if (!m_opus && !m_arquivo.open(QIODevice::ReadWrite | QIODevice::Truncate)) {
        m_erro = T("não foi possível criar ") + m_arquivo.fileName();
        emit estadoMudou();
        return false;
    }
    m_dados = 0;
    m_resto.clear();
    m_filtro.reset();
    m_redutor.reset();
    if (!m_opus)
        escreverCabecalho();

    m_proc = new QProcess(this);
    m_proc->setStandardErrorFile(QProcess::nullDevice());
    connect(m_proc, &QProcess::readyReadStandardOutput, this, &Gravador::ler);
    connect(m_proc, &QProcess::finished, this, [this] {
        if (m_proc) {   // terminou sozinho (microfone sumiu?)
            m_erro = T("a captura do microfone parou");
            parar();
        }
    });
    m_proc->start("parec", {"--raw", "--format=s16le", QString("--rate=%1").arg(taxa),
                            QString("--channels=%1").arg(canais), "--latency-msec=40",
                            "--client-name=MicCast (gravação)", "--device=" + fonte});
    if (!m_proc->waitForStarted(3000)) {
        m_erro = T("não foi possível iniciar o parec");
        m_proc->deleteLater();
        m_proc = nullptr;
        if (m_opus) {
            m_opus->fechar();
            m_opus.reset();
        }
        m_arquivo.remove();
        emit estadoMudou();
        return false;
    }
    m_relogio.start();
    m_ultimoCabecalho = 0;
    emit estadoMudou();
    return true;
}

void Gravador::ler()
{
    if (!m_proc)
        return;
    QByteArray d = m_resto + m_proc->readAllStandardOutput();
    const int quadro = 2 * m_canais;
    const int util = int(d.size() / quadro) * quadro;
    m_resto = d.mid(util);
    d.truncate(util);
    if (d.isEmpty())
        return;
    auto *a = reinterpret_cast<qint16 *>(d.data());   // s16le: mesma ordem dos bytes do PC (x86)
    const int quadros = util / quadro;

    const int corte = FiltroGraves::Cortes[std::clamp(m_nivelFiltro, 0, 3)];
    if (corte > 0) {
        if (!m_filtro || !m_filtro->serve(m_taxa, m_canais, corte))
            m_filtro = std::make_unique<FiltroGraves>(m_taxa, m_canais, corte);
        m_filtro->aplicar(a, quadros);
    } else {
        m_filtro.reset();
    }
    const int nr = std::clamp(m_nivelRedutor, 0, 3);
    if (nr > 0) {
        if (!m_redutor || !m_redutor->serve(m_taxa, m_canais, nr))
            m_redutor = std::make_unique<RedutorChiado>(m_taxa, m_canais, nr);
        m_redutor->aplicar(a, quadros);
    } else {
        m_redutor.reset();
    }

    int pico = 0;
    for (int i = 0; i < quadros * m_canais; i++)
        pico = std::max(pico, std::abs(int(a[i])));
    m_nivel = pico / 32768.f;

    if (m_opus) {
        if (!m_opus->escrever(a, quadros)) {
            m_erro = T("erro ao gravar no disco (cheio?)");
            parar();
            return;
        }
        m_dados = m_opus->bytes();
        return;
    }
    if (m_arquivo.write(d) != d.size()) {
        m_erro = T("erro ao gravar no disco (cheio?)");
        parar();
        return;
    }
    m_dados += d.size();
    if (m_relogio.elapsed() - m_ultimoCabecalho > 2000) {   // arquivo sempre tocável
        escreverCabecalho();
        m_arquivo.flush();
        m_ultimoCabecalho = m_relogio.elapsed();
    }
}

void Gravador::escreverCabecalho()
{
    const qint64 pos = m_arquivo.pos();
    const quint32 d = quint32(std::min<qint64>(m_dados, 0xFFFFFFFFLL - 36));
    QByteArray h(44, 0);
    auto put32 = [&](int o, quint32 v) { qToLittleEndian(v, h.data() + o); };
    auto put16 = [&](int o, quint16 v) { qToLittleEndian(v, h.data() + o); };
    h.replace(0, 4, "RIFF");
    put32(4, 36 + d);
    h.replace(8, 8, "WAVEfmt ");
    put32(16, 16);
    put16(20, 1);
    put16(22, quint16(m_canais));
    put32(24, quint32(m_taxa));
    put32(28, quint32(m_taxa * m_canais * 2));
    put16(32, quint16(m_canais * 2));
    put16(34, 16);
    h.replace(36, 4, "data");
    put32(40, d);
    m_arquivo.seek(0);
    m_arquivo.write(h);
    m_arquivo.seek(pos == 0 ? 44 : pos);
}

void Gravador::parar()
{
    if (!m_proc)
        return;
    QProcess *p = m_proc;
    m_proc = nullptr;
    p->disconnect(this);
    p->kill();
    p->waitForFinished(1000);
    p->deleteLater();
    if (m_opus) {
        m_opus->fechar();
        m_opus.reset();
    } else {
        escreverCabecalho();
        m_arquivo.close();
    }
    m_ultimo = m_arquivo.fileName();
    m_nivel = 0;
    m_filtro.reset();
    m_redutor.reset();
    emit estadoMudou();
}
