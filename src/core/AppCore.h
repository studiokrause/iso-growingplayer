#pragma once
#include <QHash>
#include <QObject>

#include "AppSettings.h"
#include "Library.h"
#include "Player.h"
#include "Playlist.h"
#include "Thumbnailer.h"
#include "media/Outputs.h"

// Wszystko poza oknem: biblioteka plikow, dwa odtwarzacze, playlista i ustawienia. Okno mozna zbudowac od nowa
// (zmiana jezyka) bez przerywania odtwarzania i wyjsc NDI.
class AppCore : public QObject {
    Q_OBJECT
public:
    struct Points { qint64 a = -1, b = -1; };
    static constexpr int kPlayer = 0, kPlaylist = 1;

    explicit AppCore(const Settings& settings);
    ~AppCore() override;

    Settings settings;
    Library library;
    Thumbnailer thumbnails;             // miniatury listy plikow
    AudioMonitor monitor;
    Player player;                      // przegladanie materialu
    Player playlistPlayer;              // powtorki z playlisty
    Playlist playlist;
    PlaylistRunner runner;
    QHash<QString, Points> points;      // punkty A/B osobno dla kazdego pliku
    bool repeatAB = false;              // przycisk "powtarzaj A-B"

    Player& at(int index) { return index == kPlayer ? player : playlistPlayer; }
    void applySettings();               // przekazuje ustawienia odtwarzaczom
    void setFolder(const QString& folder);
    int addFiles(const QStringList& files);      // pojedyncze pliki na liste; zwraca liczbe nowo dodanych
    void removeFile(const QString& file);        // usuwa z listy (plik zostaje na dysku)
    void setNdi(int index, bool on);
    void setMonitor(int index);         // -1 = cisza

signals:
    void message(const QString& text);
};
