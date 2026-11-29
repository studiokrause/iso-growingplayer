#include "Player.h"

#include <QThread>
#include <chrono>
#include <cmath>
#include <cstring>

#include <windows.h>
#include <timeapi.h>

extern "C" {
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

namespace {
constexpr int kRate = AudioSource::kRate;
constexpr qint64 kPrerollFrames = 12;     // klatki zdekodowane z wyprzedzeniem dla nastepnego klipu
constexpr qint64 kDecoderReserve = 16;    // tyle danych musi byc za klatka, zeby nie trzeba bylo oprozniac dekodera

void toFraction(double fps, int& num, int& den) {
    static const struct { double f; int n, d; } known[] = {
        {23.976, 24000, 1001}, {24, 24, 1}, {25, 25, 1}, {29.97, 30000, 1001}, {30, 30, 1}, {48, 48, 1},
        {50, 50, 1}, {59.94, 60000, 1001}, {60, 60, 1}, {100, 100, 1}, {120, 120, 1}};
    for (const auto& k : known)
        if (std::abs(fps - k.f) < k.f * 0.0006) { num = k.n; den = k.d; return; }
    num = qMax(1, int(std::lround(fps * 1000)));
    den = 1000;
}

// Obraz UYVY o zadanym rozmiarze; inne proporcje - czarne pasy.
GstBuffer* uyvyBuffer(SwsContext*& sws, const AVFrame* f, int width, int height) {
    const int stride = (width * 2 + 3) & ~3;
    GstBuffer* b = gst_buffer_new_allocate(nullptr, gsize(stride) * gsize(height), nullptr);
    GstMapInfo map;
    if (!gst_buffer_map(b, &map, GST_MAP_WRITE)) { gst_buffer_unref(b); return nullptr; }
    uint32_t* words = reinterpret_cast<uint32_t*>(map.data);
    for (gsize i = 0; i < map.size / 4; ++i) words[i] = 0x10801080u;      // czern: U=128 Y=16 V=128 Y=16
    if (f) {
        const double k = qMin(double(width) / f->width, double(height) / f->height);
        const int w = qBound(2, int(std::lround(f->width * k)) & ~1, width);
        const int h = qBound(2, int(std::lround(f->height * k)) & ~1, height);
        sws = sws_getCachedContext(sws, f->width, f->height, AVPixelFormat(f->format), w, h, AV_PIX_FMT_UYVY422, SWS_BILINEAR,
                                   nullptr, nullptr, nullptr);
        if (sws) {
            uint8_t* dst[4] = {map.data + gsize((height - h) / 2) * gsize(stride) + gsize(((width - w) / 2) & ~1) * 2, nullptr, nullptr, nullptr};
            int dstStride[4] = {stride, 0, 0, 0};
            sws_scale(sws, f->data, f->linesize, 0, f->height, dst, dstStride);
        }
    }
    gst_buffer_unmap(b, &map);
    return b;
}

}  // namespace

Player::Player(Library* library, AudioMonitor* monitor, int index, QObject* parent)
    : QObject(parent), m_library(library), m_monitor(monitor), m_index(index) {
    m_thread = std::thread([this] { run(); });
}

Player::~Player() {
    m_quit = true;
    m_thread.join();
}

// ---------------------------------------------------------------- polecenia (watek okna)
void Player::post(std::function<void()> command) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_commands.push_back(std::move(command));
}

void Player::cue(const Cue& c, bool play) {
    post([this, c, play] { clearNext(); load(c, play); });
}

void Player::setNext(std::optional<Cue> next) {
    post([this, next] {
        clearNext();
        if (next) prepareNext(*next);
    });
}

void Player::unload() {
    post([this] {
        clearNext();
        m_cur.reset();
        m_playing = m_waiting = m_ended = m_loading = false;
        m_pos = 0;
        m_in = 0;
        m_out = -1;
        blank();
    });
}

void Player::play() {
    post([this] {
        if (!m_cur) return;
        if (m_ended && !m_cur->video->file()->isOpen()) {      // od nowa: od poczatku odcinka
            const qint64 end = m_out >= 0 ? m_out : m_cur->video->file()->durationUs();
            if (m_pos >= double(end) - 100000) m_pos = double(m_in);
        } else if (m_ended && m_out >= 0 && m_pos >= double(m_out) - 100000) {
            m_pos = double(m_in);
        }
        m_playing = true;
        m_ended = false;
        if (m_speed <= 0) m_speed = 1.0;
    });
}

