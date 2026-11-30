// traducao.cpp - ver traducao.h
#include "traducao.h"

#include <QHash>
#include <QLocale>

namespace {
struct Par {
    const char *pt;
    const char *en;
};
#include "traducao_en.inc"
} // namespace

bool Traducao::ingles()
{
    static const bool v = [] {
        const QByteArray e = qgetenv("MICCAST_IDIOMA").toLower();
        if (!e.isEmpty())
            return !e.startsWith("pt");
        // LANGUAGE (lista de preferência) vale antes de LANG/LC_*
        const QByteArray lang = qgetenv("LANGUAGE");
        if (!lang.isEmpty())
            return !lang.toLower().startsWith("pt");
        return QLocale::system().language() != QLocale::Portuguese;
    }();
    return v;
}

QString T(const char *pt)
{
    const QString s = QString::fromUtf8(pt);
    if (!Traducao::ingles())
        return s;
    static const QHash<QString, QString> tabela = [] {
        QHash<QString, QString> h;
        for (const Par &p : PARES)
            h.insert(QString::fromUtf8(p.pt), QString::fromUtf8(p.en));
        return h;
    }();
    return tabela.value(s, s);
}
