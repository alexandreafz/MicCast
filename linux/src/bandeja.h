#pragma once

#include <QObject>
#include <QSystemTrayIcon>

class QAction;
class QMenu;
class Janela;
class Gravador;
class Servidor;

class Bandeja : public QObject
{
    Q_OBJECT
public:
    explicit Bandeja(QObject *parent = nullptr);
    void iniciar(bool oculto);
    void mostrarJanela();
    void gravar(bool v);   // usado também pela linha de comando (--gravar)
    // comandos da linha de comando (outra instância): "potencia N", "filtro N", "redutor N",
    // "status", "gravar", "mostrar". Devolve o texto para mostrar no terminal.
    QString executar(const QStringList &comandos);
    QString textoStatus() const;

private:
    void ligar(bool v);
    void redesenhar();
    QPixmap desenharBase(int lado) const;
    void escolherIcone(const QString &tipo);
    void alternarAutostart(bool ligado);
    bool eventFilter(QObject *obj, QEvent *e) override;

    Servidor *m_srv;
    Gravador *m_grav;
    QAction *m_acaoGravar;
    Janela *m_janela;
    QSystemTrayIcon *m_tray;
    QMenu *m_menu;
    QAction *m_acaoEstado;
    QAction *m_acaoLigar;
    QAction *m_acaoMudo;
    QAction *m_acaoAvisar;
    QAction *m_acaoAutostart;
    QAction *m_acaoIconeArquivo;
    QString m_tipoIcone;   // simbolico, claro, escuro, colorido, arquivo
    QString m_arquivoIcone;
    QString m_ultimaAtivacao;
};
