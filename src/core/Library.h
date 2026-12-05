#pragma once
#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QString>
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

#include "Sidecar.h"
#include "media/MediaFile.h"

// Wiersz listy plikow.
struct ClipInfo {
    enum Status { Probing, Growing, Stalled, Finished, Unreadable };
    QString path, name, channel;
    QDateTime start;                 // czas zegarowy pierwszej klatki (lokalny)
    bool startExact = false;         // z pliku opisu; false = z nazwy albo danych pliku
    bool added = false;              // dodany pojedynczo z dysku (mozna go usunac z listy)
    qint64 durationUs = -1;          // tyle mozna teraz odtworzyc; -1 = jeszcze nie wiadomo
    Status status = Probing;
    int idleSeconds = 0;             // od ostatniego przyrostu pliku
    int part = 0, parts = 0;
    qint64 size = 0;
    int width = 0, height = 0;
    double fps = 0;
    Codec codec = Codec::None;
    QList<Sidecar::Pause> pauses;    // na osi tego pliku (ms)
    QList<Sidecar::Marker> markers;  // markery ISO Recordera, na osi tego pliku (ms)

    // Czas zegarowy klatki z pozycji posUs (uwzglednia pauzy nagrania).
    QDateTime wallTime(qint64 posUs) const;
};

// Zrodla nagran: folder i pliki dodane pojedynczo - lista, pliki opisu i watek indeksujacy, ktory dogania rosnace pliki.
class Library : public QObject {
    Q_OBJECT
public:
    explicit Library(QObject* parent = nullptr);
    ~Library() override;

    void setFolder(const QString& folder, bool subfolders);
    QString folder() const;
    // Pliki dodane pojedynczo (oprocz zawartosci folderu); brakujace na dysku sa pomijane, dopoki nie wroca.
    void setExtraFiles(const QStringList& files);
    static bool isMedia(const QString& path);           // rozszerzenie obslugiwanego kontenera
    std::vector<ClipInfo> clips() const;
    bool clip(const QString& path, ClipInfo& out) const;
    // Plik do odtwarzania; indeksowany na biezaco, dopoki ktos trzyma wskaznik. Dziala tez dla plikow spoza folderu.
    MediaFilePtr open(const QString& path);
    // Nastepna czesc tego samego nagrania (split) albo pusty napis.
    QString nextPart(const QString& path) const;
    // Bez nowych danych dluzej niz tyle ms = przerwa (pauza nagrywania albo zatrzymany program).
    static constexpr qint64 kFlowTimeoutMs = 3500;

signals:
    void changed();

private:
    struct Entry {
        ClipInfo info;
        bool listed = true;          // false: plik spoza folderu, otwarty tylko do odtwarzania
        qint64 size = -1;
        qint64 changedAt = 0;        // zegar monotoniczny
        qint64 checkedAt = 0;
        qint64 quickUs = 0;          // dlugosc ustalona bez pelnego indeksu (zamkniete pliki)
        bool open = false;
        bool pending = false;        // indeksowanie ma jeszcze dane do przeczytania
        QString nextPart;
    };
    struct SidecarEntry {
        Sidecar data;
        qint64 modified = -1, size = -1;
    };
    void run();
    void scanFolder();
    void update(Entry& e, qint64 now);
    const Sidecar* sidecarFor(const QString& path, int& part) const;
    MediaFilePtr file(const QString& path, bool create, bool* inUse = nullptr);
    void publish();

    mutable std::mutex m_mutex;             // chroni m_published, m_folder, m_files
    std::condition_variable m_wake;
    QString m_folder;
    bool m_subfolders = true;
    quint64 m_folderGen = 1;
    QStringList m_extra;                    // chronione m_mutex
    quint64 m_extraGen = 1;
    std::vector<ClipInfo> m_published;
    QHash<QString, QString> m_next;
    QHash<QString, MediaFilePtr> m_files;   // klucz: sciezka malymi literami
    std::atomic<bool> m_quit{false};

    // tylko watek indeksujacy
    QHash<QString, Entry> m_entries;
    QHash<QString, SidecarEntry> m_sidecars;
    QString m_scanFolder;
    bool m_scanSub = true;
    QStringList m_scanExtra;

    std::thread m_thread;
};
