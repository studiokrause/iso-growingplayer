#include "Verify.h"

#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QThread>
#include <cmath>
#include <cstdio>

#include "media/Decoder.h"

extern "C" {
#include <libavutil/imgutils.h>
#include <libavutil/pixdesc.h>
}

namespace {
QByteArray frameMd5(const AVFrame* f) {
    const int n = av_image_get_buffer_size(AVPixelFormat(f->format), f->width, f->height, 1);
    if (n <= 0) return {};
    QByteArray buf(n, Qt::Uninitialized);
    av_image_copy_to_buffer(reinterpret_cast<uint8_t*>(buf.data()), n, f->data, f->linesize, AVPixelFormat(f->format), f->width, f->height, 1);
    return QCryptographicHash::hash(buf, QCryptographicHash::Md5).toHex();
}
void indexAll(MediaFile& file) {
    file.setLive(false, false);
    while (file.poll(64 * 1024 * 1024)) {}
}
}  // namespace

int Verify::verify(const QString& path, int randomChecks) {
    auto file = std::make_shared<MediaFile>(path);
    QElapsedTimer t;
    t.start();
    indexAll(*file);
    const MediaFile::State s = file->state();
    const qint64 indexMs = t.elapsed();
    std::printf("index frames=%lld duration=%.3f fps=%.3f size=%dx%d codec=%d audio=%d ms=%lld\n", s.frames, s.durationUs / 1e6, s.fps,
                s.video.width, s.video.height, int(s.video.codec), int(s.audio.codec), indexMs);
    int errors = s.frames ? 0 : 1;
    std::vector<QByteArray> sums;
    FrameSource seq(file);
    t.restart();
    for (qint64 n = 0; n < s.frames; ++n) {
        const FramePtr f = seq.frame(n);
        if (!f || f->pts - file->originUs() != file->frameTimeUs(n)) {
            std::printf("error frame %lld\n", n);
            ++errors;
            sums.push_back({});
            continue;
        }
        sums.push_back(frameMd5(f.get()));
        std::printf("%lld %lld %s %s\n", n, file->frameTimeUs(n), sums.back().constData(), av_get_pix_fmt_name(AVPixelFormat(f->format)));
    }
    const double decodeSeconds = t.elapsed() / 1000.0;
    std::printf("decoded in %.2f s (%.0f fps)\n", decodeSeconds, decodeSeconds > 0 ? double(s.frames) / decodeSeconds : 0);

    // dostep swobodny: skoki, krok wstecz i krok w przod
    FrameSource rnd(file);
    QRandomGenerator gen(1234);
    double worst = 0;
    int checked = 0;
    auto check = [&](qint64 n) {
        if (n < 0 || n >= s.frames) return;
        QElapsedTimer one;
        one.start();
        const FramePtr f = rnd.frame(n);
        worst = qMax(worst, double(one.nsecsElapsed()) / 1e6);
        ++checked;
        if (!f || frameMd5(f.get()) != sums[size_t(n)]) {
            std::printf("error random frame %lld\n", n);
            ++errors;
        }
    };
    for (int i = 0; i < randomChecks && s.frames; ++i) {
        const qint64 n = gen.bounded(int(s.frames));
        check(n);
        check(n - 1);
        check(n - 2);
        check(n);
        check(n + 1);
    }
    check(s.frames - 1);
    std::printf("random checks=%d worst=%.0f ms\n", checked, worst);

    // dzwiek: caly material przy predkosci 1, liczymy glosnosc i dziury
    if (s.audio.codec == Codec::AAC) {
        AudioSource a(file);
        std::vector<float> buf(4800 * 2);
        double energy = 0;
        qint64 total = 0, silent = 0;
        for (double us = 100000; us + 100000 < double(s.durationUs); us += 100000) {
            a.render(us, 1.0, buf.data(), 4800);
            double e = 0;
            for (float v : buf) e += double(v) * v;
            if (e < 1e-6) ++silent;
            energy += e;
            total += 4800 * 2;
        }
        std::printf("audio rms=%.4f silentBlocks=%lld\n", total ? std::sqrt(energy / double(total)) : 0.0, silent);
    }
    std::printf("errors=%d\n", errors);
    std::fflush(stdout);
    return errors;
}

