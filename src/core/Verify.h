#pragma once
#include <QString>

// Narzedzia testowe z wiersza polecen (bez okna).
namespace Verify {
// Indeksuje caly plik i dekoduje wszystkie klatki; wypisuje "klatka czas_us md5" i podsumowanie, potem sprawdza
// dostep swobodny (randomChecks losowych klatek porownanych z przebiegiem po kolei). Kod wyjscia = liczba bledow.
int verify(const QString& path, int randomChecks);
// Sledzi rosnacy plik przez zadany czas: co interval ms wypisuje dostepna dlugosc i probuje zdekodowac klatke
// odlegla o buffer sekund od konca. Kod wyjscia = liczba bledow.
int follow(const QString& path, int seconds, int intervalMs, double bufferSeconds);
}
