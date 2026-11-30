#include "bandeja.h"
#include "traducao.h"

#include "dsp.h"
#include "gravador.h"
#include "janela.h"
#include "servidor.h"

#include <QActionGroup>
#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QRandomGenerator>
#include <QSettings>
#include <QStandardPaths>
#include <QSvgRenderer>
#include <QTimer>

namespace {

QString arquivoAutostart()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
           + "/autostart/miccast.desktop";
}

QString novoToken()
{
    const QString letras = "abcdefghjkmnpqrstuvwxyz23456789";   // sem 0/o, 1/l/i
    QString t;
    for (int i = 0; i < 12; ++i)
        t += letras.at(QRandomGenerator::system()->bounded(letras.size()));
    return t;
}

const QStringList OrdemIcones = {"simbolico", "claro", "escuro", "colorido"};

}

Bandeja::Bandeja(QObject *parent)
    : QObject(parent), m_srv(new Servidor(this)), m_grav(new Gravador(this)), m_tray(new QSystemTrayIcon(this)), m_menu(new QMenu)
{
    QSettings s;
    if (s.value("servidor/token").toString().isEmpty())
        s.setValue("servidor/token", novoToken());
    m_srv->definirToken(s.value("servidor/token").toString());
    m_srv->definirFonte(s.value("servidor/fonte", "@DEFAULT_SOURCE@").toString());
    m_srv->definirFormato(s.value("servidor/taxa", 48000).toInt(), s.value("servidor/canais", 1).toInt());

    m_janela = new Janela(m_srv, m_grav);
    connect(m_janela, &Janela::ligarPedido, this, &Bandeja::ligar);
    connect(m_janela, &Janela::gravarPedido, this, &Bandeja::gravar);
    connect(m_grav, &Gravador::estadoMudou, this, [this] {
        redesenhar();
        if (!m_grav->gravando() && !m_grav->erro().isEmpty())
            m_tray->showMessage("MicCast", T("Gravação interrompida: ") + m_grav->erro(), QIcon(":/miccast.svg"), 8000);
    });
    connect(qApp, &QCoreApplication::aboutToQuit, m_grav, &Gravador::parar);   // fecha o WAV direito
    connect(m_janela, &Janela::portaPedida, this, [this](int p) {
        QSettings().setValue("servidor/porta", p);
        if (m_srv->ligado() || !m_srv->erro().isEmpty())
            ligar(true);
    });
    connect(m_janela, &Janela::novoTokenPedido, this, [this] {
        const QString t = novoToken();
        QSettings().setValue("servidor/token", t);
        m_srv->definirToken(t);
        if (m_srv->ligado())
            ligar(true);   // derruba quem usava o token antigo
        m_janela->atualizar();
    });

    // menu
    m_acaoEstado = m_menu->addAction("MicCast");
    m_acaoEstado->setEnabled(false);
    m_menu->addSeparator();
    m_menu->addAction(QIcon::fromTheme("window-new"), T("Abrir"), this, &Bandeja::mostrarJanela);
    m_acaoLigar = m_menu->addAction(T("Transmitir"));
    m_acaoLigar->setCheckable(true);
    connect(m_acaoLigar, &QAction::triggered, this, &Bandeja::ligar);
    m_acaoGravar = m_menu->addAction(QIcon::fromTheme("media-record"), T("Gravar no PC"));
    m_acaoGravar->setCheckable(true);
    connect(m_acaoGravar, &QAction::triggered, this, &Bandeja::gravar);
    QAction *aoIniciar = m_menu->addAction(T("Ligar o servidor ao iniciar"));
    aoIniciar->setCheckable(true);
    aoIniciar->setChecked(s.value("servidor/ligarAoIniciar", true).toBool());
    connect(aoIniciar, &QAction::toggled, this, [](bool v) { QSettings().setValue("servidor/ligarAoIniciar", v); });
    m_acaoMudo = m_menu->addAction(T("Microfone mudo"));
    m_acaoMudo->setCheckable(true);
    connect(m_acaoMudo, &QAction::triggered, this, [this](bool v) {
        m_srv->definirMudo(v);
        m_janela->atualizarMicrofone();
    });
    connect(m_menu, &QMenu::aboutToShow, this, [this] { m_acaoMudo->setChecked(m_srv->mudo()); });
    m_menu->addSeparator();

    m_acaoAvisar = m_menu->addAction(T("Avisar quando o celular conectar"));
    m_acaoAvisar->setCheckable(true);
    m_acaoAvisar->setChecked(s.value("avisar", true).toBool());
    connect(m_acaoAvisar, &QAction::toggled, this, [](bool v) { QSettings().setValue("avisar", v); });

    // ícone da bandeja
    m_tipoIcone = s.value("icone/tipo", "simbolico").toString();
    m_arquivoIcone = s.value("icone/arquivo").toString();
    QMenu *menuIcone = m_menu->addMenu(QIcon::fromTheme("preferences-desktop-icons"), T("Ícone da bandeja"));
    auto *grupo = new QActionGroup(this);
    const QStringList nomes = {T("Simbólico (cor do tema)"), T("Simbólico claro (painel escuro)"),
                               T("Simbólico escuro (painel claro)"), T("Logo colorido")};
    for (int i = 0; i < OrdemIcones.size(); ++i) {
        const QString tipo = OrdemIcones[i];
        QAction *a = menuIcone->addAction(nomes[i]);
        a->setCheckable(true);
        a->setChecked(m_tipoIcone == tipo);
        grupo->addAction(a);
        connect(a, &QAction::triggered, this, [this, tipo] { escolherIcone(tipo); });
    }
    menuIcone->addSeparator();
    m_acaoIconeArquivo = menuIcone->addAction(T("Escolher arquivo…"));
    m_acaoIconeArquivo->setCheckable(true);
    m_acaoIconeArquivo->setChecked(m_tipoIcone == "arquivo");
    if (!m_arquivoIcone.isEmpty())
        m_acaoIconeArquivo->setToolTip(m_arquivoIcone);
    grupo->addAction(m_acaoIconeArquivo);
    connect(m_acaoIconeArquivo, &QAction::triggered, this, [this] { escolherIcone("arquivo"); });
    menuIcone->setToolTipsVisible(true);
    qApp->installEventFilter(this);   // troca de tema → redesenha o simbólico

    // janela
    QMenu *menuJanela = m_menu->addMenu(QIcon::fromTheme("window"), T("Janela"));
    auto opcao = [&](const QString &nome, const QString &chave, bool padrao) {
        QAction *a = menuJanela->addAction(nome);
        a->setCheckable(true);
        a->setChecked(s.value(chave, padrao).toBool());
        connect(a, &QAction::toggled, this, [chave](bool v) { QSettings().setValue(chave, v); });
    };
    opcao(T("Fechar para a bandeja"), "janela/fecharBandeja", true);
    opcao(T("Minimizar para a bandeja"), "janela/minimizarBandeja", false);
    opcao(T("Iniciar oculto na bandeja"), "janela/iniciarOculto", true);
    m_acaoAutostart = menuJanela->addAction(T("Iniciar com o sistema"));
    m_acaoAutostart->setCheckable(true);
    m_acaoAutostart->setChecked(QFile::exists(arquivoAutostart()));
    connect(m_acaoAutostart, &QAction::toggled, this, &Bandeja::alternarAutostart);

    m_menu->addSeparator();
    m_menu->addAction(QIcon::fromTheme("help-about"), T("Sobre o MicCast…"), this, [this] { Janela::mostrarSobre(m_janela); });
    m_menu->addAction(QIcon::fromTheme("application-exit"), T("Sair"), qApp, &QApplication::quit);

    m_tray->setContextMenu(m_menu);
    connect(m_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason r) {
        if (r == QSystemTrayIcon::Trigger || r == QSystemTrayIcon::DoubleClick) {
            if (m_janela->isVisible() && m_janela->isActiveWindow())
                m_janela->hide();
            else
                mostrarJanela();
        } else if (r == QSystemTrayIcon::MiddleClick) {
            ligar(!m_srv->ligado());
        }
    });

    connect(m_srv, &Servidor::estadoMudou, this, &Bandeja::redesenhar);
    connect(m_srv, &Servidor::ouvintesMudaram, this, &Bandeja::redesenhar);
    connect(m_srv, &Servidor::microfoneMudou, m_janela, &Janela::atualizarMicrofone);
    connect(m_srv, &Servidor::microfoneAtivado, this, [this](const QString &t) { m_ultimaAtivacao = t; });
    connect(m_srv, &Servidor::ouvinteEntrou, this, [this](const QString &ip) {
        if (m_acaoAvisar->isChecked())
            m_tray->showMessage("MicCast",
                                T("Celular ouvindo o microfone (") + ip + ")"
                                    + (m_ultimaAtivacao.isEmpty() ? QString() : T("\nMicrofone: ") + m_ultimaAtivacao),
                                QIcon(":/miccast.svg"), 5000);
        m_ultimaAtivacao.clear();
    });
}

