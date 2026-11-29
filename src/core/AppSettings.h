#pragma once
#include <QString>
#include <QStringList>
#include <array>

#include "Player.h"

// Zdalne sterowanie: OSC i MIDI. Domyslnie wylaczone - program nie otwiera portu, dopoki uzytkownik tego nie wlaczy.
struct RemoteSettings {
    static constexpr int kDefaultOscPort = 8100;      // 8000 zajmuje ISO Recorder - oba programy dzialaja na jednym komputerze
    bool osc = false;
    int oscPort = kDefaultOscPort;
    bool reply = true;          // informacja zwrotna na adres, z ktorego przyszlo polecenie
    QString fbHost;             // dodatkowo staly cel informacji zwrotnej (puste = brak)
    int fbPort = 9100;
    bool midi = false;
    QString midiIn, midiOut;    // nazwy urzadzen; puste = nie uzywaj
    int midiChannel = 0;        // 0 = dowolny kanal MIDI; 1-16
    QString midiMap;            // przypisania MIDI learn (puste = domyslna mapa nut)
    bool operator==(const RemoteSettings&) const = default;
};

// Ustawienia programu (rejestr). Zmienna ISOGP_PROFILE=nazwa daje osobny profil - testy nie dotykaja ustawien wlasciciela.
struct Settings {
    QString folder;
    bool subfolders = true;
    QStringList files;          // pliki dodane do listy pojedynczo (oprocz zawartosci folderu)
    QString language = QStringLiteral("en");
    double bufferSeconds = 2.0;
    std::array<double, 4> custom{4.0, 8.0, 20.0, 60.0};
    bool markFromLive = false;                 // "ostatnie N s" liczone od konca nagrania, a nie od pozycji
    bool followParts = true;
    bool varispeedAudio = false;
    bool ndi[2] = {false, false};
    QString ndiName[2] = {QStringLiteral("ISO GrowingPlayer"), QStringLiteral("ISO GrowingPlayer Playlist")};
    OutputFormat format;
    int monitor = 0;                           // ktory odtwarzacz slychac (-1 = zaden)
    QString monitorDevice;
    double volume = 0.8;
    bool autoNext = true;
    bool loopList = false;
    bool keepSpeed = true;      // predkosc wybrana recznie w playerze playlisty przechodzi na nastepne markery
    bool autoPlayFiles = true;  // dwuklik w nagranie od razu je odtwarza
    bool autoPlayList = true;   // dwuklik w marker playlisty od razu go odtwarza
    RemoteSettings remote;

    static QString storeName();                // nazwa klucza ustawien (zalezy od profilu)
    static QString profile();
    static QString dataDir();                  // %LOCALAPPDATA%\IsoGrowingPlayer[-profil]
    static Settings load();
    void save() const;
};
