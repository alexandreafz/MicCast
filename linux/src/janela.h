#pragma once

#include <QTimer>
#include <QWidget>

class QCheckBox;
class QLabel;
class QPushButton;
class QSlider;
class QSpinBox;
class Servidor;

class Janela : public QWidget
{
    Q_OBJECT
public:
    explicit Janela(Servidor *srv, QWidget *parent = nullptr);
    void atualizar();          // estado do servidor e ouvintes
    void atualizarMicrofone(); // volume/mudo lidos do pactl

signals:
    void ligarPedido(bool ligar);
    void portaPedida(int porta);
    void novoTokenPedido();

protected:
    void closeEvent(QCloseEvent *e) override;
    void changeEvent(QEvent *e) override;
    void showEvent(QShowEvent *e) override;

private:
    QString textoEnderecos() const;

    Servidor *m_srv;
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
