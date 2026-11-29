#pragma once
#include <QString>
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

#include "Demux.h"

// Jedno nagranie na dysku: czytnik kontenera i indeks probek, uzupelniany w miare przyrostu pliku.
// poll() wola tylko watek indeksowania (albo jeden watek testowy); pozostale metody sa bezpieczne dla wielu watkow.
// Czas "na osi" liczony jest w mikrosekundach od pierwszej klatki obrazu.
class MediaFile {
public:
    struct State {
        VideoTrack video;
        AudioTrack audio;
        qint64 frames = 0;
        qint64 durationUs = 0;          // tyle mozna teraz odtworzyc
        qint64 declaredUs = 0;          // dlugosc zapisana w kontenerze (pliki zamkniete)
        double fps = 0;                 // oszacowany z indeksu
        qint64 size = 0;
        qint64 indexedBytes = 0;
        qint64 changedAtMs = 0;         // zegar monotoniczny: kiedy plik ostatnio urosl
        bool caughtUp = false;          // indeks siega konca pliku
        bool missing = false;           // plik zniknal (usuniety / przemianowany)
        bool unsupported = false;
    };

    explicit MediaFile(QString path);

    const QString& path() const { return m_path; }
    // Przetwarza nowe dane (ok. budget bajtow). Zwraca true, gdy zostalo cos do zrobienia od razu.
    bool poll(qint64 budget = 32 * 1024 * 1024);
    // Stan nagrania ustalany przez biblioteke: open = nagranie niezakonczone (moga dojsc dane), flowing = dane wlasnie
    // przychodza. Plik, do ktorego dane nie plyna, dostaje tez ostatnia klatke (MPEG-TS).
    void setLive(bool open, bool flowing) {
        m_open = open;
        m_flowing = open && flowing;
        m_finished = !m_flowing;
    }
    bool isOpen() const { return m_open; }
    bool isFlowing() const { return m_flowing; }

    State state() const;
    qint64 durationUs() const;
    qint64 frames() const;
    quint64 generation() const { return m_generation; }       // zmienia sie po przepisaniu pliku

    // Obraz - indeksy "d" w kolejnosci dekodowania, "n" w kolejnosci wyswietlania.
    qint64 frameAt(qint64 timeUs) const;                     // numer n ostatniej klatki nie pozniejszej niz timeUs
    qint64 frameTimeUs(qint64 n) const;
    qint64 decodeIndex(qint64 n) const;
    qint64 keyBefore(qint64 d) const;
    bool videoSample(qint64 d, Sample& s) const;
    qint64 originUs() const;
    // Dzwiek
    qint64 audioIndexAt(qint64 timeUs) const;                // -1 = brak
    bool audioSample(qint64 i, Sample& s) const;

    bool readSample(const FileReader& f, const Sample& s, bool video, QByteArray& out) const;

    static qint64 nowMs();      // zegar monotoniczny

private:
    void apply(ScanBatch& batch);
    qint64 durationLocked() const;

    const QString m_path;
    mutable std::mutex m_mutex;
    std::unique_ptr<Demuxer> m_demux;
    std::vector<Sample> m_video, m_audio;
    std::vector<quint32> m_order;           // n -> d
    VideoTrack m_vt;
    AudioTrack m_at;
    qint64 m_origin = 0;
    bool m_haveOrigin = false;
    qint64 m_frameUs = 40000;
    qint64 m_declared = 0;
    qint64 m_size = -1;
    qint64 m_indexed = 0;
    qint64 m_changedAt = 0;
    bool m_caughtUp = false;
    bool m_missing = false;
    bool m_unsupported = false;
    bool m_flushed = false;
    std::atomic<bool> m_finished{false};
    std::atomic<bool> m_open{true};
    std::atomic<bool> m_flowing{true};
    std::atomic<quint64> m_generation{1};
};

using MediaFilePtr = std::shared_ptr<MediaFile>;
