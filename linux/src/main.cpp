#include "bandeja.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSocketNotifier>
#include <csignal>
#include <sys/socket.h>
#include <unistd.h>

namespace {
int g_sinal[2];
void aoSinal(int)
{
    char c = 1;
    [[maybe_unused]] auto n = ::write(g_sinal[1], &c, 1);   // só isso é seguro dentro do tratador
}
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName("MicCast");
    QApplication::setApplicationName("miccast");
    QApplication::setApplicationDisplayName("MicCast");
    QApplication::setApplicationVersion(APP_VERSION);
    QApplication::setDesktopFileName("miccast");
    QApplication::setQuitOnLastWindowClosed(false);

    QCommandLineParser linha;
    linha.setApplicationDescription("MicCast — transmite o microfone para o celular e grava no PC.");
    linha.addHelpOption();
    linha.addVersionOption();
    const QCommandLineOption optGravar("gravar",
        "Já começa a gravar no PC (formato, filtros e pasta da aba Gravação). "
        "Se o MicCast já estiver aberto, manda ele começar a gravar.");
    const QCommandLineOption optOculto("oculto", "Inicia só na bandeja, sem abrir a janela.");
    linha.addOption(optGravar);
    linha.addOption(optOculto);
    linha.process(app);
    const bool gravar = linha.isSet(optGravar);

    // uma instância só: a segunda apenas avisa a primeira (mostrar janela ou começar a gravar)
    const QString nome = "miccast-" + qEnvironmentVariable("USER");
    {
        QLocalSocket s;
        s.connectToServer(nome);
        if (s.waitForConnected(500)) {
            s.write(gravar ? "gravar" : "mostrar");
            s.waitForBytesWritten(500);
            s.disconnectFromServer();
            return 0;
        }
    }
    QLocalServer::removeServer(nome);
    QLocalServer unico;
    unico.listen(nome);

    Bandeja bandeja;
    QObject::connect(&unico, &QLocalServer::newConnection, &bandeja, [&] {
        while (QLocalSocket *c = unico.nextPendingConnection()) {
            auto tratar = [c, &bandeja] {
                const QByteArray pedido = c->readAll().trimmed();
                if (pedido.isEmpty())
                    return;
                if (pedido == "gravar")
                    bandeja.gravar(true);
                else
                    bandeja.mostrarJanela();
                c->disconnect();
                c->deleteLater();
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

    bandeja.iniciar(linha.isSet(optOculto) || gravar);   // --gravar não abre a janela
    if (gravar)
        bandeja.gravar(true);
    return app.exec();
}
