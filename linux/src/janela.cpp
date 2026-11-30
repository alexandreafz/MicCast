#include "janela.h"
#include "traducao.h"

#include "dsp.h"
#include "gravador.h"
#include "servidor.h"

#include <QComboBox>
#include <QDir>
#include <QDesktopServices>
#include <QFileDialog>
#include <QFileInfo>
#include <QProgressBar>
#include <QTabWidget>
#include <QUrl>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QNetworkInterface>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QSysInfo>
#include <QVBoxLayout>

Janela::Janela(Servidor *srv, Gravador *grav, QWidget *parent) : QWidget(parent), m_srv(srv), m_grav(grav)
{
    setWindowTitle("MicCast");
    setWindowIcon(QIcon(":/miccast.svg"));

    auto *raiz = new QVBoxLayout(this);
    auto *abaTransmissao = new QWidget;
    auto *layTrans = new QVBoxLayout(abaTransmissao);

    // ligar / desligar
    auto *linhaLigar = new QHBoxLayout;
    m_botaoLigar = new QPushButton;
    m_botaoLigar->setCheckable(true);
    m_botaoLigar->setMinimumHeight(36);
    connect(m_botaoLigar, &QPushButton::clicked, this, [this](bool v) { emit ligarPedido(v); });
    linhaLigar->addWidget(m_botaoLigar);
    m_estado = new QLabel;
    m_estado->setWordWrap(true);
    linhaLigar->addWidget(m_estado, 1);
    layTrans->addLayout(linhaLigar);

    // microfone
    auto *grupoMic = new QGroupBox(T("Microfone"));
    auto *formMic = new QVBoxLayout(grupoMic);
    auto *linhaVol = new QHBoxLayout;
    m_volume = new QSlider(Qt::Horizontal);
    m_volume->setRange(0, Servidor::VolumeMax);
    m_volume->setPageStep(5);
    m_volume->setTickPosition(QSlider::TicksBelow);
    m_volume->setTickInterval(25);
    m_volumeTxt = new QLabel("—");
    m_volumeTxt->setMinimumWidth(48);
    m_volumeTxt->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    linhaVol->addWidget(new QLabel(T("Potência:")));
    linhaVol->addWidget(m_volume, 1);
    linhaVol->addWidget(m_volumeTxt);
    formMic->addLayout(linhaVol);
    m_mudo = new QCheckBox(T("Mudo"));
    formMic->addWidget(m_mudo);

    m_fonte = new QLabel;
    m_fonte->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_fonte->setStyleSheet("color: palette(placeholder-text);");
    m_fonte->setWordWrap(true);
    formMic->addWidget(m_fonte);
    raiz->addWidget(grupoMic);   // microfone vale para transmissão e gravação

    m_aplicarVolume.setSingleShot(true);
    m_aplicarVolume.setInterval(80);
    connect(&m_aplicarVolume, &QTimer::timeout, this, [this] { m_srv->definirVolume(m_volume->value()); });
    connect(m_volume, &QSlider::valueChanged, this, [this](int v) {
        m_volumeTxt->setText(QString("%1%").arg(v));
        if (!m_preenchendo)
            m_aplicarVolume.start();
    });
    connect(m_mudo, &QCheckBox::toggled, this, [this](bool v) {
        if (!m_preenchendo)
            m_srv->definirMudo(v);
    });

    // dados para o celular
    auto *grupoCel = new QGroupBox(T("Para conectar o celular"));
    auto *form = new QFormLayout(grupoCel);
    m_enderecos = new QLabel;
    m_enderecos->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow(T("Endereços:"), m_enderecos);
    m_porta = new QSpinBox;
    m_porta->setRange(1024, 65535);
    m_porta->setKeyboardTracking(false);
    connect(m_porta, &QSpinBox::valueChanged, this, [this](int p) {
        if (!m_preenchendo)
            emit portaPedida(p);
    });
    form->addRow(T("Porta:"), m_porta);
    auto *linhaToken = new QHBoxLayout;
    m_token = new QLabel;
    m_token->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont mono("monospace");
    mono.setStyleHint(QFont::Monospace);
    mono.setPointSizeF(font().pointSizeF() * 1.2);
    m_token->setFont(mono);
    linhaToken->addWidget(m_token, 1);
    auto *copiar = new QPushButton(QIcon::fromTheme("edit-copy"), T("Copiar"));
    connect(copiar, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(m_srv->token()); });
    linhaToken->addWidget(copiar);
    auto *novo = new QPushButton(QIcon::fromTheme("view-refresh"), T("Gerar outro"));
    connect(novo, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, "MicCast",
                                  T("Gerar outro token? O celular vai precisar do novo para conectar."))
            == QMessageBox::Yes)
            emit novoTokenPedido();
    });
    linhaToken->addWidget(novo);
    form->addRow(T("Token:"), linhaToken);
    layTrans->addWidget(grupoCel);
    layTrans->addStretch();

    m_abas = new QTabWidget;
    m_abas->addTab(abaTransmissao, QIcon::fromTheme("network-wireless"), T("Transmissão"));
    m_abas->addTab(criarAbaGravacao(), QIcon::fromTheme("media-record"), T("Gravação"));
    m_abas->setCurrentIndex(QSettings().value("janela/aba", 0).toInt());
    connect(m_abas, &QTabWidget::currentChanged, this, [](int i) { QSettings().setValue("janela/aba", i); });
    auto *sobre = new QPushButton(QIcon::fromTheme("help-about"), T("Sobre"));
    sobre->setFlat(true);
    connect(sobre, &QPushButton::clicked, this, [this] { mostrarSobre(this); });
    m_abas->setCornerWidget(sobre, Qt::TopRightCorner);
    raiz->addWidget(m_abas, 1);

    // o celular pode mudar o volume: relê enquanto a janela está aberta
    m_releitura.setInterval(2000);
    connect(&m_releitura, &QTimer::timeout, this, [this] {
        if (isVisible() && !m_volume->isSliderDown() && !m_aplicarVolume.isActive())
            atualizarMicrofone();
    });
    m_releitura.start();

    resize(480, 0);
    atualizar();
    atualizarGravacao();
}

