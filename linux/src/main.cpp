#include "bandeja.h"
#include "dsp.h"
#include "gravador.h"
#include "servidor.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSettings>
#include <QSocketNotifier>
#include <csignal>
#include <memory>
#include <cstdio>
#include <sys/socket.h>
#include <unistd.h>

namespace {

int g_sinal[2];
void aoSinal(int)
{
    char c = 1;
    [[maybe_unused]] auto n = ::write(g_sinal[1], &c, 1);   // só isso é seguro dentro do tratador
}

QString nomeInstancia()
{
    return "miccast-" + qEnvironmentVariable("USER");
}

void configurarApp()
{
    QCoreApplication::setOrganizationName("MicCast");
    QCoreApplication::setApplicationName("miccast");
    QCoreApplication::setApplicationVersion(APP_VERSION);
}

struct Opcoes
{
    QCommandLineOption gravar{"gravar",
        "Já começa a gravar no PC (formato, filtros e pasta da aba Gravação). "
        "Se o MicCast já estiver aberto, manda ele começar a gravar."};
    QCommandLineOption oculto{"oculto", "Inicia só na bandeja, sem abrir a janela."};
    QCommandLineOption status{"status", "Mostra o microfone, a configuração da gravação e a transmissão."};
    QCommandLineOption potencia{"potencia", "Potência do microfone, de 0 a 150 (%).", "N"};
    QCommandLineOption filtro{"filtro", "Filtro de ruído grave (vento, ar, ronco): desligado, leve, medio, forte (ou 0–3).",
                              "nível"};
    QCommandLineOption redutor{"redutor", "Redutor de chiado: desligado, leve, medio, forte (ou 0–3).", "nível"};

    void registrar(QCommandLineParser &p)
    {
        p.setApplicationDescription(
            "MicCast — transmite o microfone para o celular e grava no PC.\n"
            "Sem o programa aberto, --status/--potencia/--filtro/--redutor só consultam ou salvam\n"
            "a configuração (sem abrir janela). Com ele aberto, valem na hora.\n"
            "Ex.: miccast --filtro forte --redutor medio --potencia 20 --gravar");
        p.addHelpOption();
        p.addVersionOption();
        for (auto *o : {&gravar, &oculto, &status, &potencia, &filtro, &redutor})
            p.addOption(*o);
    }
};

// "desligado|leve|medio|forte" ou 0–3; -1 = inválido
int nivel(QString t)
{
    t = t.trimmed().toLower();
    t.replace("é", "e");
    const QStringList nomes = {"desligado", "leve", "medio", "forte"};
    if (nomes.contains(t))
        return int(nomes.indexOf(t));
    bool ok = false;
    const int n = t.toInt(&ok);
    return ok && n >= 0 && n <= 3 ? n : -1;
}

void erro(const QString &m)
{
    std::fprintf(stderr, "miccast: %s\n", qPrintable(m));
}

// Converte as opções em comandos ("potencia 20", "filtro 3"...); false = valor inválido
bool montarComandos(const QCommandLineParser &p, Opcoes &o, QStringList &cmds)
{
    if (p.isSet(o.potencia)) {
        QString v = p.value(o.potencia).trimmed();
        v.remove('%');
        bool ok = false;
        const int n = v.toInt(&ok);
        if (!ok || n < 0 || n > Servidor::VolumeMax) {
            erro(QString("--potencia precisa ser um número de 0 a %1").arg(Servidor::VolumeMax));
            return false;
        }
        cmds << QString("potencia %1").arg(n);
    }
    for (auto [opt, nome] : {std::pair{&o.filtro, "filtro"}, std::pair{&o.redutor, "redutor"}}) {
        if (!p.isSet(*opt))
            continue;
        const int n = nivel(p.value(*opt));
        if (n < 0) {
            erro(QString("--%1 aceita desligado, leve, medio, forte (ou 0 a 3)").arg(nome));
            return false;
        }
        cmds << QString("%1 %2").arg(nome).arg(n);
    }
    return true;
}

// Manda os comandos para o MicCast aberto e devolve a resposta. false = não há instância aberta.
bool enviarParaAberto(const QStringList &cmds, QString *resposta)
{
    QLocalSocket s;
    s.connectToServer(nomeInstancia());
    if (!s.waitForConnected(500))
        return false;
    s.write((cmds + QStringList{"fim"}).join('\n').toUtf8() + '\n');
    s.waitForBytesWritten(1000);
    QByteArray r;
    while (s.state() == QLocalSocket::ConnectedState && s.waitForReadyRead(3000))
        r += s.readAll();
    r += s.readAll();
    if (resposta)
        *resposta = QString::fromUtf8(r).trimmed();
    return true;
}

// Programa fechado: aplica/consulta direto na configuração e no pactl, sem interface gráfica.
int semInstancia(const QStringList &cmds)
{
    QSettings s;
    Servidor srv;
    srv.definirFonte(s.value("servidor/fonte", "@DEFAULT_SOURCE@").toString());
    int r = 0;
    for (const QString &c : cmds) {
        const QString cmd = c.section(' ', 0, 0);
        const int n = c.section(' ', 1).toInt();
        if (cmd == "potencia") {
            if (srv.definirVolume(n)) {
                std::printf("Potência do microfone: %d%%\n", srv.volume());
            } else {
                erro("não foi possível mudar a potência (pactl)");
                r = 1;
            }
        } else if (cmd == "filtro" || cmd == "redutor") {
            s.setValue("gravacao/" + cmd, n);
        } else if (cmd == "status") {
            const int v = srv.volume();
            std::printf("MicCast %s — não está aberto\n", APP_VERSION);
            std::printf("Microfone:   %s — potência %s, mudo: %s\n", qPrintable(srv.nomeFonte()),
                        qPrintable(v >= 0 ? QString("%1%").arg(v) : "?"), srv.mudo() ? "SIM" : "não");
            std::printf("Gravação:    parada (configuração salva para a próxima)\n");
            std::printf("  Formato:   %s\n", qPrintable(Gravador::nomesFormatos().value(
                                                qBound(0, s.value("gravacao/formato", 0).toInt(), 1))));
            std::printf("  Filtro de ruído grave: %s\n", qPrintable(FiltroGraves::nomes().value(
                                                            qBound(0, s.value("gravacao/filtro", 0).toInt(), 3))));
            std::printf("  Redutor de chiado:     %s\n", qPrintable(RedutorChiado::nomes().value(
                                                            qBound(0, s.value("gravacao/redutor", 0).toInt(), 3))));
            std::printf("  Pasta:     %s\n",
                        qPrintable(s.value("gravacao/pasta", Gravador::pastaPadrao()).toString()));
            std::printf("Transmissão: desligada (programa fechado)\n");
        }
    }
    return r;
}

}