void Player::pause() {
    post([this] { m_playing = false; m_waiting = false; });
}

void Player::toggle() {
    post([this] {
        if (!m_cur) return;
        if (m_playing && m_speed > 0) {
            m_playing = false;
            m_waiting = false;
        } else {
            if (m_ended && m_out >= 0 && m_pos >= double(m_out) - 100000) m_pos = double(m_in);
            else if (m_ended && !m_cur->video->file()->isOpen() && m_pos >= double(m_cur->video->file()->durationUs()) - 100000)
                m_pos = double(m_in);
            m_playing = true;
            m_ended = false;
            if (m_speed <= 0) m_speed = 1.0;
        }
    });
}

void Player::setSpeed(double speed) {
    post([this, speed] { m_speed = qBound(0.0, speed, kMaxSpeed); });
}

void Player::seek(qint64 posUs) {
    post([this, posUs] {
        if (!m_cur) return;
        MediaFile& f = *m_cur->video->file();
        const qint64 n = f.frameAt(qMax<qint64>(0, posUs));
        if (m_loading || n < 0) {
            m_cur->cue.inUs = qMax<qint64>(0, posUs);
            m_cur->cue.atLive = false;
            return;
        }
        m_pos = double(f.frameTimeUs(n));
        m_waiting = m_ended = false;
        // wyjscie poza odtwarzany odcinek konczy tryb odcinka
        if (m_out >= 0 && (posUs < m_in - 50000 || posUs >= m_out)) {
            m_in = 0;
            m_out = -1;
            m_loop = false;
        }
        m_resync = true;
    });
}

void Player::step(int frames) {
    post([this, frames] {
        if (!m_cur || m_loading) return;
        MediaFile& f = *m_cur->video->file();
        const qint64 total = f.frames();
        if (!total) return;
        const qint64 now = f.frameAt(qint64(m_pos) + 1000);
        const qint64 n = qBound<qint64>(0, now + frames, total - 1);
        m_pos = double(f.frameTimeUs(n));
        m_playing = m_waiting = m_ended = false;
        if (m_out >= 0 && (qint64(m_pos) < m_in - 50000 || qint64(m_pos) >= m_out)) {
            m_in = 0;
            m_out = -1;
            m_loop = false;
        }
        m_resync = true;
    });
}

void Player::jump(double seconds) {
    post([this, seconds] {
        if (!m_cur || m_loading) return;
        MediaFile& f = *m_cur->video->file();
        const qint64 total = f.frames();
        if (!total) return;
        const qint64 target = qBound<qint64>(0, qint64(m_pos + seconds * 1e6), f.frameTimeUs(total - 1));
        m_pos = double(f.frameTimeUs(f.frameAt(target + 1000)));
        m_waiting = m_ended = false;
        if (m_out >= 0 && (qint64(m_pos) < m_in - 50000 || qint64(m_pos) >= m_out)) {
            m_in = 0;
            m_out = -1;
            m_loop = false;
        }
        m_resync = true;
    });
}

void Player::goLive() {
    post([this] {
        if (!m_cur) return;
        if (m_loading) {            // plik jeszcze sie wczytuje: wystartuje od razu przy koncu
            m_cur->cue.atLive = true;
            m_playing = true;
            return;
        }
        // przy nagraniu dzielonym na czesci "na zywo" jest w ostatniej czesci
        QString path = m_cur->cue.path;
        for (int i = 0; i < 1000; ++i) {
            const QString next = m_library->nextPart(path);
            if (next.isEmpty()) break;
            path = next;
        }
        if (path != m_cur->cue.path) {
            Cue c;
            c.path = path;
            c.atLive = true;
            clearNext();
            load(c, true);
            return;
        }
        m_in = 0;
        m_out = -1;
        m_loop = false;
        m_speed = 1.0;
        MediaFile& f = *m_cur->video->file();
        const qint64 total = f.frames();
        if (!total) return;
        const qint64 target = qMax<qint64>(0, f.durationUs() - qint64((f.isOpen() ? m_bufferS : 0.05) * 1e6));
        m_pos = double(f.frameTimeUs(f.frameAt(target)));
        m_playing = true;
        m_waiting = m_ended = false;
        m_resync = true;
    });
}