int Verify::follow(const QString& path, int seconds, int intervalMs, double bufferSeconds) {
    auto file = std::make_shared<MediaFile>(path);
    FrameSource source(file), seeking(file);        // drugi: skoki po calym dostepnym materiale
    QRandomGenerator gen(77);
    QElapsedTimer t;
    t.start();
    int errors = 0, decoded = 0;
    qint64 last = 0;
    std::vector<Sample> grown;          // indeks z czasu nagrywania - musi byc poczatkiem indeksu gotowego pliku
    while (t.elapsed() < seconds * 1000LL) {
        while (file->poll()) {}
        const MediaFile::State s = file->state();
        if (file->generation() == 1) {
            Sample g;
            while (file->videoSample(qint64(grown.size()), g)) grown.push_back(g);
        }
        QString info;
        if (s.durationUs < last) {
            ++errors;
            info = QStringLiteral(" SHORTER");
        }
        last = s.durationUs;
        const qint64 target = s.durationUs - qint64(bufferSeconds * 1e6);
        if (target > 0) {
            const qint64 n = file->frameAt(target);
            QElapsedTimer one;
            one.start();
            const FramePtr f = source.frame(n);
            if (f) {
                ++decoded;
                const qint64 ms = one.elapsed();
                Sample sm;
                file->videoSample(file->decodeIndex(n), sm);
                info += QStringLiteral(" frame=%1 decode=%2ms md5=%3 at=%4 bytes=%5 gen=%6").arg(n).arg(ms).arg(QString::fromLatin1(frameMd5(f.get())))
                            .arg(sm.offset).arg(sm.size).arg(file->generation());
            } else {
                ++errors;
                info += QStringLiteral(" NOFRAME %1").arg(n);
            }
        }
        if (s.frames > 20) {
            const qint64 r = gen.bounded(int(s.frames - 10));
            for (qint64 n : {r, r - 2, r + 3}) {
                if (n < 0) continue;
                const FramePtr f = seeking.frame(n);
                if (f) std::printf("rnd frame=%lld md5=%s\n", n, frameMd5(f.get()).constData());
                else { std::printf("error random %lld\n", n); ++errors; }
            }
        }
        std::printf("t=%.2f duration=%.3f frames=%lld size=%lld idle=%lld%s\n", t.elapsed() / 1000.0, s.durationUs / 1e6, s.frames, s.size,
                    MediaFile::nowMs() - s.changedAtMs, qPrintable(info));
        std::fflush(stdout);
        QThread::msleep(intervalMs);
    }
    // plik moze byc juz zamkniety: domykamy indeks i porownujemy z indeksem zbudowanym od zera
    indexAll(*file);
    auto fresh = std::make_shared<MediaFile>(path);
    indexAll(*fresh);
    const MediaFile::State a = file->state(), b = fresh->state();
    if (a.frames != b.frames || a.durationUs != b.durationUs) ++errors;
    qint64 mismatch = -1;
    for (size_t i = 0; i < grown.size() && mismatch < 0; ++i) {
        Sample g;
        if (!fresh->videoSample(qint64(i), g) || g.offset != grown[i].offset || g.size != grown[i].size) {
            mismatch = qint64(i);
            std::printf("error index sample %lld: growing at=%lld size=%u pts=%lld, final at=%lld size=%u pts=%lld\n", mismatch,
                        grown[i].offset, grown[i].size, grown[i].pts, g.offset, g.size, g.pts);
            ++errors;
        }
    }
    std::printf("prefix samples=%zu mismatch=%lld\n", grown.size(), mismatch);
    std::printf("final followed=%lld fresh=%lld duration=%.3f generation=%llu\n", a.frames, b.frames, b.durationUs / 1e6, file->generation());
    std::printf("decoded=%d errors=%d\n", decoded, errors);
    std::fflush(stdout);
    return errors + (decoded ? 0 : 1);
}
