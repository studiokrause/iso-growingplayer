#pragma once
#include <QImage>
#include <QObject>
#include <QSize>
#include <QString>
#include <atomic>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "Library.h"
#include "media/Decoder.h"
#include "media/Outputs.h"

struct SwsContext;

// Co odtwarzac: plik, opcjonalnie odcinek [inUs, outUs) i predkosc.
struct Cue {
    QString path;
    qint64 inUs = 0;
    qint64 outUs = -1;          // -1 = do konca pliku (tez rosnacego)
    double speed = 1.0;
    bool loop = false;
    bool atLive = false;        // start tuz przy koncu rosnacego pliku
    bool keepSpeed = false;     // przy cieciu na ten klip zostaje biezaca predkosc odtwarzacza
    quint64 id = 0;             // identyfikator klipu playlisty (0 = zwykly plik)
};

struct PlayerStatus {
    enum State { Empty, Loading, Paused, Playing, Waiting, Ended };
    State state = Empty;
    QString path;
    quint64 cueId = 0;
    qint64 posUs = 0, durationUs = 0;
    qint64 inUs = 0, outUs = -1;
    bool loop = false;
    double speed = 1.0;
    double bufferHave = 0, bufferNeed = 0;     // sekundy
    bool open = false, flowing = false, atLive = false, missing = false;
    bool wantsPlay = false;
    double fps = 0;
    int width = 0, height = 0;
    bool ndi = false;
    int outWidth = 0, outHeight = 0;
    double outFps = 0;
    qint64 frame = -1;
};

struct OutputFormat {
    int width = 0, height = 0;   // 0 = jak w pliku
    double fps = 0;              // 0 = jak w pliku
};

// Jeden odtwarzacz z wlasnym watkiem i zegarem: podglad w oknie, wyjscie NDI i dzwiek. Dwa niezalezne egzemplarze
// pracuja jak w systemie powtorek: przegladanie materialu i odtwarzanie playlisty.
class Player : public QObject {
    Q_OBJECT
public:
    Player(Library* library, AudioMonitor* monitor, int index, QObject* parent = nullptr);
    ~Player() override;

    void cue(const Cue& cue, bool play);
    void setNext(std::optional<Cue> next);      // nastepny klip - przygotowywany z wyprzedzeniem, ciecie bez przerwy
    void unload();
    void play();
    void pause();
    void toggle();
    void setSpeed(double speed);
    void seek(qint64 posUs);
    void step(int frames);
    void jump(double seconds);
    void goLive();
    void playRange(qint64 inUs, qint64 outUs, bool loop);
    void setLoop(bool loop);
    void setBuffer(double seconds);
    void setFollowParts(bool on);
    void setVarispeedAudio(bool on);
    void setNdi(bool on, const QString& name);
    void setOutputFormat(const OutputFormat& format);
    void setPreviewSize(const QSize& size);

    PlayerStatus status();
    QImage frame();

    static constexpr double kMaxSpeed = 2.0;

signals:
    void updated();
    void advanced(quint64 cueId);        // przejscie na przygotowany nastepny klip
    void finished(quint64 cueId);        // koniec odcinka / pliku
    void caughtUp();                     // przyspieszone odtwarzanie dogonilo nagranie - wraca 100%
    void problem(const QString& what, const QString& detail);

private:
    struct Loaded {
        Cue cue;
        std::unique_ptr<FrameSource> video;
        std::unique_ptr<AudioSource> audio;
    };
    void post(std::function<void()> command);
    void run();
    void tick(double seconds);
    void load(const Cue& cue, bool play);
    void adopt(std::unique_ptr<Loaded> loaded);
    void prepareNext(const Cue& cue);
    std::unique_ptr<Loaded> takeNext();
    void clearNext();
    bool settle();
    bool cut(std::vector<float>& audio, int samples);
    bool audible() const;
    void show(qint64 n);
    void blank();
    void output(const float* audio, int samples);
    void publish();
    qint64 frameUs(const MediaFile::State& s) const;
    void updateFormat(const MediaFile::State* s);

    Library* const m_library;
    AudioMonitor* const m_monitor;
    const int m_index;

    std::mutex m_mutex;                      // kolejka polecen, stan i obraz
    std::deque<std::function<void()>> m_commands;
    PlayerStatus m_status;
    QImage m_image;
    QSize m_previewSize{960, 540};
    std::atomic<bool> m_quit{false};
    std::atomic<bool> m_notified{false};

    // ponizej tylko watek odtwarzacza
    std::unique_ptr<Loaded> m_cur;
    std::optional<Cue> m_nextCue;
    bool m_nextIsPart = false;
    std::future<std::unique_ptr<Loaded>> m_prepared;
    std::vector<std::future<std::unique_ptr<Loaded>>> m_dropped;
    std::shared_ptr<std::atomic<bool>> m_cancel, m_hurry;
    double m_pos = 0;                        // us
    qint64 m_in = 0, m_out = -1;
    bool m_loop = false;
    double m_speed = 1.0;
    bool m_playing = false, m_waiting = false, m_ended = false, m_endedFile = false, m_loading = false;
    qint64 m_loadingSince = 0;
    double m_bufferS = 2.0;
    bool m_follow = true;
    bool m_varispeedAudio = false;
    qint64 m_shown = -1;
    quint64 m_shownGeneration = 0;
    QSize m_shownPreview;
    int m_outW = 1920, m_outH = 1080, m_num = 25, m_den = 1;
    OutputFormat m_format;
    bool m_formatDirty = true;
    FramePtr m_frame;
    GstBuffer* m_ndiFrame = nullptr;
    GstBuffer* m_black = nullptr;
    NdiOutput m_ndi;
    bool m_ndiWanted = false;
    QString m_ndiName;
    quint64 m_tickCount = 0;
    int m_audioErrors = 0;
    bool m_resync = false;
    SwsContext* m_swsPreview = nullptr;
    SwsContext* m_swsNdi = nullptr;

    std::thread m_thread;
};