void Player::playRange(qint64 inUs, qint64 outUs, bool loop) {
    post([this, inUs, outUs, loop] {
        if (!m_cur || m_loading || outUs <= inUs) return;
        m_in = qMax<qint64>(0, inUs);
        m_out = outUs;
        m_loop = loop;
        m_pos = double(m_in);
        if (m_speed <= 0) m_speed = 1.0;
        m_playing = true;
        m_waiting = m_ended = false;
        m_resync = true;
    });
}

void Player::setLoop(bool loop) {
    post([this, loop] { m_loop = loop; });
}
void Player::setBuffer(double seconds) {
    post([this, seconds] { m_bufferS = qBound(0.2, seconds, 30.0); });
}
void Player::setFollowParts(bool on) {
    post([this, on] {
        m_follow = on;
        if (!on && m_nextIsPart) clearNext();
    });
}
void Player::setVarispeedAudio(bool on) {
    post([this, on] { m_varispeedAudio = on; });
}
void Player::setNdi(bool on, const QString& name) {
    post([this, on, name] {
        if (m_ndi.running() && (!on || name != m_ndiName)) m_ndi.stop();
        m_ndiName = name;
        m_ndiWanted = on;
        if (on && !m_ndi.running()) {
            QString error;
            if (!m_ndi.start(name, error)) {
                m_ndiWanted = false;
                emit problem(QStringLiteral("ndi"), error);
            }
        }
        m_shown = -1;       // przygotuj obraz dla wyjscia
        m_formatDirty = true;
    });
}
void Player::setOutputFormat(const OutputFormat& format) {
    post([this, format] {
        m_format = format;
        m_formatDirty = true;
        m_shown = -1;
    });
}
void Player::setPreviewSize(const QSize& size) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (size.width() > 15 && size.height() > 15) m_previewSize = size;
}

PlayerStatus Player::status() {
    m_notified = false;
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_status;
}

QImage Player::frame() {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_image;
}

// ---------------------------------------------------------------- watek odtwarzacza
void Player::load(const Cue& c, bool play) {
    auto l = std::make_unique<Loaded>();
    l->cue = c;
    MediaFilePtr f = m_library->open(c.path);
    if (!f) return;
    l->video = std::make_unique<FrameSource>(f);
    l->audio = std::make_unique<AudioSource>(f);
    adopt(std::move(l));
    m_playing = play;
}

void Player::adopt(std::unique_ptr<Loaded> loaded) {
    m_cur = std::move(loaded);
    const Cue& c = m_cur->cue;
    m_in = c.inUs;
    m_out = c.outUs;
    m_loop = c.loop;
    m_speed = qBound(0.0, c.speed, kMaxSpeed);
    m_pos = double(c.inUs);
    m_waiting = m_ended = m_endedFile = false;
    m_loading = true;
    m_loadingSince = MediaFile::nowMs();
    m_shown = -1;
    m_formatDirty = true;
    m_audioErrors = 0;
    m_resync = true;
}

// Przygotowanie nastepnego klipu w tle: otwarcie pliku i zdekodowanie pierwszych klatek, zeby ciecie bylo natychmiastowe
// i mialo zapas, gdy komputer jest zajety.
void Player::prepareNext(const Cue& c) {
    m_nextCue = c;
    m_nextIsPart = false;
    m_cancel = std::make_shared<std::atomic<bool>>(false);
    m_hurry = std::make_shared<std::atomic<bool>>(false);
    Library* library = m_library;
    m_prepared = std::async(std::launch::async, [library, c, cancel = m_cancel, hurry = m_hurry]() -> std::unique_ptr<Loaded> {
        auto l = std::make_unique<Loaded>();
        l->cue = c;
        MediaFilePtr f = library->open(c.path);
        if (!f) return nullptr;
        for (int i = 0; i < 300 && !*cancel; ++i) {
            if (f->frames() > 0 && (f->durationUs() > c.inUs || !f->isOpen())) break;
            QThread::msleep(20);
        }
        l->video = std::make_unique<FrameSource>(f);
        l->audio = std::make_unique<AudioSource>(f);
        const qint64 n = f->frameAt(c.inUs + 1000);
        if (n >= 0) {
            // po jednej klatce od klatki kluczowej, z przerwami: przygotowanie nie moze zabierac mocy graczom, ktore
            // wlasnie nadaja; gdy klip jest potrzebny od razu (hurry), konczy bez przerw
            qint64 last = qMin(n + kPrerollFrames, f->frames() - 1);
            if (f->isOpen()) last = qMax(n, qMin(last, f->frames() - 1 - kDecoderReserve));
            for (qint64 k = f->keyBefore(f->decodeIndex(n)); k <= last && !*cancel; ++k) {
                l->video->frame(k);
                if (!*hurry) QThread::msleep(8);
            }
            if (!*cancel) l->video->frame(n);
        }
        return l;
    });
}

