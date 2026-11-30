#pragma once

#include <QTimer>
#include <QWidget>

class Gravador;
class QCheckBox;
class QComboBox;
class QProgressBar;
class QTabWidget;
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;
class Servidor;

class Janela : public QWidget
{
    Q_OBJECT
public:
    explicit Janela(Servidor *srv, Gravador *grav, QWidget *parent = nullptr);
    void atualizar();          // estado do servidor e ouvintes
    void atualizarMicrofone(); // volume/mudo lidos do pactl
    void atualizarGravacao();
    QString pastaGravacao() const;
    int formatoGravacao() const;
    void definirNivelFiltro(int n);
    void definirNivelRedutor(int n);
    /** Janela "Sobre": versão, autor, licença e página do projeto. */
    static void mostrarSobre(QWidget *pai);

signals:
    void ligarPedido(bool ligar);
    void portaPedida(int porta);
    void novoTokenPedido();
    void gravarPedido(bool gravar);

protected:
    void closeEvent(QCloseEvent *e) override;
    void changeEvent(QEvent *e) override;
    void showEvent(QShowEvent *e) override;

private:
    QString textoEnderecos() const;
    QWidget *criarAbaGravacao();
    void definirPasta(const QString &p);
    QString m_pasta;

    Servidor *m_srv;
    Gravador *m_grav;
    QTabWidget *m_abas;
    QPushButton *m_botaoGravar;
    QLabel *m_tempoGravacao, *m_avisoGravacao, *m_pastaGravacao, *m_ultimaGravacao;
    QProgressBar *m_nivelGravacao;
    QComboBox *m_formato, *m_comboFiltro, *m_comboRedutor;
    QTimer m_tiqueGravacao;
    QPushButton *m_botaoLigar;
    QLabel *m_estado;
    QSlider *m_volume;
    QLabel *m_volumeTxt;
    QCheckBox *m_mudo;
    QLabel *m_fonte;
    QLabel *m_enderecos;
    QSpinBox *m_porta;
    QLabel *m_token;
    QTimer m_aplicarVolume;
    QTimer m_releitura;
    bool m_preenchendo = false;
};