void Bandeja::iniciar(bool oculto)
{
    QSettings s;
    s.remove("servidor/ligado");   // antigo: lembrava o último estado; agora é a opção do menu
    if (s.value("servidor/ligarAoIniciar", true).toBool())
        ligar(true);
    if (s.value("servidor/ligarAoIniciar", true).toBool() && !m_srv->ligado()) {
        // porta ainda presa (ex.: instância anterior fechando): tenta de novo a cada 5 s por 1 min
        auto *tentativas = new int(0);
        auto *t = new QTimer(this);
        connect(t, &QTimer::timeout, this, [this, t, tentativas] {
            if (m_srv->ligado() || ++*tentativas > 12) {
                t->deleteLater();
                delete tentativas;
                return;
            }
            if (m_srv->erro().isEmpty())   // usuário desligou de propósito nesse meio tempo
                return;
            ligar(true);
        });
        t->start(5000);
    }
    redesenhar();
    m_tray->show();
    if (!oculto && !s.value("janela/iniciarOculto", true).toBool())
        mostrarJanela();
    if (!m_srv->ligado() && !m_srv->erro().isEmpty())
        m_tray->showMessage("MicCast", m_srv->erro(), QIcon(":/miccast.svg"), 8000);
}

void Bandeja::mostrarJanela()
{
    m_janela->show();
    m_janela->setWindowState((m_janela->windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
    m_janela->raise();
    m_janela->activateWindow();
}

QString Bandeja::executar(const QStringList &comandos)
{
    QStringList saida;
    for (const QString &linha : comandos) {
        const QString cmd = linha.section(' ', 0, 0), arg = linha.section(' ', 1);
        if (cmd == "potencia") {
            if (m_srv->definirVolume(arg.toInt())) {
                m_janela->atualizarMicrofone();
                saida << T("Potência do microfone: %1%").arg(m_srv->volume());
            } else {
                saida << T("Erro: não foi possível mudar a potência (pactl)");
            }
        } else if (cmd == "filtro") {
            m_janela->definirNivelFiltro(arg.toInt());
        } else if (cmd == "redutor") {
            m_janela->definirNivelRedutor(arg.toInt());
        } else if (cmd == "gravar") {
            gravar(true);
        } else if (cmd == "mostrar") {
            mostrarJanela();
        } else if (cmd == "status") {
            saida << textoStatus();
        }
    }
    return saida.join('\n');
}

QString Bandeja::textoStatus() const
{
    QSettings s;
    QStringList t;
    t << T("MicCast %1 — aberto").arg(APP_VERSION);
    const int v = m_srv->volume();
    t << T("Microfone:   %1 — potência %2, mudo: %3")
             .arg(m_srv->nomeFonte(), v >= 0 ? QString("%1%").arg(v) : "?", m_srv->mudo() ? T("SIM") : T("não"));
    if (m_grav->gravando()) {
        const qint64 seg = m_grav->segundos();
        t << T("Gravação:    GRAVANDO há %1:%2:%3 (%4 MB) → %5")
                 .arg(seg / 3600, 2, 10, QChar('0')).arg((seg / 60) % 60, 2, 10, QChar('0'))
                 .arg(seg % 60, 2, 10, QChar('0')).arg(m_grav->bytes() / 1048576.0, 0, 'f', 1)
                 .arg(m_grav->arquivoAtual());
    } else {
        t << T("Gravação:    parada") + (m_grav->ultimoArquivo().isEmpty() ? QString()
                                                                       : T(" (última: ") + m_grav->ultimoArquivo() + ")");
        if (!m_grav->erro().isEmpty())
            t << T("             último erro: ") + m_grav->erro();
    }
    t << T("  Formato:   ") + Gravador::nomesFormatos().value(m_janela->formatoGravacao());
    t << T("  Filtro de ruído grave: ") + FiltroGraves::nomes().value(qBound(0, s.value("gravacao/filtro", 0).toInt(), 3));
    t << T("  Redutor de chiado:     ") + RedutorChiado::nomes().value(qBound(0, s.value("gravacao/redutor", 0).toInt(), 3));
    t << T("  Pasta:     ") + m_janela->pastaGravacao();
    if (m_srv->ligado())
        t << T("Transmissão: ligada na porta %1 — %2").arg(m_srv->porta())
                 .arg(m_srv->ouvintes().isEmpty() ? T("ninguém ouvindo")
                                                  : T("ouvindo: ") + m_srv->ouvintes().join(", "));
    else
        t << T("Transmissão: desligada") + (m_srv->erro().isEmpty() ? QString() : " (" + m_srv->erro() + ")");
    return t.join('\n');
}

void Bandeja::gravar(bool v)
{
    if (v && m_grav->gravando())
        return;   // já está gravando: não corta o arquivo atual
    if (!v) {
        m_grav->parar();
        return;
    }
    QSettings s;
    if (!m_grav->iniciar(m_janela->pastaGravacao(), m_srv->fonte(), m_srv->taxa(), m_srv->canais(),
                         m_janela->formatoGravacao()))
        m_tray->showMessage("MicCast", T("Não foi possível gravar: ") + m_grav->erro(), QIcon(":/miccast.svg"), 8000);
    redesenhar();
}

void Bandeja::ligar(bool v)
{
    QSettings s;
    if (v)
        m_srv->ligar(quint16(s.value("servidor/porta", 8765).toInt()));
    else
        m_srv->desligar();
    redesenhar();
}

void Bandeja::redesenhar()
{
    const bool lig = m_srv->ligado();
    const int n = m_srv->ouvintes().size();

    const int lado = 64;
    QPixmap px(lado, lado);
    px.fill(Qt::transparent);
    {
        QPainter p(&px);
        p.setRenderHint(QPainter::Antialiasing);
        if (!lig)
            p.setOpacity(0.4);   // desligado: ícone apagado
        p.drawPixmap(0, 0, desenharBase(lado));
        p.setOpacity(1);
        if (m_grav->gravando()) {
            // gravando no PC: pontinho vermelho discreto no canto superior direito
            const qreal d = 20;
            p.setPen(QPen(QColor(255, 255, 255, 200), 2));
            p.setBrush(QColor("#e53935"));
            p.drawEllipse(QRectF(lado - d - 1, 1, d, d));
        }
        if (lig && n > 0) {
            // bolinha discreta no canto inferior direito = alguém ouvindo
            const QString t = n > 9 ? "9+" : QString::number(n);
            const qreal d = 30;
            const QRectF r(lado - d, lado - d, d, d);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#e53935"));
            p.drawEllipse(r);
            QFont f = qApp->font();
            f.setBold(true);
            f.setPixelSize(t.size() > 1 ? 17 : 22);
            p.setFont(f);
            p.setPen(Qt::white);
            p.drawText(r, Qt::AlignCenter, t);
        }
    }
    m_tray->setIcon(QIcon(px));

    QString estado;
    if (!lig)
        estado = m_srv->erro().isEmpty() ? T("desligado") : T("erro: ") + m_srv->erro();
    else if (n == 0)
        estado = T("pronto na porta %1").arg(m_srv->porta());
    else
        estado = T("transmitindo para %1").arg(m_srv->ouvintes().join(", "));
    if (m_grav->gravando())
        estado += T("\n● gravando no PC");
    m_tray->setToolTip("MicCast — " + estado);
    m_acaoGravar->setChecked(m_grav->gravando());
    m_acaoGravar->setText(m_grav->gravando() ? T("Parar gravação no PC") : T("Gravar no PC"));
    m_acaoEstado->setText("MicCast — " + estado.section('\n', 0, 0));
    m_acaoLigar->setChecked(lig);
    m_janela->atualizar();
}

// Ícone escolhido, com a margem dos ícones simbólicos da bandeja (~9% de cada lado).
QPixmap Bandeja::desenharBase(int lado) const
{
    QPixmap px(lado, lado);
    px.fill(Qt::transparent);
    QPainter p(&px);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const qreal margem = lado * 0.09;
    const QRectF area(margem, margem, lado - 2 * margem, lado - 2 * margem);

    if (m_tipoIcone == "arquivo" && !m_arquivoIcone.isEmpty()) {
        const QIcon ic(m_arquivoIcone);
        if (!ic.isNull()) {
            const QPixmap img = ic.pixmap(256, 256);
            const QSizeF tam = QSizeF(img.size()).scaled(area.size(), Qt::KeepAspectRatio);
            p.drawPixmap(QRectF(area.center() - QPointF(tam.width() / 2, tam.height() / 2), tam), img,
                         img.rect());
            return px;
        }
    }
    if (m_tipoIcone == "colorido") {
        QSvgRenderer(QString(":/miccast.svg")).render(&p, area);
        return px;
    }
    QColor cor = qApp->palette().color(QPalette::WindowText);
    if (m_tipoIcone == "claro")
        cor = QColor("#fcfcfc");
    else if (m_tipoIcone == "escuro")
        cor = QColor("#232629");
    QFile f(":/miccast-simbolico.svg");
    f.open(QIODevice::ReadOnly);
    QByteArray dados = f.readAll();
    dados.replace("#C0C0C1", cor.name().toLatin1());
    QSvgRenderer(dados).render(&p, area);
    return px;
}

void Bandeja::escolherIcone(const QString &tipo)
{
    QSettings s;
    if (tipo == "arquivo") {
        const QString arq = QFileDialog::getOpenFileName(
            nullptr, T("Ícone da bandeja"),
            m_arquivoIcone.isEmpty() ? QDir::homePath() : QFileInfo(m_arquivoIcone).absolutePath(),
            T("Imagens (*.svg *.svgz *.png *.jpg *.jpeg *.ico *.xpm *.bmp *.webp)"));
        if (arq.isEmpty() || QIcon(arq).isNull()) {
            // cancelou ou imagem inválida: volta a marcar o tipo que estava
            const auto acoes = m_acaoIconeArquivo->actionGroup()->actions();
            const int i = OrdemIcones.indexOf(m_tipoIcone);
            if (i >= 0)
                acoes.at(i)->setChecked(true);
            else
                m_acaoIconeArquivo->setChecked(true);
            if (!arq.isEmpty())
                QMessageBox::warning(nullptr, "MicCast", T("Não foi possível abrir a imagem ") + arq);
            return;
        }
        m_arquivoIcone = arq;
        m_acaoIconeArquivo->setToolTip(arq);
        s.setValue("icone/arquivo", arq);
    }
    m_tipoIcone = tipo;
    s.setValue("icone/tipo", tipo);
    redesenhar();
}

bool Bandeja::eventFilter(QObject *obj, QEvent *e)
{
    if (obj == qApp && e->type() == QEvent::ApplicationPaletteChange && m_tipoIcone == "simbolico")
        QTimer::singleShot(0, this, &Bandeja::redesenhar);
    return QObject::eventFilter(obj, e);
}

void Bandeja::alternarAutostart(bool ligado)
{
    const QString arq = arquivoAutostart();
    if (!ligado) {
        QFile::remove(arq);
        return;
    }
    QDir().mkpath(QFileInfo(arq).absolutePath());
    QFile f(arq);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        QMessageBox::warning(nullptr, "MicCast", T("Não foi possível criar ") + arq);
        m_acaoAutostart->setChecked(false);
        return;
    }
    f.write("[Desktop Entry]\n"
            "Type=Application\n"
            "Name=MicCast\n"
            "Comment=Streams this computer's microphone to your phone\n"
            "Comment[pt_BR]=Transmite o microfone deste computador para o celular\n"
            "Exec=" + QApplication::applicationFilePath().toUtf8() + " --oculto\n"
            "Icon=miccast\n"
            "Terminal=false\n"
            "X-GNOME-Autostart-enabled=true\n");
}
