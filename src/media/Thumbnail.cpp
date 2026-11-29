#include "Thumbnail.h"

#include <QFileInfo>

#include "Decoder.h"

extern "C" {
#include <libswscale/swscale.h>
}

namespace {
// Powyzej tego rozmiaru plik MKV / TS bez indeksu czytamy od srodka (caly przebieg trwalby za dlugo).
constexpr qint64 kFullIndexLimit = 96 * 1024 * 1024;

QImage scaled(const FramePtr& f, const QSize& max) {
    if (!f) return {};
    SwsContext* sws = nullptr;
    const QImage img = frameToImage(sws, f.get(), max, SWS_AREA);
    sws_freeContext(sws);
    return img;
}

QImage fromIndex(const QString& path, const QSize& max, const std::atomic<bool>& cancel) {
    auto file = std::make_shared<MediaFile>(path);
    while (!cancel && file->poll(32 * 1024 * 1024)) {}
    const qint64 duration = file->durationUs();
    if (cancel || duration <= 0) return {};
    FrameSource source(file);
    return scaled(source.frame(file->frameAt(duration / 2)), max);
}

QImage fromMiddle(const FileReader& reader, Demuxer& demux, const QSize& max, const std::atomic<bool>& cancel) {
    if (!demux.seekNear(reader, reader.size() / 2)) return {};
    std::unique_ptr<VideoDecoder> decoder;
    QByteArray data;
    bool started = false;
    int sent = 0;
    for (int pass = 0; pass < 16 && !cancel; ++pass) {
        ScanBatch batch;
        demux.scan(reader, 2 * 1024 * 1024, batch);
        for (const Sample& s : batch.video) {
            if (!started && !s.key) continue;
            if (!decoder) decoder = VideoDecoder::create(demux.video());
            if (!decoder || !demux.readSample(reader, s, true, data)) return {};
            started = true;
            for (int tries = 0; tries < 8; ++tries) {
                const bool taken = decoder->send(data, s.pts);
                if (const FramePtr f = decoder->receive()) return scaled(f, max);
                if (taken) break;
            }
            if (++sent > 120) break;
        }
        if (!batch.more || sent > 120) break;
    }
    if (!decoder) return {};
    decoder->drain();
    return scaled(decoder->receive(), max);
}
}  // namespace

QImage Thumbnail::grab(const QString& path, const QSize& max, const std::atomic<bool>& cancel) {
    FileReader reader;
    if (!reader.open(path)) return {};
    const qint64 size = reader.size();
    const QString ext = QFileInfo(path).suffix().toLower();
    if (size > kFullIndexLimit && (ext == QLatin1String("mkv") || ext == QLatin1String("ts"))) {
        auto demux = Demuxer::create(reader, path);
        if (demux) {
            const QImage img = fromMiddle(reader, *demux, max, cancel);
            if (!img.isNull() || cancel) return img;
        }
    }
    return fromIndex(path, max, cancel);
}
