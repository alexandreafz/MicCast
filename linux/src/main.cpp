#include "bandeja.h"

#include <QApplication>
#include <QLocalServer>
#include <QLocalSocket>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QApplication::setOrganizationName("MicCast");
    QApplication::setApplicationName("miccast");
    QApplication::setApplicationDisplayName("MicCast");
    QApplication::setApplicationVersion(APP_VERSION);
    QApplication::setDesktopFileName("miccast");
    QApplication::setQuitOnLastWindowClosed(false);

    // uma instância só: a segunda apenas pede para a primeira mostrar a janela
    const QString nome = "miccast-" + qEnvironmentVariable("USER");
    {
        QLocalSocket s;
        s.connectToServer(nome);
        if (s.waitForConnected(500)) {
            s.write("mostrar");
            s.waitForBytesWritten(500);
            return 0;
        }
    }
    QLocalServer::removeServer(nome);
    QLocalServer unico;
    unico.listen(nome);

    Bandeja bandeja;
    QObject::connect(&unico, &QLocalServer::newConnection, &bandeja, [&] {
        while (QLocalSocket *c = unico.nextPendingConnection()) {
            c->deleteLater();
            bandeja.mostrarJanela();
        }
    });
    bandeja.iniciar(app.arguments().contains("--oculto"));
    return app.exec();
}
