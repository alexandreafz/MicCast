#include "servidor.h"
#include "traducao.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QRegularExpression>
#include <QSharedPointer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>

namespace {

constexpr int LimiteCabecalho = 8192;
constexpr qint64 LimiteFila = 1024 * 1024;  // ~10 s de áudio parado no socket = cliente travado

QString pactl(const QStringList &args, bool *ok = nullptr)
{
    QProcess p;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert("LC_ALL", "C");   // saída em inglês, fácil de ler
    p.setProcessEnvironment(env);
    p.start("pactl", args);
    const bool fim = p.waitForFinished(3000);
    const bool certo = fim && p.exitStatus() == QProcess::NormalExit && p.exitCode() == 0;
    if (!fim)
        p.kill();
    if (ok)
        *ok = certo;
    return QString::fromUtf8(p.readAllStandardOutput());
}

bool tokenIgual(const QString &a, const QString &b)
{
    const QByteArray x = a.toUtf8(), y = b.toUtf8();
    if (x.size() != y.size() || y.isEmpty())
        return false;
    char d = 0;
    for (int i = 0; i < x.size(); ++i)
        d |= x[i] ^ y[i];
    return d == 0;
}

const char *textoCodigo(int c)
{
    switch (c) {
    case 200: return "OK";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 404: return "Not Found";
    default: return "Internal Server Error";
    }
}

}

Servidor::Servidor(QObject *parent) : QObject(parent), m_srv(new QTcpServer(this))
{
    connect(m_srv, &QTcpServer::newConnection, this, &Servidor::novaConexao);
}

bool Servidor::ligar(quint16 porta)
{
    desligar();
    m_porta = porta;
    m_erro.clear();
    if (!m_srv->listen(QHostAddress::Any, porta)) {
        m_erro = T("não foi possível abrir a porta %1: %2").arg(porta).arg(m_srv->errorString());
        emit estadoMudou();
        return false;
    }
    emit estadoMudou();
    return true;
}

void Servidor::desligar()
{
    const bool estava = m_srv->isListening();
    m_erro.clear();
    m_srv->close();
    // derruba quem estiver conectado (o processo parec morre junto)
    const auto socks = m_srv->findChildren<QTcpSocket *>();
    for (QTcpSocket *s : socks)
        s->abort();
    if (estava)
        emit estadoMudou();
}

bool Servidor::ligado() const { return m_srv->isListening(); }

void Servidor::novaConexao()
{
    while (QTcpSocket *s = m_srv->nextPendingConnection()) {
        s->setParent(m_srv);
        s->setSocketOption(QAbstractSocket::LowDelayOption, 1);
        s->setSocketOption(QAbstractSocket::KeepAliveOption, 1);
        auto buf = QSharedPointer<QByteArray>::create();
        auto *prazo = new QTimer(s);
        prazo->setSingleShot(true);
        connect(prazo, &QTimer::timeout, s, &QTcpSocket::abort);
        prazo->start(10000);
        connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        connect(s, &QTcpSocket::readyRead, this, [this, s, buf, prazo] {
            if (!prazo->isActive())
                return;   // pedido já tratado; ignora o resto
            buf->append(s->readAll());
            const int fim = buf->indexOf("\r\n\r\n");
            if (fim < 0) {
                if (buf->size() > LimiteCabecalho)
                    s->abort();
                return;
            }
            prazo->stop();
            const QList<QByteArray> linhas = buf->left(fim).split('\n');
            const QList<QByteArray> partes = linhas.value(0).trimmed().split(' ');
            if (partes.size() < 2) {
                s->abort();
                return;
            }
            QString tokenCab;
            for (int i = 1; i < linhas.size(); ++i) {
                const QByteArray l = linhas[i].trimmed();
                if (l.toLower().startsWith("x-token:"))
                    tokenCab = QString::fromUtf8(l.mid(8).trimmed());
            }
            const QUrl url(QString::fromUtf8(partes[1]));
            QHash<QString, QString> qs;
            for (const auto &[k, v] : QUrlQuery(url).queryItems(QUrl::FullyDecoded))
                qs.insert(k, v);
            tratar(s, partes[0], url.path(), qs, tokenCab);
        });
    }
}

void Servidor::tratar(QTcpSocket *s, const QByteArray &metodo, const QString &caminho,
                      const QHash<QString, QString> &qs, const QString &tokenCab)
{
    if (caminho == "/") {
        const QByteArray r = "HTTP/1.0 200 OK\r\nContent-Type: text/plain\r\n"
                             "Content-Length: 11\r\nConnection: close\r\n\r\nMicCast ok\n";
        s->write(r);
        s->disconnectFromHost();
        return;
    }
    if (!tokenIgual(tokenCab.isEmpty() ? qs.value("token") : tokenCab, m_token)) {
        responderJson(s, 401, R"({"erro":"token inválido"})");
        return;
    }
    if (metodo == "GET" && caminho == "/status") {
        responderJson(s, 200, statusJson());
    } else if (metodo == "GET" && caminho == "/audio") {
        transmitir(s, qs);
    } else if (metodo == "POST" && (caminho == "/volume" || caminho == "/mudo")) {
        const QString v = qs.value("v");
        bool ok = false;
        if (caminho == "/volume") {
            const int n = v.toInt(&ok);
            if (ok)
                ok = definirVolume(n);
        } else {
            ok = definirMudo(v == "1" || v == "true" || v == "sim");
        }
        if (ok)
            emit microfoneMudou();
        responderJson(s, ok ? 200 : 500, ok ? statusJson() : R"({"erro":"pactl falhou"})");
    } else {
        responderJson(s, 404, R"({"erro":"rota inexistente"})");
    }
}