void Janela::mostrarSobre(QWidget *pai)
{
    const QString site = QStringLiteral("https://github.com/alexandreafz/MicCast");
    QMessageBox::about(pai, T("Sobre o MicCast"),
                       QStringLiteral("<h3>MicCast %1</h3><p>%2</p><p>%3</p><p>%4<br><a href=\"%5\">%5</a></p>")
                           .arg(QStringLiteral(APP_VERSION),
                                T("Microfone do PC no celular: ouvir, ajustar a potência e gravar."),
                                T("Autor: Alexandre Ferreira · Licença MIT"),
                                T("Página do projeto:"), site));
}

QWidget *Janela::criarAbaGravacao()
{
    QSettings s;
    auto *aba = new QWidget;
    auto *lay = new QVBoxLayout(aba);

    auto *linha = new QHBoxLayout;
    m_botaoGravar = new QPushButton;
    m_botaoGravar->setMinimumHeight(36);
    m_botaoGravar->setCheckable(true);
    connect(m_botaoGravar, &QPushButton::clicked, this, [this](bool v) { emit gravarPedido(v); });
    linha->addWidget(m_botaoGravar);
    m_tempoGravacao = new QLabel;
    QFont f = m_tempoGravacao->font();
    f.setPointSizeF(f.pointSizeF() * 1.3);
    m_tempoGravacao->setFont(f);
    linha->addWidget(m_tempoGravacao, 1);
    lay->addLayout(linha);

    m_nivelGravacao = new QProgressBar;
    m_nivelGravacao->setRange(0, 100);
    m_nivelGravacao->setTextVisible(false);
    m_nivelGravacao->setMaximumHeight(10);
    lay->addWidget(m_nivelGravacao);

    m_avisoGravacao = new QLabel;
    m_avisoGravacao->setStyleSheet("color: #d32f2f;");
    m_avisoGravacao->setWordWrap(true);
    m_avisoGravacao->hide();
    lay->addWidget(m_avisoGravacao);

    auto *grupoRuido = new QGroupBox(T("Redução de ruído (vai para o arquivo)"));
    auto *form = new QFormLayout(grupoRuido);
    m_comboFiltro = new QComboBox;
    auto *filtro = m_comboFiltro;
    filtro->addItems(FiltroGraves::nomes());
    filtro->setCurrentIndex(qBound(0, s.value("gravacao/filtro", 0).toInt(), 3));
    form->addRow(T("Ruído grave (vento, ar, ronco):"), filtro);
    m_comboRedutor = new QComboBox;
    auto *redutor = m_comboRedutor;
    redutor->addItems(RedutorChiado::nomes());
    redutor->setCurrentIndex(qBound(0, s.value("gravacao/redutor", 0).toInt(), 3));
    form->addRow(T("Redutor de chiado:"), redutor);
    m_grav->definirNivelFiltro(filtro->currentIndex());
    m_grav->definirNivelRedutor(redutor->currentIndex());
    connect(filtro, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_grav->definirNivelFiltro(i);
        QSettings().setValue("gravacao/filtro", i);
    });
    connect(redutor, &QComboBox::currentIndexChanged, this, [this](int i) {
        m_grav->definirNivelRedutor(i);
        QSettings().setValue("gravacao/redutor", i);
    });
    lay->addWidget(grupoRuido);

    auto *grupoArq = new QGroupBox(T("Arquivos"));
    auto *formArq = new QFormLayout(grupoArq);
    auto *linhaPasta = new QHBoxLayout;
    m_pastaGravacao = new QLabel;
    m_pastaGravacao->setMinimumWidth(120);
    m_pastaGravacao->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    definirPasta(s.value("gravacao/pasta", Gravador::pastaPadrao()).toString());
    linhaPasta->addWidget(m_pastaGravacao, 1);
    auto *escolher = new QPushButton(QIcon::fromTheme("folder-open"), T("Escolher…"));
    connect(escolher, &QPushButton::clicked, this, [this] {
        const QString p = QFileDialog::getExistingDirectory(this, T("Pasta das gravações"), m_pasta);
        if (p.isEmpty())
            return;
        definirPasta(p);
        QSettings().setValue("gravacao/pasta", p);
    });
    linhaPasta->addWidget(escolher);
    auto *abrir = new QPushButton(QIcon::fromTheme("document-open-folder"), T("Abrir"));
    connect(abrir, &QPushButton::clicked, this, [this] {
        QDir().mkpath(m_pasta);
        QDesktopServices::openUrl(QUrl::fromLocalFile(m_pasta));
    });
    linhaPasta->addWidget(abrir);
    formArq->addRow(T("Pasta:"), linhaPasta);
    m_formato = new QComboBox;
    m_formato->addItems(Gravador::nomesFormatos());
    m_formato->setCurrentIndex(qBound(0, s.value("gravacao/formato", 0).toInt(), 1));   // padrão: WAV
    connect(m_formato, &QComboBox::currentIndexChanged, this,
            [](int i) { QSettings().setValue("gravacao/formato", i); });
    formArq->addRow(T("Formato:"), m_formato);
    m_ultimaGravacao = new QLabel("—");
    m_ultimaGravacao->setTextFormat(Qt::RichText);
    m_ultimaGravacao->setWordWrap(true);
    connect(m_ultimaGravacao, &QLabel::linkActivated, this,
            [](const QString &l) { QDesktopServices::openUrl(QUrl(l)); });
    formArq->addRow(T("Última:"), m_ultimaGravacao);
    auto *obs = new QLabel(T("O formato vale a partir da próxima gravação. Grava direto no PC, mesmo com a transmissão desligada."));
    obs->setStyleSheet("color: palette(placeholder-text);");
    obs->setWordWrap(true);
    formArq->addRow(obs);
    lay->addWidget(grupoArq);
    lay->addStretch();

    m_tiqueGravacao.setInterval(100);
    connect(&m_tiqueGravacao, &QTimer::timeout, this, [this] {
        if (isVisible())
            atualizarGravacao();
    });
    connect(m_grav, &Gravador::estadoMudou, this, &Janela::atualizarGravacao);
    return aba;
}