void Player::clearNext() {
    if (m_cancel) *m_cancel = true;
    if (m_prepared.valid()) m_dropped.push_back(std::move(m_prepared));       // nie czekamy w watku odtwarzacza
    m_nextCue.reset();
    m_nextIsPart = false;
}

std::unique_ptr<Player::Loaded> Player::takeNext() {
    std::unique_ptr<Loaded> l;
    if (m_hurry) *m_hurry = true;
    if (m_prepared.valid()) l = m_prepared.get();
    m_nextCue.reset();
    m_nextIsPart = false;
    return l;
}

qint64 Player::frameUs(const MediaFile::State& s) const { return s.fps > 1 ? qint64(1e6 / s.fps) : 40000; }

void Player::updateFormat(const MediaFile::State* s) {
    int w = m_format.width, h = m_format.height;
    double fps = m_format.fps;
    if (s) {
        ClipInfo info;
        const bool known = m_cur && m_library->clip(m_cur->cue.path, info);
        if (!w) w = s->video.width ? s->video.width : known ? info.width : 0;
        if (!h) h = s->video.height ? s->video.height : known ? info.height : 0;
        if (m_frame && (!w || !h)) { w = m_frame->width; h = m_frame->height; }
        if (fps <= 0) fps = known && info.fps > 1 ? info.fps : s->fps;
    }
    // dopoki parametry pliku nie sa znane, zostaje poprzedni format - wyjscie nie powinno skakac
    if (w >= 16 && h >= 16) { w &= ~1; h &= ~1; }
    else { w = m_outW; h = m_outH; }
    int num = m_num, den = m_den;
    if (fps > 1) toFraction(qMin(fps, 120.0), num, den);
    if (w != m_outW || h != m_outH) {
        m_outW = w;
        m_outH = h;
        if (m_ndiFrame) { gst_buffer_unref(m_ndiFrame); m_ndiFrame = nullptr; }
        if (m_black) { gst_buffer_unref(m_black); m_black = nullptr; }
        m_shown = -1;
    }
    if (num != m_num || den != m_den) {
        m_num = num;
        m_den = den;
        m_resync = true;
    }
}

void Player::blank() {
    m_frame.reset();
    m_shown = -1;
    if (m_ndiFrame) { gst_buffer_unref(m_ndiFrame); m_ndiFrame = nullptr; }
    std::lock_guard<std::mutex> lock(m_mutex);
    m_image = QImage();
}

void Player::show(qint64 n) {
    MediaFile& file = *m_cur->video->file();
    QSize preview;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        preview = m_previewSize;
    }
    const bool newFrame = n != m_shown || file.generation() != m_shownGeneration;
    if (!newFrame && preview == m_shownPreview && (!m_ndi.running() || m_ndiFrame)) return;
    if (newFrame) {
        FramePtr f = m_cur->video->frame(n);
        if (!f) {
            if (++m_audioErrors == 25) emit problem(QStringLiteral("decode"), m_cur->cue.path);
            return;
        }
        m_audioErrors = 0;
        // kontener bez rozmiaru obrazu (MPEG-TS): format wyjscia znamy dopiero po zdekodowaniu klatki
        if (!m_format.width && (!m_frame || m_frame->width != f->width || m_frame->height != f->height) &&
            (f->width != m_outW || f->height != m_outH))
            m_formatDirty = true;
        m_frame = f;
        m_shown = n;
        m_shownGeneration = file.generation();
        if (m_ndiFrame) { gst_buffer_unref(m_ndiFrame); m_ndiFrame = nullptr; }
    }
    if (!m_frame) return;
    if (m_ndi.running() && !m_ndiFrame) m_ndiFrame = uyvyBuffer(m_swsNdi, m_frame.get(), m_outW, m_outH);
    m_shownPreview = preview;
    const QImage img = frameToImage(m_swsPreview, m_frame.get(), preview, SWS_BILINEAR);
    std::lock_guard<std::mutex> lock(m_mutex);
    m_image = img;
}

