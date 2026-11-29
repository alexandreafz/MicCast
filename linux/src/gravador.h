#pragma once

#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QObject>
#include <memory>

class QProcess;
class FiltroGraves;
class RedutorChiado;
class OggOpus;

// Grava o microfone direto no PC em WAV 16 bits, com filtro de graves e redutor de chiado
// opcionais (os mesmos do app). Independe da transmissão para o celular.
class Gravador : public QObject
{
    Q_OBJECT
public:
    explicit Gravador(QObject *parent = nullptr);
    ~Gravador() override;

    static QString pastaPadrao();

    enum Formato { Wav = 0, Opus = 1 };
    static QStringList nomesFormatos();

    bool iniciar(const QString &pasta, const QString &fonte, int taxa, int canais, int formato = Wav);
    void parar();
    bool gravando() const { return m_proc != nullptr; }

    // podem mudar durante a gravação
    void definirNivelFiltro(int n) { m_nivelFiltro = n; }
    void definirNivelRedutor(int n) { m_nivelRedutor = n; }

    qint64 segundos() const { return gravando() ? m_relogio.elapsed() / 1000 : 0; }
    qint64 bytes() const { return m_dados; }
    float nivel() const { return m_nivel; }   // pico recente, 0..1
    QString arquivoAtual() const { return m_arquivo.fileName(); }
    QString ultimoArquivo() const { return m_ultimo; }
    QString erro() const { return m_erro; }

signals:
    void estadoMudou();

private:
    void ler();
    void escreverCabecalho();

    QProcess *m_proc = nullptr;
    QFile m_arquivo;
    QByteArray m_resto;   // byte solto entre leituras (quadro incompleto)
    qint64 m_dados = 0;
    qint64 m_ultimoCabecalho = 0;
    int m_taxa = 48000, m_canais = 1;
    int m_nivelFiltro = 0, m_nivelRedutor = 0;
    std::unique_ptr<FiltroGraves> m_filtro;
    std::unique_ptr<RedutorChiado> m_redutor;
    std::unique_ptr<OggOpus> m_opus;   // só no formato Opus; o WAV segue pelo m_arquivo
    QElapsedTimer m_relogio;
    float m_nivel = 0;
    QString m_ultimo, m_erro;
};
