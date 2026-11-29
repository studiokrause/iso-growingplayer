#pragma once
#include <QImage>
#include <QSize>
#include <QString>
#include <atomic>

namespace Thumbnail {
// Miniatura: klatka ze srodka dostepnej czesci pliku, dopasowana do ramki "max" (z zachowaniem proporcji).
// Plik jest tylko czytany. Dla duzych plikow MKV / MPEG-TS czytany jest fragment ze srodka zamiast calosci.
// Pusty obraz = nie udalo sie (na razie za malo danych albo plik nieczytelny).
QImage grab(const QString& path, const QSize& max, const std::atomic<bool>& cancel);
}
