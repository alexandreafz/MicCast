#pragma once

#include <QHash>
#include <QObject>
#include <QStringList>

class QTcpServer;
class QTcpSocket;

// Servidor HTTP mínimo. Rotas (todas exigem o token em X-Token ou ?token=):
//   GET  /audio          PCM s16le cru, sem fim (cabeçalhos X-Rate e X-Canais)
//   GET  /status         JSON com volume, mudo, fonte, taxa, canais, ouvintes
//   POST /volume?v=NN    volume do microfone em % (0–150)
//   POST /mudo?v=0|1     mudo do microfone
class Servidor : public QObject
{
    Q_OBJECT
public:
    static constexpr int VolumeMax = 150;

    explicit Servidor(QObject *parent = nullptr);

    bool ligar(quint16 porta);
    void desligar();
    bool ligado() const;
    QString erro() const { return m_erro; }
    quint16 porta() const { return m_porta; }

    void definirToken(const QString &t) { m_token = t; }
    QString token() const { return m_token; }
    int taxa() const { return m_taxa; }
    int canais() const { return m_canais; }
    void definirFormato(int taxa, int canais) { m_taxa = taxa; m_canais = canais; }
    QString fonte() const { return m_fonte; }
    void definirFonte(const QString &f) { m_fonte = f; }

    QStringList ouvintes() const { return m_ouvintes.values(); }

    // ao conectar um celular: tira o mudo e sobe a potência para 100% se estiver abaixo
    void definirAtivarAoConectar(bool v) { m_ativarAoConectar = v; }
    bool ativarAoConectar() const { return m_ativarAoConectar; }
    QString garantirMicrofone();   // devolve o que foi feito ("" = nada)

    // microfone (pactl). Volume -1 = não foi possível ler.
    int volume() const;
    bool mudo() const;
    bool definirVolume(int v);
    bool definirMudo(bool m);
    QString nomeFonte() const;

signals:
    void estadoMudou();               // ligou/desligou/erro
    void ouvintesMudaram();
    void ouvinteEntrou(const QString &ip);
    void microfoneMudou();            // volume ou mudo alterado (celular ou ativação automática)
    void microfoneAtivado(const QString &oQueFez);

private:
    void novaConexao();
    void tratar(QTcpSocket *s, const QByteArray &metodo, const QString &caminho,
                const QHash<QString, QString> &qs, const QString &tokenCab);
    void responderJson(QTcpSocket *s, int codigo, const QByteArray &json);
    void transmitir(QTcpSocket *s);
    QByteArray statusJson() const;

    QTcpServer *m_srv;
    QString m_erro;
    quint16 m_porta = 0;
    QString m_token;
    QString m_fonte = "@DEFAULT_SOURCE@";
    int m_taxa = 48000;
    int m_canais = 1;
    bool m_ativarAoConectar = true;
    QHash<QTcpSocket *, QString> m_ouvintes;
};
