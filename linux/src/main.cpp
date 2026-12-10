#include "bandeja.h"
#include "dsp.h"
#include "gravador.h"
#include "servidor.h"
#include "traducao.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QLocalServer>
#include <QLocalSocket>
#include <QSettings>
#include <QLibraryInfo>
#include <QSocketNotifier>
#include <QTranslator>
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
    if (!Traducao::ingles()) {
        auto *qt = new QTranslator(QCoreApplication::instance());
        if (qt->load("qtbase_pt_BR", QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
            QCoreApplication::installTranslator(qt);
    }
    QCoreApplication::setOrganizationName("MicCast");
    QCoreApplication::setApplicationName("miccast");
    QCoreApplication::setApplicationVersion(APP_VERSION);
}

// cada opção vale em português e em inglês; a ajuda mostra primeiro a do idioma da interface
QStringList nomes(const char *pt, const char *en)
{
    if (QByteArray(pt) == en)
        return {QString::fromLatin1(pt)};
    return Traducao::ingles() ? QStringList{QString::fromLatin1(en), QString::fromLatin1(pt)}
                              : QStringList{QString::fromLatin1(pt), QString::fromLatin1(en)};
}

struct Opcoes
{
    QCommandLineOption gravar{nomes("gravar", "record"),
        T("Já começa a gravar no PC (formato, filtros e pasta da aba Gravação). Se o MicCast já estiver aberto, manda ele começar a gravar.")};
    QCommandLineOption oculto{nomes("oculto", "hidden"), T("Inicia só na bandeja, sem abrir a janela.")};
    QCommandLineOption status{nomes("status", "status"),
                              T("Mostra o microfone, a configuração da gravação e a transmissão.")};
    QCommandLineOption potencia{nomes("potencia", "gain"), T("Potência do microfone, de 0 a 150 (%)."), "N"};
    QCommandLineOption filtro{nomes("filtro", "filter"),
                              T("Filtro de ruído grave (vento, ar, ronco): desligado, leve, medio, forte (ou 0–3)."),
                              T("nível")};
    QCommandLineOption redutor{nomes("redutor", "denoise"),
                               T("Redutor de chiado: desligado, leve, medio, forte (ou 0–3)."), T("nível")};

    void registrar(QCommandLineParser &p)
    {
        p.setApplicationDescription(
            T("MicCast — transmite o microfone para o celular e grava no PC.\nSem o programa aberto, --status/--potencia/--filtro/--redutor só consultam ou salvam\na configuração (sem abrir janela). Com ele aberto, valem na hora.\nEx.: miccast --filtro forte --redutor medio --potencia 20 --gravar"));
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
    const QStringList pt = {"desligado", "leve", "medio", "forte"};
    const QStringList en = {"off", "light", "medium", "strong"};
    if (pt.contains(t))
        return int(pt.indexOf(t));
    if (en.contains(t))
        return int(en.indexOf(t));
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
            erro(T("--potencia precisa ser um número de 0 a %1").arg(Servidor::VolumeMax));
            return false;
        }
        cmds << QString("potencia %1").arg(n);
    }
    for (auto [opt, nome] : {std::pair{&o.filtro, "filtro"}, std::pair{&o.redutor, "redutor"}}) {
        if (!p.isSet(*opt))
            continue;
        const int n = nivel(p.value(*opt));
        if (n < 0) {
            const QString mostrado = !Traducao::ingles() ? QString(nome) : nome == QString("filtro") ? "filter" : "denoise";
            erro(T("--%1 aceita desligado, leve, medio, forte (ou 0 a 3)").arg(mostrado));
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
                std::printf("%s\n", qPrintable(T("Potência do microfone: %1%").arg(srv.volume())));
            } else {
                erro(T("não foi possível mudar a potência (pactl)"));
                r = 1;
            }
        } else if (cmd == "filtro" || cmd == "redutor") {
            s.setValue("gravacao/" + cmd, n);
        } else if (cmd == "status") {
            const int v = srv.volume();
            auto linha = [](const QString &t) { std::printf("%s\n", qPrintable(t)); };
            linha(T("MicCast %1 — não está aberto").arg(APP_VERSION));
            linha(T("Microfone:   %1 — potência %2, mudo: %3")
                      .arg(srv.nomeFonte(), v >= 0 ? QString("%1%").arg(v) : "?", srv.mudo() ? T("SIM") : T("não")));
            linha(T("Gravação:    parada (configuração salva para a próxima)"));
            linha(T("  Formato:   ") + Gravador::nomesFormatos().value(qBound(0, s.value("gravacao/formato", 0).toInt(), 1)));
            linha(T("  Filtro de ruído grave: ")
                  + FiltroGraves::nomes().value(qBound(0, s.value("gravacao/filtro", 0).toInt(), 3)));
            linha(T("  Redutor de chiado:     ")
                  + RedutorChiado::nomes().value(qBound(0, s.value("gravacao/redutor", 0).toInt(), 3)));
            linha(T("  Pasta:     ") + s.value("gravacao/pasta", Gravador::pastaPadrao()).toString());
            linha(T("Transmissão: desligada (programa fechado)"));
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
        temGravar |= a == "--gravar" || a == "--record";
        for (const char *o : {"--status", "--potencia", "--gain", "--filtro", "--filter", "--redutor", "--denoise"})
            soTerminal |= a == o || a.startsWith(QByteArray(o) + '=');
        soTerminal |= a == "-h" || a == "--help" || a == "--help-all" || a == "-v" || a == "--version";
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

    // Sem tela (ex.: SSH sem -X, serviço): roda só o servidor e a gravação, sem janela nem bandeja
    const bool semTela = qEnvironmentVariableIsEmpty("DISPLAY") && qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")
                         && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM");
    if (semTela) {
        qputenv("QT_QPA_PLATFORM", "offscreen");
        qputenv("QT_LOGGING_RULES", "qt.core.qobject.connect=false");   // aviso inofensivo da bandeja sem tela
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

    if (semTela)
        std::fprintf(stderr, "%s\n",
                     qPrintable(T("MicCast: sem tela — rodando só o servidor e a gravação (sem janela nem bandeja).\n"
                                  "Para continuar depois de sair da SSH: systemd-run --user --unit=miccast miccast")));
    bandeja.iniciar(linha.isSet(o.oculto) || gravar || semTela);   // --gravar e sem tela: não abre a janela
    if (gravar)
        bandeja.gravar(true);
    return app.exec();
}
