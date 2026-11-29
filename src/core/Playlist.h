#pragma once
#include <QDateTime>
#include <QList>
#include <QObject>
#include <QString>
#include <QTimer>

#include "Player.h"

// Klip playlisty: odcinek jednego pliku (marker powtorki) z wlasna predkoscia.
struct Clip {
    quint64 id = 0;
    QString name;
    QString file;
    qint64 inUs = 0, outUs = 0;
    double speed = 1.0;
    QDateTime start;            // czas zegarowy punktu wejscia
    QString channel;

    qint64 lengthUs() const { return outUs - inUs; }
    Cue cue() const;
};

class Playlist : public QObject {
    Q_OBJECT
public:
    explicit Playlist(QObject* parent = nullptr);

    const QList<Clip>& clips() const { return m_clips; }
    int indexOf(quint64 id) const;
    const Clip* find(quint64 id) const;
    quint64 add(Clip clip);                     // nadaje identyfikator i (gdy brak) nazwe
    void update(const Clip& clip);
    void remove(quint64 id);
    void move(int from, int to);
    void clear();

    bool save(const QString& path) const;
    bool load(const QString& path);             // zastepuje zawartosc
    // Zapis automatyczny: kazda zmiana trafia po chwili do tego pliku; wczytuje go, jesli istnieje.
    void setAutosave(const QString& path);
    void flush();

signals:
    void changed();

private:
    QList<Clip> m_clips;
    quint64 m_nextId = 1;
    int m_number = 0;
    QString m_autosave;
    QTimer m_timer;
};

// Sterowanie odtwarzaczem playlisty: wlaczanie klipow, przejscie do nastepnego (ciecie), petla listy.
class PlaylistRunner : public QObject {
    Q_OBJECT
public:
    PlaylistRunner(Playlist* list, Player* player, QObject* parent = nullptr);

    quint64 current() const { return m_current; }
    bool autoNext() const { return m_auto; }
    bool loopList() const { return m_loop; }
    void setAutoNext(bool on);
    void setLoopList(bool on);
    bool keepSpeed() const { return m_keep; }
    void setKeepSpeed(bool on);
    // Predkosc wybrana przez operatora (suwak, przyciski, klawisze, OSC, MIDI). Przy wlaczonym "zachowaj predkosc"
    // kolejne markery graja z nia zamiast z predkoscia zapisana w markerze. 0% (zatrzymany obraz) nie jest zapamietywane.
    void setSpeed(double speed);
    void resetSpeed();                          // nowa lista: znow obowiazuja predkosci markerow
    double speedFor(const Clip& c) const;       // predkosc, z jaka marker zostanie zagrany

    void cue(quint64 id, bool play);
    void play(quint64 selected = 0);            // wznawia biezacy klip albo startuje od wskazanego
    void pause();
    void toggle(quint64 selected = 0);
    void stop();                                // zatrzymanie na poczatku biezacego klipu
    void next();
    void previous();

signals:
    void currentChanged();

private:
    void arm();
    void step(int delta);
    Cue cueFor(const Clip& c) const;
    Playlist* const m_list;
    Player* const m_player;
    quint64 m_current = 0;
    int m_currentIndex = -1;
    bool m_auto = true, m_loop = false, m_keep = true;
    std::optional<double> m_chosen;             // ostatnio wybrana predkosc (brak = jak w markerach)
    Cue m_armed;
};