void Janela::definirNivelFiltro(int n)
{
    m_comboFiltro->setCurrentIndex(qBound(0, n, 3));   // o sinal do combo grava a opção e avisa o gravador
}

void Janela::definirNivelRedutor(int n)
{
    m_comboRedutor->setCurrentIndex(qBound(0, n, 3));
}

int Janela::formatoGravacao() const
{
    return m_formato->currentIndex();
}

QString Janela::pastaGravacao() const
{
    return m_pasta;
}

void Janela::definirPasta(const QString &p)
{
    m_pasta = p;
    QString mostrar = p;
    if (mostrar.startsWith(QDir::homePath()))
        mostrar.replace(0, QDir::homePath().size(), "~");
    m_pastaGravacao->setText(m_pastaGravacao->fontMetrics().elidedText(mostrar, Qt::ElideMiddle, 260));
    m_pastaGravacao->setToolTip(p);
}

void Janela::atualizarGravacao()
{
    const bool g = m_grav->gravando();
    if (g && !m_tiqueGravacao.isActive())
        m_tiqueGravacao.start();
    else if (!g)
        m_tiqueGravacao.stop();
    m_botaoGravar->setChecked(g);
    m_formato->setEnabled(!g);
    m_botaoGravar->setText(g ? T("Parar gravação") : T("Gravar"));
    m_botaoGravar->setIcon(QIcon::fromTheme(g ? "media-playback-stop" : "media-record"));
    if (g) {
        const qint64 s = m_grav->segundos();
        m_tempoGravacao->setText(QString("● %1:%2:%3   %4 MB")
                                     .arg(s / 3600, 2, 10, QChar('0'))
                                     .arg((s / 60) % 60, 2, 10, QChar('0'))
                                     .arg(s % 60, 2, 10, QChar('0'))
                                     .arg(m_grav->bytes() / 1048576.0, 0, 'f', 1));
        m_tempoGravacao->setStyleSheet("color: #d32f2f;");
    } else {
        m_tempoGravacao->setText(m_grav->erro().isEmpty() ? T("Parado") : T("Erro: ") + m_grav->erro());
        m_tempoGravacao->setStyleSheet("");
    }
    const int alvo = qRound(m_grav->nivel() * 100);
    m_nivelGravacao->setValue(qMax(alvo, int(m_nivelGravacao->value() * 0.8)));
    const QString u = m_grav->ultimoArquivo();
    if (!u.isEmpty())
        m_ultimaGravacao->setText(QString("<a href=\"%1\">%2</a>")
                                      .arg(QUrl::fromLocalFile(u).toString(), QFileInfo(u).fileName().toHtmlEscaped()));
    // aviso quando o microfone vai gravar silêncio
    const bool mudo = m_mudo->isChecked(), zero = m_volume->isEnabled() && m_volume->value() == 0;
    m_avisoGravacao->setVisible(mudo || zero);
    m_avisoGravacao->setText(mudo ? T("Atenção: o microfone está no MUDO — a gravação ficará em silêncio.")
                                  : T("Atenção: a potência do microfone está em 0% — a gravação ficará em silêncio."));
}

