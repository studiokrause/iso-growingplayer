#pragma once
#include <QDateTime>
#include <QList>
#include <QString>

// Plik opisu nagrania ISO Recordera (schema "isorec.recording") - powstaje przy starcie nagrywania, jest przepisywany
// przy kazdej nowej czesci i po zakonczeniu. Czytany wylacznie.
struct Sidecar {
    struct Part {
        QString file;            // pelna sciezka
        double startMs = 0;      // polozenie na osi nagrania (bez przerw pauzy)
        double endMs = -1;
    };
    struct Pause {
        double atMs = 0, durationMs = 0;
    };
    struct Marker {              // marker postawiony w ISO Recorderze (od 3.9)
        double atMs = 0;
        QString name;
        bool operator==(const Marker&) const = default;
    };
    QString path, channel, session;
    QDateTime startedUtc;
    bool inProgress = false;
    bool growing = false;
    QString container;
    QString codec;               // h264 / h265 / av1 / prores
    double fps = 0;
    int width = 0, height = 0;
    QList<Part> parts;
    QList<Pause> pauses;
    QList<Marker> markers;

    // Wzorzec nazwy czesci, gdy lista czesci jest jeszcze pusta: nazwa pliku opisu bez rozszerzenia.
    QString baseName() const;
    // Przerwy (ms), ktore wypadly przed pozycja recordMs na osi nagrania - do przeliczenia na czas zegarowy.
    double pausedBeforeMs(double recordMs) const;

    static bool load(const QString& path, Sidecar& out);
};
