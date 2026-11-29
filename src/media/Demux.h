#pragma once
#include <QByteArray>
#include <QString>
#include <cstdint>
#include <memory>
#include <vector>

#include "FileReader.h"

// Wlasne czytniki kontenerow MP4/MOV, MKV i MPEG-TS dla plikow, ktore jeszcze rosna. Czytnik przetwarza wylacznie
// kompletne jednostki (fragment MP4, blok MKV, pakiet PES) i pamieta, gdzie skonczyl - niedopisana koncowka pliku
// jest po prostu czytana przy nastepnym przejsciu.

enum class Codec { None, H264, H265, AV1, ProRes, AAC };

struct Sample {
    qint64 offset = 0;       // polozenie danych w pliku (TS: pierwszy pakiet PES)
    qint64 pts = 0;          // mikrosekundy, czas kontenera
    quint32 size = 0;        // liczba bajtow (TS: dlugosc odcinka z pakietami tego PES)
    quint32 duration = 0;    // mikrosekundy; 0 = nieznany
    bool key = false;
};

struct VideoTrack {
    Codec codec = Codec::None;
    int width = 0, height = 0;
    QByteArray extradata;        // avcC / hvcC / av1C
};

struct AudioTrack {
    Codec codec = Codec::None;
    int rate = 0, channels = 0;
    QByteArray extradata;        // AudioSpecificConfig; pusty w MPEG-TS (naglowki ADTS)
};

struct ScanBatch {
    bool reset = false;          // plik przepisano (finalizacja MP4) - probki zastepuja dotychczasowe
    bool more = false;           // wyczerpany limit przejscia, w pliku sa jeszcze dane do przeczytania
    std::vector<Sample> video, audio;
};

class Demuxer {
public:
    virtual ~Demuxer() = default;
    // Czyta nowe dane (nie wiecej niz ok. budget bajtow naglowkow) i dopisuje probki do partii.
    virtual void scan(const FileReader& f, qint64 budget, ScanBatch& out) = 0;
    // Plik nie bedzie juz rosl: wydaj to, co czekalo na ciag dalszy (ostatnia klatka MPEG-TS).
    virtual void flush(const FileReader&, ScanBatch&) {}
    // Skompresowane dane probki (bez naglowkow kontenera).
    virtual bool readSample(const FileReader& f, const Sample& s, bool video, QByteArray& out) const;
    // Ustawia czytanie w poblizu polozenia offset (po rozpoznaniu sciezek na poczatku pliku) - do miniatur duzych
    // plikow. false = kontener tego nie potrafi.
    virtual bool seekNear(const FileReader&, qint64) { return false; }
    // Dlugosc zapisana w kontenerze (us); 0 = brak.
    virtual qint64 declaredDurationUs() const { return 0; }
    // Ile bajtow pliku juz przeanalizowano (postep indeksowania).
    virtual qint64 position() const = 0;

    const VideoTrack& video() const { return m_video; }
    const AudioTrack& audio() const { return m_audio; }

    // Rozpoznaje kontener po zawartosci; nullptr = nieobslugiwany (albo plik jeszcze za krotki).
    static std::unique_ptr<Demuxer> create(const FileReader& f, const QString& path);

protected:
    VideoTrack m_video;
    AudioTrack m_audio;
};

std::unique_ptr<Demuxer> makeMp4Demuxer();
std::unique_ptr<Demuxer> makeMkvDemuxer();
std::unique_ptr<Demuxer> makeTsDemuxer();
// Szybka dlugosc pliku MPEG-TS (znaczniki z poczatku i konca), us; 0 = nieznana.
qint64 tsQuickDurationUs(const FileReader& f);
