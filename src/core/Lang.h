#pragma once
#include <QList>
#include <QString>

class QTranslator;

// Jezyk interfejsu. Kluczem jest tekst angielski (jezyk domyslny); brak tlumaczenia = tekst angielski.
namespace Lang {
struct Info { const char* code; const char* name; };
const QList<Info>& available();          // en, pl, de, es, it, fr
void set(const QString& code);
QString current();
QString tr(const char* english);
// Tlumacz dla standardowych przyciskow Qt (OK, Cancel, Yes, No...) - instalowany raz w QApplication.
QTranslator* buttonTranslator();
}

inline QString T(const char* english) { return Lang::tr(english); }