int main(int argc, char *argv[])
{
    // Só consulta/ajuste, sem --gravar: roda sem interface gráfica (serve até por SSH)
    bool soTerminal = false, temGravar = false;
    for (int i = 1; i < argc; i++) {
        const QByteArray a(argv[i]);
        temGravar |= a == "--gravar";
        soTerminal |= a.startsWith("--status") || a.startsWith("--potencia") || a.startsWith("--filtro")
                      || a.startsWith("--redutor") || a == "-h" || a == "--help" || a == "--help-all"
                      || a == "-v" || a == "--version";
    }
    if (soTerminal && !temGravar) {
        QCoreApplication app(argc, argv);
        configurarApp();
        QCommandLineParser linha;
        Opcoes o;
        o.registrar(linha);
        linha.process(app);
        QStringList cmds;
        if (!montarComandos(linha, o, cmds))
            return 2;
        if (linha.isSet(o.status))
            cmds << "status";
        QString resposta;
        if (enviarParaAberto(cmds, &resposta)) {
            if (!resposta.isEmpty())
                std::printf("%s\n", qPrintable(resposta));
            return 0;
        }
        return semInstancia(cmds);
    }

    QApplication app(argc, argv);
    configurarApp();
    QApplication::setApplicationDisplayName("MicCast");
    QApplication::setDesktopFileName("miccast");
    QApplication::setQuitOnLastWindowClosed(false);

    QCommandLineParser linha;
    Opcoes o;
    o.registrar(linha);
    linha.process(app);
    QStringList cmds;
    if (!montarComandos(linha, o, cmds))
        return 2;
    const bool gravar = linha.isSet(o.gravar);

    // uma instância só: a segunda apenas manda os comandos para a primeira
    {
        QString resposta;
        if (enviarParaAberto(cmds + QStringList{gravar ? "gravar" : "mostrar"}, &resposta)) {
            if (!resposta.isEmpty())
                std::printf("%s\n", qPrintable(resposta));
            return 0;
        }
    }
    // sem instância: --filtro/--redutor/--potencia valem antes de começar
    semInstancia(cmds);

    QLocalServer::removeServer(nomeInstancia());
    QLocalServer unico;
    unico.listen(nomeInstancia());

    Bandeja bandeja;
    QObject::connect(&unico, &QLocalServer::newConnection, &bandeja, [&] {
        while (QLocalSocket *c = unico.nextPendingConnection()) {
            auto buf = std::make_shared<QByteArray>();
            auto tratar = [c, buf, &bandeja] {
                buf->append(c->readAll());
                QStringList linhas = QString::fromUtf8(*buf).split('\n', Qt::SkipEmptyParts);
                for (QString &l : linhas)
                    l = l.trimmed();
                if (!linhas.contains("fim"))
                    return;   // espera o pedido completo
                linhas.removeAll("fim");
                const QString resposta = bandeja.executar(linhas);
                c->write(resposta.toUtf8() + '\n');
                c->flush();
                c->disconnectFromServer();
            };
            QObject::connect(c, &QLocalSocket::readyRead, &bandeja, tratar);
            QObject::connect(c, &QLocalSocket::disconnected, c, &QObject::deleteLater);
            if (c->bytesAvailable() > 0)
                tratar();
        }
    });

    // desligar o PC, sair da sessão, kill, Ctrl+C: sai pelo caminho normal e fecha a gravação direito
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, g_sinal) == 0) {
        auto *aviso = new QSocketNotifier(g_sinal[0], QSocketNotifier::Read, &app);
        QObject::connect(aviso, &QSocketNotifier::activated, &app, [] {
            char c;
            [[maybe_unused]] auto n = ::read(g_sinal[0], &c, 1);
            QCoreApplication::quit();
        });
        struct sigaction sa = {};
        sa.sa_handler = aoSinal;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_RESTART;
        sigaction(SIGTERM, &sa, nullptr);
        sigaction(SIGINT, &sa, nullptr);
        sigaction(SIGHUP, &sa, nullptr);
    }

    bandeja.iniciar(linha.isSet(o.oculto) || gravar);   // --gravar não abre a janela
    if (gravar)
        bandeja.gravar(true);
    return app.exec();
}