void Player::output(const float* audio, int samples) {
    if (m_monitor) m_monitor->push(m_index, audio, samples);
    if (!m_ndi.running()) return;
    GstBuffer* frame = m_ndiFrame;
    if (!frame) {
        if (!m_black) m_black = uyvyBuffer(m_swsNdi, nullptr, m_outW, m_outH);
        frame = m_black;
    }
    m_ndi.push(frame, m_outW, m_outH, m_num, m_den, audio, samples);
    const QString error = m_ndi.takeError();
    if (!error.isEmpty()) {
        m_ndi.stop();
        m_ndiWanted = false;
        emit problem(QStringLiteral("ndi"), error);
    }
}

void Player::publish() {
    PlayerStatus s;
    if (m_cur) {
        MediaFile& f = *m_cur->video->file();
        const MediaFile::State st = f.state();
        s.state = m_loading ? PlayerStatus::Loading : m_playing ? (m_waiting ? PlayerStatus::Waiting : PlayerStatus::Playing)
                  : m_ended ? PlayerStatus::Ended : PlayerStatus::Paused;
        s.path = m_cur->cue.path;
        s.cueId = m_cur->cue.id;
        s.posUs = m_loading ? 0 : qint64(m_pos);
        s.durationUs = st.durationUs;
        s.inUs = m_in;
        s.outUs = m_out;
        s.loop = m_loop;
        s.open = f.isOpen();
        s.flowing = f.isFlowing();
        s.missing = st.missing;
        s.fps = st.fps;
        s.width = st.video.width ? st.video.width : (m_frame ? m_frame->width : 0);
        s.height = st.video.height ? st.video.height : (m_frame ? m_frame->height : 0);
        s.bufferHave = qMax(0.0, (double(st.durationUs) - (m_loading ? 0.0 : m_pos)) / 1e6);
        s.atLive = s.open && !m_loading && s.bufferHave <= m_bufferS + 1.5;
        s.frame = m_shown;
    }
    s.speed = m_speed;
    s.bufferNeed = m_bufferS;
    s.wantsPlay = m_playing;
    s.ndi = m_ndi.running();
    s.outWidth = m_outW;
    s.outHeight = m_outH;
    s.outFps = double(m_num) / m_den;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_status = s;
    }
    if (!m_notified.exchange(true)) emit updated();
}

