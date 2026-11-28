#include "janela.h"

#include "servidor.h"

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

Janela::Janela(Servidor *srv, QWidget *parent) : QWidget(parent), m_srv(srv)
{
    setWindowTitle("MicCast");
    setWindowIcon(QIcon(":/miccast.svg"));

    auto *raiz = new QVBoxLayout(this);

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
    raiz->addLayout(linhaLigar);

    // microfone
    auto *grupoMic = new QGroupBox("Microfone");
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
    linhaVol->addWidget(new QLabel("Potência:"));
    linhaVol->addWidget(m_volume, 1);
    linhaVol->addWidget(m_volumeTxt);
    formMic->addLayout(linhaVol);
    m_mudo = new QCheckBox("Mudo");
    formMic->addWidget(m_mudo);
    auto *ativar = new QCheckBox("Ao conectar o celular: tirar o mudo e subir a potência para 100%");
    ativar->setChecked(m_srv->ativarAoConectar());
    connect(ativar, &QCheckBox::toggled, this, [this](bool v) {
        m_srv->definirAtivarAoConectar(v);
        QSettings().setValue("servidor/ativarAoConectar", v);
    });
    formMic->addWidget(ativar);
    m_fonte = new QLabel;
    m_fonte->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_fonte->setStyleSheet("color: palette(placeholder-text);");
    m_fonte->setWordWrap(true);
    formMic->addWidget(m_fonte);
    raiz->addWidget(grupoMic);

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
    auto *grupoCel = new QGroupBox("Para conectar o celular");
    auto *form = new QFormLayout(grupoCel);
    m_enderecos = new QLabel;
    m_enderecos->setTextInteractionFlags(Qt::TextSelectableByMouse);
    form->addRow("Endereços:", m_enderecos);
    m_porta = new QSpinBox;
    m_porta->setRange(1024, 65535);
    m_porta->setKeyboardTracking(false);
    connect(m_porta, &QSpinBox::valueChanged, this, [this](int p) {
        if (!m_preenchendo)
            emit portaPedida(p);
    });
    form->addRow("Porta:", m_porta);
    auto *linhaToken = new QHBoxLayout;
    m_token = new QLabel;
    m_token->setTextInteractionFlags(Qt::TextSelectableByMouse);
    QFont mono("monospace");
    mono.setStyleHint(QFont::Monospace);
    mono.setPointSizeF(font().pointSizeF() * 1.2);
    m_token->setFont(mono);
    linhaToken->addWidget(m_token, 1);
    auto *copiar = new QPushButton(QIcon::fromTheme("edit-copy"), "Copiar");
    connect(copiar, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(m_srv->token()); });
    linhaToken->addWidget(copiar);
    auto *novo = new QPushButton(QIcon::fromTheme("view-refresh"), "Gerar outro");
    connect(novo, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, "MicCast",
                                  "Gerar outro token? O celular vai precisar do novo para conectar.")
            == QMessageBox::Yes)
            emit novoTokenPedido();
    });
    linhaToken->addWidget(novo);
    form->addRow("Token:", linhaToken);
    raiz->addWidget(grupoCel);
    raiz->addStretch();

    // o celular pode mudar o volume: relê enquanto a janela está aberta
    m_releitura.setInterval(2000);
    connect(&m_releitura, &QTimer::timeout, this, [this] {
        if (isVisible() && !m_volume->isSliderDown() && !m_aplicarVolume.isActive())
            atualizarMicrofone();
    });
    m_releitura.start();

    resize(460, 0);
    atualizar();
}

QString Janela::textoEnderecos() const
{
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
    linhas << "Rede local: " + (lan.isEmpty() ? QString("—") : lan.join(", "));
    linhas << "Tailscale: " + (ts.isEmpty() ? QString("— (desligado)")
                                            : ts.join(", ") + "  ou  " + QSysInfo::machineHostName());
    return linhas.join('\n');
}

void Janela::atualizar()
{
    m_preenchendo = true;
    const bool lig = m_srv->ligado();
    m_botaoLigar->setChecked(lig);
    m_botaoLigar->setText(lig ? "Transmitindo" : "Desligado");
    m_botaoLigar->setIcon(QIcon::fromTheme(lig ? "media-playback-start" : "media-playback-stop"));
    QString t;
    if (!lig)
        t = m_srv->erro().isEmpty() ? "Clique para ligar." : "Erro: " + m_srv->erro();
    else if (m_srv->ouvintes().isEmpty())
        t = "Aguardando o celular…";
    else
        t = QString("Ouvindo agora: %1").arg(m_srv->ouvintes().join(", "));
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
