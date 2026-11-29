#pragma once
#include <QImage>
#include <deque>
#include <memory>
#include <vector>

#include "MediaFile.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libswresample/swresample.h>
}

struct SwsContext;

using FramePtr = std::shared_ptr<AVFrame>;      // pts = znacznik probki w kontenerze (us)

// Macierz kolorow klatki (BT.601 / BT.709) dla swscale.
const int* matrixFor(const AVFrame* f);
// Klatka jako obraz RGB dopasowany do ramki area (proporcje zachowane); flags = tryb skalowania swscale.
QImage frameToImage(SwsContext*& sws, const AVFrame* f, const QSize& area, int flags);

// Dekoder obrazu: libavcodec (H.264, H.265, ProRes) albo dav1d (AV1).
class VideoDecoder {
public:
    virtual ~VideoDecoder() = default;
    // Wysyla probke; false = dekoder musi najpierw oddac klatki (ponowic po receive).
    virtual bool send(const QByteArray& data, qint64 pts) = 0;
    // Koniec danych: oddaj wszystko, co zostalo w srodku.
    virtual void drain() = 0;
    // Nastepna gotowa klatka albo nullptr.
    virtual FramePtr receive() = 0;
    virtual void flush() = 0;

    static std::unique_ptr<VideoDecoder> create(const VideoTrack& track);
};

// Dostep do dowolnej klatki jednego pliku: sam wybiera, czy dekodowac dalej, czy zaczac od klatki kluczowej,
// i pamieta ostatnio zdekodowane klatki (cofanie o klatke bez ponownego dekodowania).
class FrameSource {
public:
    explicit FrameSource(MediaFilePtr file);

    const MediaFilePtr& file() const { return m_file; }
    // Klatka o numerze n (kolejnosc wyswietlania); nullptr, gdy nie da sie jej odczytac.
    FramePtr frame(qint64 n);
    int errors() const { return m_errors; }

private:
    bool prepare();
    void remember(const FramePtr& f);
    FramePtr cached(qint64 pts) const;

    MediaFilePtr m_file;
    FileReader m_reader;
    std::unique_ptr<VideoDecoder> m_dec;
    std::deque<FramePtr> m_cache;
    size_t m_cacheLimit = 32;
    qint64 m_next = -1;                 // nastepna probka (kolejnosc dekodowania) do wyslania; -1 = trzeba zaczac od nowa
    qint64 m_lastOut = 0;
    bool m_haveOut = false;
    bool m_draining = false;
    quint64 m_generation = 0;
    int m_errors = 0;
    QByteArray m_packet;
};

// Dzwiek jednego pliku jako 48 kHz, stereo, float - z odczytem w dowolnym miejscu i ze zmienna predkoscia.
class AudioSource {
public:
    static constexpr int kRate = 48000;
    explicit AudioSource(MediaFilePtr file);
    ~AudioSource();
    AudioSource(const AudioSource&) = delete;
    AudioSource& operator=(const AudioSource&) = delete;

    // Wypelnia out (frames * 2 probek) materialem od czasu startUs, z predkoscia speed (czas pliku / czas wyjscia).
    void render(double startUs, double speed, float* out, int frames);

private:
    struct Chunk {
        qint64 index = -1;
        qint64 pts = 0;                 // czas na osi pliku (us)
        std::vector<float> pcm;         // przeplatane stereo
    };
    const Chunk* chunk(qint64 index);
    bool open();
    void close();
    bool decode(qint64 index, std::vector<float>& pcm);

    MediaFilePtr m_file;
    FileReader m_reader;
    AVCodecContext* m_ctx = nullptr;
    SwrContext* m_swr = nullptr;
    int m_swrRate = 0, m_swrChannels = 0, m_swrFormat = -1;
    qint64 m_decoded = -2;              // ostatnia zdekodowana probka
    std::deque<Chunk> m_cache;
    quint64 m_generation = 0;
    bool m_failed = false;
};