void Player::tick(double seconds) {
    const int samples = int((m_tickCount + 1) * kRate * m_den / m_num - m_tickCount * kRate * m_den / m_num);
    ++m_tickCount;
    std::vector<float> audio(size_t(samples) * 2, 0.f);

    for (auto it = m_dropped.begin(); it != m_dropped.end();)
        it = it->wait_for(std::chrono::seconds(0)) == std::future_status::ready ? m_dropped.erase(it) : it + 1;

    if (!m_cur) {
        if (m_formatDirty) { updateFormat(nullptr); m_formatDirty = false; }
        output(audio.data(), samples);
        return;
    }
    MediaFile& file = *m_cur->video->file();
    MediaFile::State st = file.state();
    const qint64 frame = frameUs(st);
    const qint64 avail = st.durationUs;
    const bool open = file.isOpen(), flowing = file.isFlowing();
    const qint64 buffer = qint64(m_bufferS * 1e6);

    if (m_loading) {
        // plik otwarty dopiero przed chwila: biblioteka moze jeszcze nie wiedziec, czy jest nagrywany
        if (MediaFile::nowMs() - m_loadingSince < 30 || !settle()) {
            updateFormat(&st);
            output(audio.data(), samples);
            return;
        }
    }
    // Format wyjscia ustalany po wczytaniu pliku (kazda zmiana restartuje zrodlo NDI). Przy kilku pierwszych
    // klatkach oszacowanie klatkazu moze byc jeszcze niedokladne - wtedy sprawdzamy ponownie.
    if (m_formatDirty) {
        updateFormat(&st);
        m_formatDirty = st.frames < 12 && open;
    }

    // nagranie dzielone na czesci: nastepna czesc przygotowujemy tuz przed koncem biezacej
    if (m_follow && !m_nextCue && m_out < 0 && !open && m_cur->cue.id == 0 && m_playing && double(avail) - m_pos < 3e6) {
        const QString next = m_library->nextPart(m_cur->cue.path);
        if (!next.isEmpty()) {
            Cue c;
            c.path = next;
            c.speed = m_speed;
            prepareNext(c);
            m_nextIsPart = true;
        }
    }

    // zakonczone wczesniej na koncu pliku, a nagranie ruszylo dalej
    if (m_ended && m_endedFile && open && avail - qint64(m_pos) > buffer) {
        m_playing = true;
        m_ended = m_endedFile = false;
    }

    bool advanced = false;
    if (m_playing) {
        const qint64 limit = m_out;
        if (m_waiting) {
            const qint64 have = avail - qint64(m_pos);
            if (have >= buffer || (!flowing && have > frame * 3 / 2) || !open || (limit >= 0 && limit <= avail)) m_waiting = false;
        }
        if (!m_waiting && m_speed > 0) {
            if (m_speed > 1.0001 && open && flowing && limit < 0 && m_pos + m_speed * seconds * 1e6 >= double(avail - buffer)) {
                m_speed = 1.0;
                emit caughtUp();
            }
            double next = m_pos + m_speed * seconds * 1e6;
            const double lastFrame = double(qMax<qint64>(0, avail - frame));
            if (limit >= 0 && next >= double(limit) - 500 && (limit <= avail || !open)) {
                // koniec odcinka
                if (m_loop) {
                    next = double(m_in) + qBound(0.0, next - double(limit), double(frame));
                    m_resync = true;
                } else {
                    if (m_nextCue && cut(audio, samples)) return;
                    // stoimy na ostatniej klatce odcinka
                    next = double(file.frameTimeUs(file.frameAt(qMin(qint64(m_pos), limit - frame / 2))));
                    m_playing = false;
                    m_ended = true;
                    emit finished(m_cur->cue.id);
                }
                m_pos = next;
            } else if (open && (limit < 0 || limit > avail)) {    // odcinek dostepny w calosci gramy jak z gotowego pliku
                // przy plynacych danych zostawiamy zapas; po przerwie w nagrywaniu gramy do ostatniej klatki
                // zapas musi byc wiekszy niz liczba klatek trzymanych w dekoderze, inaczej trzeba by go oprozniac i zaczynac od klatki kluczowej
                const double margin = double(qBound<qint64>(frame * 2, qMax<qint64>(frame * 12, 250000), buffer / 2));
                const double edge = flowing ? lastFrame - margin : lastFrame;
                if (next > edge + 500) {
                    next = qMax(m_pos, edge);
                    m_waiting = true;
                }
                advanced = next > m_pos;
                m_pos = next;
            } else if (next >= double(avail) - 500) {
                // koniec zamknietego pliku
                if (limit >= 0 && m_loop) {
                    m_pos = double(m_in);
                    m_resync = true;
                } else {
                    if (m_nextCue && cut(audio, samples)) return;
                    m_pos = lastFrame;
                    // czesc dzielonego nagrania: nastepna pojawi sie za chwile w pliku opisu
                    m_playing = false;
                    m_ended = true;
                    m_endedFile = limit < 0;
                    emit finished(m_cur->cue.id);
                }
            } else {
                advanced = true;
                m_pos = next;
            }
        }
    }

    // plik przepisany (finalizacja): klatka o tej samej pozycji
    const qint64 n = file.frameAt(qint64(m_pos) + frame / 4);
    if (n >= 0) show(n);

    // dzwiek odpowiada pokazywanej klatce: od biezacej pozycji przez czas jednej klatki wyjscia
    if (advanced && audible()) m_cur->audio->render(m_pos, m_speed, audio.data(), samples);
    output(audio.data(), samples);

    // dekodowanie z wyprzedzeniem (po wyslaniu klatki): chwilowe obciazenie komputera nie opoznia kolejnych taktow
    if (advanced && n >= 0) {
        const qint64 total = file.frames();
        const qint64 ahead = n + qMax<qint64>(2, qint64(std::ceil(m_speed * 6)));
        const qint64 target = m_out >= 0 ? qMin(ahead, file.frameAt(m_out - frame / 2)) : ahead;
        if (target > n && target < total && (!open || target + kDecoderReserve < total)) m_cur->video->frame(target);
    }
}