void Servidor::responderJson(QTcpSocket *s, int codigo, const QByteArray &json)
{
    QByteArray r = QString("HTTP/1.0 %1 %2\r\nContent-Type: application/json\r\n"
                           "Content-Length: %3\r\nConnection: close\r\n\r\n")
                       .arg(codigo).arg(textoCodigo(codigo)).arg(json.size()).toLatin1();
    s->write(r + json);
    s->disconnectFromHost();
}

QByteArray Servidor::statusJson() const
{
    QJsonObject o{{"volume", volume()},     {"mudo", mudo()},
                  {"fonte", nomeFonte()},   {"taxa", m_taxa},
                  {"canais", m_canais},     {"ouvintes", int(m_ouvintes.size())},
                  {"volumeMax", VolumeMax}, {"versao", APP_VERSION}};
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

QString Servidor::aplicarAoConectar(bool desmutar, int vol)
{
    QStringList feito;
    if (desmutar && mudo() && definirMudo(false))
        feito << T("mudo desligado");
    if (vol >= 0) {
        const int v = volume();
        if (v != vol && definirVolume(vol))
            feito << T("potência %1% → %2%").arg(v).arg(qBound(0, vol, int(VolumeMax)));
    }
    if (feito.isEmpty())
        return {};
    const QString t = feito.join(", ");
    emit microfoneMudou();
    emit microfoneAtivado(t);
    return t;
}

void Servidor::transmitir(QTcpSocket *s, const QHash<QString, QString> &qs)
{
    bool temVol = false;
    const int vol = qs.value("volume").toInt(&temVol);
    aplicarAoConectar(qs.value("desmutar") == "1", temVol ? vol : -1);

    auto *proc = new QProcess(s);
    proc->setStandardErrorFile(QProcess::nullDevice());
    proc->start("parec", {"--raw", "--format=s16le", QString("--rate=%1").arg(m_taxa),
                          QString("--channels=%1").arg(m_canais), "--latency-msec=40",
                          "--client-name=MicCast", "--device=" + m_fonte});
    if (!proc->waitForStarted(3000)) {
        responderJson(s, 500, R"({"erro":"não foi possível iniciar o parec"})");
        return;
    }
    s->write(QString("HTTP/1.0 200 OK\r\nContent-Type: application/octet-stream\r\n"
                     "X-Formato: s16le\r\nX-Rate: %1\r\nX-Canais: %2\r\n"
                     "Cache-Control: no-store\r\nConnection: close\r\n\r\n")
                 .arg(m_taxa).arg(m_canais).toLatin1());

    const QString ip = s->peerAddress().toString().remove("::ffff:");
    m_ouvintes.insert(s, ip);
    emit ouvintesMudaram();
    emit ouvinteEntrou(ip);

    connect(proc, &QProcess::readyReadStandardOutput, s, [s, proc] {
        const QByteArray d = proc->readAllStandardOutput();
        if (s->bytesToWrite() > LimiteFila) {
            s->abort();   // celular parou de ler: libera o microfone
            return;
        }
        s->write(d);
    });
    connect(proc, &QProcess::finished, s, [s] { s->disconnectFromHost(); });
    connect(s, &QTcpSocket::disconnected, this, [this, s, proc] {
        proc->kill();
        proc->waitForFinished(1000);
        if (m_ouvintes.remove(s))
            emit ouvintesMudaram();
    });
}

int Servidor::volume() const
{
    bool ok = false;
    const QString r = pactl({"get-source-volume", m_fonte}, &ok);
    const auto m = QRegularExpression("(\\d+)%").match(r);
    return ok && m.hasMatch() ? m.captured(1).toInt() : -1;
}

bool Servidor::mudo() const
{
    return pactl({"get-source-mute", m_fonte}).contains("yes", Qt::CaseInsensitive);
}

bool Servidor::definirVolume(int v)
{
    bool ok = false;
    pactl({"set-source-volume", m_fonte, QString("%1%").arg(qBound(0, v, VolumeMax))}, &ok);
    return ok;
}

bool Servidor::definirMudo(bool m)
{
    bool ok = false;
    pactl({"set-source-mute", m_fonte, m ? "1" : "0"}, &ok);
    return ok;
}

QString Servidor::nomeFonte() const
{
    if (m_fonte == "@DEFAULT_SOURCE@") {
        bool ok = false;
        const QString n = pactl({"get-default-source"}, &ok).trimmed();
        if (ok && !n.isEmpty())
            return n;
    }
    return m_fonte;
}