QString Janela::textoEnderecos() const
{
    // só para capturas de tela da documentação: endereços de exemplo no lugar dos reais
    QString exemplo = qEnvironmentVariable("MICCAST_ENDERECOS_EXEMPLO");
    if (!exemplo.isEmpty())
        return exemplo.replace("\\n", "\n");
    QStringList lan, ts;
    for (const QNetworkInterface &i : QNetworkInterface::allInterfaces()) {
        if (!(i.flags() & QNetworkInterface::IsUp) || (i.flags() & QNetworkInterface::IsLoopBack))
            continue;
        const QString n = i.name();
        if (n.startsWith("virbr") || n.startsWith("docker") || n.startsWith("veth") || n.startsWith("br-"))
            continue;
        for (const QNetworkAddressEntry &e : i.addressEntries()) {
            if (e.ip().protocol() != QAbstractSocket::IPv4Protocol)
                continue;
            if (n.startsWith("tailscale"))
                ts << e.ip().toString();
            else
                lan << e.ip().toString();
        }
    }
    QStringList linhas;
    linhas << T("Rede local: ") + (lan.isEmpty() ? QString("—") : lan.join(", "));
    linhas << T("Tailscale: ") + (ts.isEmpty() ? T("— (desligado)")
                                            : ts.join(", ") + T("  ou  ") + QSysInfo::machineHostName());
    return linhas.join('\n');
}

void Janela::atualizar()
{
    m_preenchendo = true;
    const bool lig = m_srv->ligado();
    m_botaoLigar->setChecked(lig);
    m_botaoLigar->setText(lig ? T("Transmitindo") : T("Desligado"));
    m_botaoLigar->setIcon(QIcon::fromTheme(lig ? "media-playback-start" : "media-playback-stop"));
    QString t;
    if (!lig)
        t = m_srv->erro().isEmpty() ? T("Clique para ligar.") : T("Erro: ") + m_srv->erro();
    else if (m_srv->ouvintes().isEmpty())
        t = T("Aguardando o celular…");
    else
        t = T("Ouvindo agora: %1").arg(m_srv->ouvintes().join(", "));
    m_estado->setText(t);
    m_enderecos->setText(textoEnderecos());
    m_porta->setValue(m_srv->porta());
    m_token->setText(m_srv->token());
    m_preenchendo = false;
}

void Janela::atualizarMicrofone()
{
    m_preenchendo = true;
    const int v = m_srv->volume();
    m_volume->setEnabled(v >= 0);
    if (v >= 0)
        m_volume->setValue(qMin(v, int(Servidor::VolumeMax)));
    m_volumeTxt->setText(v >= 0 ? QString("%1%").arg(v) : "—");
    m_mudo->setChecked(m_srv->mudo());
    m_fonte->setText(m_srv->nomeFonte());
    m_preenchendo = false;
    atualizarGravacao();
}

void Janela::showEvent(QShowEvent *e)
{
    atualizar();
    atualizarMicrofone();
    QWidget::showEvent(e);
}

void Janela::closeEvent(QCloseEvent *e)
{
    if (QSettings().value("janela/fecharBandeja", true).toBool()) {
        hide();
        e->ignore();
    } else {
        e->accept();
        qApp->quit();
    }
}

void Janela::changeEvent(QEvent *e)
{
    if (e->type() == QEvent::WindowStateChange && isMinimized()
        && QSettings().value("janela/minimizarBandeja", false).toBool())
        QTimer::singleShot(0, this, &QWidget::hide);
    QWidget::changeEvent(e);
}