bool Player::audible() const {
    return std::abs(m_speed - 1.0) < 0.001 || (m_varispeedAudio && m_speed >= 0.5 && m_speed <= 2.0);
}

// Konczy wczytywanie, gdy w pliku jest juz potrzebne miejsce: ustawia pozycje startowa.
bool Player::settle() {
    MediaFile& file = *m_cur->video->file();
    const MediaFile::State st = file.state();
    const qint64 frame = frameUs(st), avail = st.durationUs, buffer = qint64(m_bufferS * 1e6);
    const bool open = file.isOpen(), flowing = file.isFlowing();
    const Cue& c = m_cur->cue;
    const bool ready = st.frames > 0 && (c.atLive ? st.caughtUp : (avail > c.inUs || (!open && st.caughtUp)));
    if (!ready) return false;
    m_loading = false;
    qint64 target = c.atLive ? qMax<qint64>(0, avail - (open ? buffer : 50000)) : c.inUs;
    target = qBound<qint64>(0, target, qMax<qint64>(0, avail - frame));
    m_pos = double(file.frameTimeUs(file.frameAt(target + 1000)));
    // start przy koncu pliku, w ktorym nie ma jeszcze calego bufora: najpierw czekamy
    m_waiting = c.atLive && m_playing && open && flowing && avail - qint64(m_pos) < buffer - 2 * frame;
    m_formatDirty = true;
    m_resync = true;
    return true;
}

// Ciecie na przygotowany nastepny klip (albo nastepna czesc nagrania): pierwsza klatka wychodzi w tym samym takcie.
bool Player::cut(std::vector<float>& audio, int samples) {
    auto l = takeNext();
    if (!l) return false;
    const bool part = l->cue.id == 0;
    const double speed = m_speed;
    adopt(std::move(l));
    if (part || m_cur->cue.keepSpeed) m_speed = speed;
    m_playing = true;
    if (settle()) {
        MediaFile& file = *m_cur->video->file();
        const MediaFile::State st = file.state();
        updateFormat(&st);
        m_formatDirty = false;
        const qint64 n = file.frameAt(qint64(m_pos) + frameUs(st) / 4);
        if (n >= 0) show(n);
        if (m_speed > 0 && audible()) m_cur->audio->render(m_pos, m_speed, audio.data(), samples);
        m_resync = false;        // klatka byla przygotowana - zegar wyjscia idzie dalej bez przerwy
    }
    if (!part) emit advanced(m_cur->cue.id);
    publish();
    output(audio.data(), samples);
    return true;
}

void Player::run() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    timeBeginPeriod(1);
    using clock = std::chrono::steady_clock;
    auto next = clock::now();
    while (!m_quit) {
        std::deque<std::function<void()>> commands;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            commands.swap(m_commands);
        }
        for (auto& c : commands) c();
        const double seconds = double(m_den) / m_num;
        tick(seconds);
        publish();
        const auto period = std::chrono::duration_cast<clock::duration>(std::chrono::duration<double>(seconds));
        next += period;
        const auto now = clock::now();
        if (m_resync) {
            // po skoku albo zmianie klipu zegar zaczyna od nowa - czas dekodowania nie liczy sie jako odtwarzanie
            m_resync = false;
            next = now + period;
        } else if (now > next + 3 * period) {
            // zaleglosc: nadrabiamy czas, nie liczbe klatek
            const double lost = std::chrono::duration<double>(now - next).count();
            if (m_playing && !m_waiting && !m_loading && m_cur && lost < 1.0) {
                const double end = double(m_out >= 0 ? m_out : m_cur->video->file()->durationUs()) - 40000;
                m_pos = qMax(m_pos, qMin(m_pos + lost * m_speed * 1e6, end));
            }
            next = now;
        }
        std::this_thread::sleep_until(next);
    }
    clearNext();
    m_dropped.clear();
    m_ndi.stop();
    m_cur.reset();
    if (m_ndiFrame) gst_buffer_unref(m_ndiFrame);
    if (m_black) gst_buffer_unref(m_black);
    sws_freeContext(m_swsPreview);
    sws_freeContext(m_swsNdi);
    timeEndPeriod(1);
}
