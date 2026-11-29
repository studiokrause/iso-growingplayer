#include "Decoder.h"

#include <QThread>
#include <algorithm>
#include <cstring>

extern "C" {
#include <dav1d/dav1d.h>
#include <libavutil/channel_layout.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

const int* matrixFor(const AVFrame* f) {
    const bool sd = f->colorspace == AVCOL_SPC_SMPTE170M || f->colorspace == AVCOL_SPC_BT470BG ||
                    (f->colorspace == AVCOL_SPC_UNSPECIFIED && f->height < 720);
    return sws_getCoefficients(sd ? SWS_CS_ITU601 : SWS_CS_ITU709);
}

QImage frameToImage(SwsContext*& sws, const AVFrame* f, const QSize& area, int flags) {
    const double k = qMin(double(area.width()) / f->width, double(area.height()) / f->height);
    const int w = qMax(16, int(f->width * k) & ~1), h = qMax(16, int(f->height * k) & ~1);
    QImage img(w, h, QImage::Format_RGB32);
    sws = sws_getCachedContext(sws, f->width, f->height, AVPixelFormat(f->format), w, h, AV_PIX_FMT_BGRA, flags, nullptr,
                               nullptr, nullptr);
    if (!sws || img.isNull()) return {};
    const int* in = matrixFor(f);
    const bool full = f->color_range == AVCOL_RANGE_JPEG;
    sws_setColorspaceDetails(sws, in, full, sws_getCoefficients(SWS_CS_DEFAULT), 1, 0, 1 << 16, 1 << 16);
    uint8_t* dst[4] = {img.bits(), nullptr, nullptr, nullptr};
    int stride[4] = {int(img.bytesPerLine()), 0, 0, 0};
    sws_scale(sws, f->data, f->linesize, 0, f->height, dst, stride);
    return img;
}


namespace {

FramePtr wrap(AVFrame* f) {
    return FramePtr(f, [](AVFrame* p) { av_frame_free(&p); });
}

// kilka dekoderow pracuje naraz (dwa odtwarzacze i przygotowanie nastepnego klipu) - nie wiecej niz 4 watki na jeden
int decodeThreads() { return qBound(1, QThread::idealThreadCount() - 2, 4); }

// ---------------------------------------------------------------- libavcodec
class AvDecoder : public VideoDecoder {
public:
    explicit AvDecoder(const VideoTrack& t) : m_prores(t.codec == Codec::ProRes) {
        const AVCodecID id = t.codec == Codec::H264 ? AV_CODEC_ID_H264 : t.codec == Codec::H265 ? AV_CODEC_ID_HEVC : AV_CODEC_ID_PRORES;
        const AVCodec* codec = avcodec_find_decoder(id);
        if (!codec) return;
        m_ctx = avcodec_alloc_context3(codec);
        if (!m_ctx) return;
        m_ctx->width = t.width;
        m_ctx->height = t.height;
        m_ctx->pkt_timebase = {1, 1000000};
        m_ctx->thread_count = decodeThreads();
        m_ctx->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
        if (!t.extradata.isEmpty()) {
            m_ctx->extradata = static_cast<uint8_t*>(av_mallocz(size_t(t.extradata.size()) + AV_INPUT_BUFFER_PADDING_SIZE));
            std::memcpy(m_ctx->extradata, t.extradata.constData(), size_t(t.extradata.size()));
            m_ctx->extradata_size = int(t.extradata.size());
        }
        if (avcodec_open2(m_ctx, codec, nullptr) < 0) avcodec_free_context(&m_ctx);
        m_packet = av_packet_alloc();
    }
    ~AvDecoder() override {
        av_packet_free(&m_packet);
        avcodec_free_context(&m_ctx);
    }
    bool ok() const { return m_ctx && m_packet; }

    bool send(const QByteArray& data, qint64 pts) override {
        // ProRes w Matrosce bywa zapisany bez 8-bajtowego naglowka ramki
        const bool addHeader = m_prores && data.size() > 8 && std::memcmp(data.constData() + 4, "icpf", 4) != 0;
        const int size = int(data.size()) + (addHeader ? 8 : 0);
        if (av_new_packet(m_packet, size) < 0) return true;
        uint8_t* d = m_packet->data;
        if (addHeader) {
            const uint8_t h[8] = {uint8_t(size >> 24), uint8_t(size >> 16), uint8_t(size >> 8), uint8_t(size), 'i', 'c', 'p', 'f'};
            std::memcpy(d, h, 8);
            d += 8;
        }
        std::memcpy(d, data.constData(), size_t(data.size()));
        m_packet->pts = pts;
        m_packet->dts = AV_NOPTS_VALUE;
        const int r = avcodec_send_packet(m_ctx, m_packet);
        av_packet_unref(m_packet);
        return r != AVERROR(EAGAIN);        // blad danych: pomijamy probke
    }
    void drain() override { avcodec_send_packet(m_ctx, nullptr); }
    FramePtr receive() override {
        AVFrame* f = av_frame_alloc();
        if (!f) return {};
        if (avcodec_receive_frame(m_ctx, f) < 0) {
            av_frame_free(&f);
            return {};
        }
        return wrap(f);
    }
    void flush() override { avcodec_flush_buffers(m_ctx); }

private:
    AVCodecContext* m_ctx = nullptr;
    AVPacket* m_packet = nullptr;
    bool m_prores;
};

// ---------------------------------------------------------------- dav1d
class Av1Decoder : public VideoDecoder {
public:
    explicit Av1Decoder(const VideoTrack& t) : m_header(t.extradata.size() > 4 ? t.extradata.mid(4) : QByteArray()) { open(); }
    ~Av1Decoder() override {
        dav1d_data_unref(&m_pending);
        if (m_ctx) dav1d_close(&m_ctx);
    }
    bool ok() const { return m_ctx; }

    bool send(const QByteArray& data, qint64 pts) override {
        if (!pump()) return false;
        // naglowek sekwencji z av1C przed pierwsza probka - pozwala zaczac od dowolnej klatki kluczowej
        const QByteArray full = m_first ? m_header + data : data;
        uint8_t* d = dav1d_data_create(&m_pending, size_t(full.size()));
        if (!d) return true;
        std::memcpy(d, full.constData(), size_t(full.size()));
        m_pending.m.timestamp = pts;
        m_first = false;
        pump();
        return true;
    }
    void drain() override { m_draining = true; }
    FramePtr receive() override {
        if (!m_draining) pump();
        Dav1dPicture pic{};
        int r = dav1d_get_picture(m_ctx, &pic);
        if (r == DAV1D_ERR(EAGAIN) && m_draining) r = dav1d_get_picture(m_ctx, &pic);
        if (r < 0) return {};
        FramePtr out = convert(pic);
        dav1d_picture_unref(&pic);
        return out;
    }
    void flush() override {
        dav1d_data_unref(&m_pending);
        dav1d_flush(m_ctx);
        m_first = true;
        m_draining = false;
    }

private:
    void open() {
        Dav1dSettings s;
        dav1d_default_settings(&s);
        s.n_threads = decodeThreads();
        s.max_frame_delay = 4;
        s.logger = {nullptr, nullptr};
        if (dav1d_open(&m_ctx, &s) < 0) m_ctx = nullptr;
    }
    bool pump() {           // true = bufor wejsciowy wolny
        if (!m_pending.sz) return true;
        const int r = dav1d_send_data(m_ctx, &m_pending);
        if (r < 0 && r != DAV1D_ERR(EAGAIN)) dav1d_data_unref(&m_pending);
        return !m_pending.sz;
    }
    static FramePtr convert(const Dav1dPicture& p) {
        const bool wide = p.p.bpc > 8;
        AVPixelFormat fmt = AV_PIX_FMT_NONE;
        if (p.p.layout == DAV1D_PIXEL_LAYOUT_I420) fmt = p.p.bpc == 8 ? AV_PIX_FMT_YUV420P : p.p.bpc == 10 ? AV_PIX_FMT_YUV420P10LE : AV_PIX_FMT_YUV420P12LE;
        else if (p.p.layout == DAV1D_PIXEL_LAYOUT_I422) fmt = p.p.bpc == 8 ? AV_PIX_FMT_YUV422P : p.p.bpc == 10 ? AV_PIX_FMT_YUV422P10LE : AV_PIX_FMT_YUV422P12LE;
        else if (p.p.layout == DAV1D_PIXEL_LAYOUT_I444) fmt = p.p.bpc == 8 ? AV_PIX_FMT_YUV444P : p.p.bpc == 10 ? AV_PIX_FMT_YUV444P10LE : AV_PIX_FMT_YUV444P12LE;
        else fmt = p.p.bpc == 8 ? AV_PIX_FMT_GRAY8 : AV_PIX_FMT_GRAY10LE;
        AVFrame* f = av_frame_alloc();
        if (!f) return {};
        f->format = fmt;
        f->width = p.p.w;
        f->height = p.p.h;
        if (av_frame_get_buffer(f, 32) < 0) { av_frame_free(&f); return {}; }
        const int planes = p.p.layout == DAV1D_PIXEL_LAYOUT_I400 ? 1 : 3;
        for (int i = 0; i < planes; ++i) {
            const int w = i && p.p.layout != DAV1D_PIXEL_LAYOUT_I444 ? (p.p.w + 1) / 2 : p.p.w;
            const int h = i && p.p.layout == DAV1D_PIXEL_LAYOUT_I420 ? (p.p.h + 1) / 2 : p.p.h;
            av_image_copy_plane(f->data[i], f->linesize[i], static_cast<const uint8_t*>(p.data[i]), int(p.stride[i ? 1 : 0]),
                                w * (wide ? 2 : 1), h);
        }
        f->pts = p.m.timestamp;
        f->colorspace = p.seq_hdr && p.seq_hdr->mtrx == DAV1D_MC_BT601 ? AVCOL_SPC_SMPTE170M : AVCOL_SPC_UNSPECIFIED;
        f->color_range = p.seq_hdr && p.seq_hdr->color_range ? AVCOL_RANGE_JPEG : AVCOL_RANGE_MPEG;
        return wrap(f);
    }

    Dav1dContext* m_ctx = nullptr;
    Dav1dData m_pending{};
    QByteArray m_header;
    bool m_first = true;
    bool m_draining = false;
};

}  // namespace

std::unique_ptr<VideoDecoder> VideoDecoder::create(const VideoTrack& track) {
    if (track.codec == Codec::AV1) {
        auto d = std::make_unique<Av1Decoder>(track);
        if (d->ok()) return d;
    } else if (track.codec == Codec::H264 || track.codec == Codec::H265 || track.codec == Codec::ProRes) {
        auto d = std::make_unique<AvDecoder>(track);
        if (d->ok()) return d;
    }
    return nullptr;
}

// ---------------------------------------------------------------- FrameSource
FrameSource::FrameSource(MediaFilePtr file) : m_file(std::move(file)) {}

bool FrameSource::prepare() {
    if (m_generation != m_file->generation()) {
        // plik przepisany (finalizacja MP4): numery probek sie zmienily
        m_generation = m_file->generation();
        m_next = -1;
        m_draining = false;
        m_reader.close();
    }
    if (!m_reader.isOpen() && !m_reader.open(m_file->path())) return false;
    if (!m_dec) {
        const MediaFile::State s = m_file->state();
        m_dec = VideoDecoder::create(s.video);
        // limit pamieci na klatki podreczne: ok. 220 MB, co najmniej 8 klatek
        const qint64 bytes = qMax<qint64>(1, qint64(qMax(s.video.width, 640)) * qMax(s.video.height, 360) * 2);
        m_cacheLimit = size_t(qBound(qint64(8), qint64(220) * 1024 * 1024 / bytes, qint64(64)));
        m_next = -1;
    }
    return m_dec != nullptr;
}

void FrameSource::remember(const FramePtr& f) {
    if (cached(f->pts)) return;
    m_cache.push_back(f);
    while (m_cache.size() > m_cacheLimit) m_cache.pop_front();
}

FramePtr FrameSource::cached(qint64 pts) const {
    for (auto it = m_cache.rbegin(); it != m_cache.rend(); ++it)
        if ((*it)->pts == pts) return *it;
    return {};
}

FramePtr FrameSource::frame(qint64 n) {
    const qint64 d = m_file->decodeIndex(n);
    Sample target;
    if (d < 0 || !m_file->videoSample(d, target)) return {};
    if (m_generation != m_file->generation()) m_cache.clear();
    if (FramePtr f = cached(target.pts)) return f;
    if (!prepare()) return {};

    const qint64 key = m_file->keyBefore(d);
    // dalej od biezacego miejsca, jesli cel jest przed nami i nie ma po drodze blizszej klatki kluczowej
    const bool ahead = m_next >= 0 && (!m_haveOut || m_lastOut < target.pts) && key <= m_next;
    auto restart = [this, key] {
        m_dec->flush();
        m_next = key;
        m_haveOut = false;
        m_draining = false;
    };
    bool restarted = !ahead;
    if (!ahead) restart();
    int guard = 0;
    while (guard++ < 4000) {
        while (FramePtr f = m_dec->receive()) {
            m_lastOut = f->pts;
            m_haveOut = true;
            remember(f);
            if (f->pts >= target.pts) return f;
        }
        if (m_draining) {
            if (restarted) break;
            restarted = true;       // oprozniony przy poprzednim wywolaniu, a plik urosl - zaczynamy od klatki kluczowej
            restart();
            continue;
        }
        Sample s;
        if (!m_file->videoSample(m_next, s)) {
            m_dec->drain();             // koniec dostepnych danych - klatki z wnetrza dekodera
            m_draining = true;
            continue;
        }
        if (!m_file->readSample(m_reader, s, true, m_packet)) {
            ++m_errors;
            break;
        }
        if (m_dec->send(m_packet, s.pts)) ++m_next;
    }
    // po oproznieniu dekodera trzeba zaczac od klatki kluczowej
    FramePtr last = cached(target.pts);
    if (!last) ++m_errors;
    m_next = -1;
    m_draining = false;
    m_dec->flush();
    return last;
}

// ---------------------------------------------------------------- AudioSource
AudioSource::AudioSource(MediaFilePtr file) : m_file(std::move(file)) {}
AudioSource::~AudioSource() { close(); }

void AudioSource::close() {
    avcodec_free_context(&m_ctx);
    swr_free(&m_swr);
    m_swrFormat = -1;
    m_decoded = -2;
}

bool AudioSource::open() {
    if (m_ctx) return true;
    if (m_failed) return false;
    const MediaFile::State s = m_file->state();
    if (s.audio.codec != Codec::AAC) return false;
    const AVCodec* codec = avcodec_find_decoder(AV_CODEC_ID_AAC);
    if (!codec) { m_failed = true; return false; }
    m_ctx = avcodec_alloc_context3(codec);
    if (!s.audio.extradata.isEmpty()) {
        m_ctx->extradata = static_cast<uint8_t*>(av_mallocz(size_t(s.audio.extradata.size()) + AV_INPUT_BUFFER_PADDING_SIZE));
        std::memcpy(m_ctx->extradata, s.audio.extradata.constData(), size_t(s.audio.extradata.size()));
        m_ctx->extradata_size = int(s.audio.extradata.size());
        m_ctx->sample_rate = s.audio.rate;
    }
    if (avcodec_open2(m_ctx, codec, nullptr) < 0) {
        avcodec_free_context(&m_ctx);
        m_failed = true;
        return false;
    }
    return true;
}

bool AudioSource::decode(qint64 index, std::vector<float>& pcm) {
    Sample s;
    QByteArray data;
    if (!m_file->audioSample(index, s)) return false;
    if (!m_reader.isOpen() && !m_reader.open(m_file->path())) return false;
    if (!m_file->readSample(m_reader, s, false, data)) return false;
    pcm.clear();
    qsizetype at = 0;
    while (at < data.size()) {
        qsizetype len = data.size() - at;
        const uchar* p = reinterpret_cast<const uchar*>(data.constData()) + at;
        if (len > 7 && p[0] == 0xff && (p[1] & 0xf6) == 0xf0) {        // MPEG-TS: kilka ramek ADTS w jednym PES
            const qsizetype adts = (qsizetype(p[3] & 3) << 11) | (qsizetype(p[4]) << 3) | (p[5] >> 5);
            if (adts > 7 && adts <= len) len = adts;
        }
        AVPacket* pkt = av_packet_alloc();
        if (!pkt || av_new_packet(pkt, int(len)) < 0) { av_packet_free(&pkt); return false; }
        std::memcpy(pkt->data, p, size_t(len));
        at += len;
        const int sent = avcodec_send_packet(m_ctx, pkt);
        av_packet_free(&pkt);
        if (sent < 0) continue;
        AVFrame* f = av_frame_alloc();
        while (avcodec_receive_frame(m_ctx, f) >= 0) {
            if (!m_swr || m_swrRate != f->sample_rate || m_swrChannels != f->ch_layout.nb_channels || m_swrFormat != f->format) {
                swr_free(&m_swr);
                AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
                if (swr_alloc_set_opts2(&m_swr, &stereo, AV_SAMPLE_FMT_FLT, kRate, &f->ch_layout, AVSampleFormat(f->format),
                                        f->sample_rate, 0, nullptr) < 0 || swr_init(m_swr) < 0) {
                    swr_free(&m_swr);
                    av_frame_free(&f);
                    return false;
                }
                m_swrRate = f->sample_rate;
                m_swrChannels = f->ch_layout.nb_channels;
                m_swrFormat = f->format;
            }
            const int room = swr_get_out_samples(m_swr, f->nb_samples);
            const size_t old = pcm.size();
            pcm.resize(old + size_t(qMax(0, room)) * 2);
            uint8_t* out = reinterpret_cast<uint8_t*>(pcm.data() + old);
            const int got = swr_convert(m_swr, &out, room, const_cast<const uint8_t**>(f->extended_data), f->nb_samples);
            pcm.resize(old + size_t(qMax(0, got)) * 2);
        }
        av_frame_free(&f);
    }
    return true;
}

const AudioSource::Chunk* AudioSource::chunk(qint64 index) {
    if (m_generation != m_file->generation()) {
        m_generation = m_file->generation();
        m_cache.clear();
        m_reader.close();
        close();
    }
    for (const Chunk& c : m_cache)
        if (c.index == index) return &c;
    if (!open()) return nullptr;
    Sample s;
    if (!m_file->audioSample(index, s)) return nullptr;
    Chunk c;
    c.index = index;
    c.pts = s.pts - m_file->originUs();
    if (index != m_decoded + 1) {          // skok: rozbieg dekodera na poprzedniej ramce
        avcodec_flush_buffers(m_ctx);
        std::vector<float> prime;
        if (index > 0) decode(index - 1, prime);
    }
    if (!decode(index, c.pcm)) return nullptr;
    m_decoded = index;
    m_cache.push_back(std::move(c));
    while (m_cache.size() > 64) m_cache.pop_front();
    return &m_cache.back();
}

void AudioSource::render(double startUs, double speed, float* out, int frames) {
    std::memset(out, 0, size_t(frames) * 2 * sizeof(float));
    const Chunk* c = nullptr;
    for (int i = 0; i < frames; ++i) {
        const double t = startUs + double(i) * speed * 1e6 / kRate;
        if (t < -50000) continue;
        double offset = c ? (t - double(c->pts)) * kRate / 1e6 : -1;
        if (!c || offset < 0 || offset >= double(c->pcm.size() / 2)) {
            const qint64 idx = m_file->audioIndexAt(qint64(t) + 1);
            c = idx >= 0 ? chunk(idx) : nullptr;
            if (!c) continue;
            offset = (t - double(c->pts)) * kRate / 1e6;
        }
        const qint64 n = qint64(c->pcm.size() / 2);
        if (n == 0 || offset < -1 || offset >= double(n)) continue;
        const qint64 a = qBound<qint64>(0, qint64(offset), n - 1), b = qMin(a + 1, n - 1);
        const float k = float(qBound(0.0, offset - double(a), 1.0));
        out[i * 2] = c->pcm[size_t(a) * 2] * (1 - k) + c->pcm[size_t(b) * 2] * k;
        out[i * 2 + 1] = c->pcm[size_t(a) * 2 + 1] * (1 - k) + c->pcm[size_t(b) * 2 + 1] * k;
    }
}
