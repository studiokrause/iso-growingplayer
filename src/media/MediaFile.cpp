#include "MediaFile.h"

#include <QDateTime>
#include <algorithm>
#include <chrono>

MediaFile::MediaFile(QString path) : m_path(std::move(path)) {}

qint64 MediaFile::nowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool MediaFile::poll(qint64 budget) {
    FileReader f;       // uchwyt tylko na czas przejscia - nic nie blokuje programu nagrywajacego
    if (!f.open(m_path)) {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_missing = true;
        return false;
    }
    const qint64 size = f.size();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_missing = false;
        if (size != m_size) {
            if (m_size < 0) {
                // pierwsze spojrzenie: wiek ostatniego zapisu mowi, czy plik wlasnie rosnie
                const qint64 age = qMax<qint64>(0, QDateTime::currentMSecsSinceEpoch() - f.modifiedMs());
                m_changedAt = nowMs() - age;
            } else {
                m_changedAt = nowMs();
                m_flushed = false;
            }
            m_size = size;
        }
    }
    if (!m_demux) {
        auto d = Demuxer::create(f, m_path);
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!d) {
            m_unsupported = size > 4096;
            m_caughtUp = true;
            return false;
        }
        m_unsupported = false;
        m_demux = std::move(d);
    }
    ScanBatch batch;
    m_demux->scan(f, budget, batch);
    if (m_finished && !batch.more && !m_flushed) {
        m_demux->flush(f, batch);
        m_flushed = true;
    }
    const bool more = batch.more;
    std::lock_guard<std::mutex> lock(m_mutex);
    apply(batch);
    m_vt = m_demux->video();
    m_at = m_demux->audio();
    m_declared = m_demux->declaredDurationUs();
    m_indexed = m_demux->position();
    m_caughtUp = !more;
    return more;
}

void MediaFile::apply(ScanBatch& batch) {
    if (batch.reset) {
        m_video.clear();
        m_audio.clear();
        m_order.clear();
        m_haveOrigin = false;
        ++m_generation;
    }
    if (!batch.video.empty()) {
        const size_t first = m_video.size();
        m_video.insert(m_video.end(), batch.video.begin(), batch.video.end());
        m_order.reserve(m_video.size());
        for (size_t d = first; d < m_video.size(); ++d) {
            // kolejnosc wyswietlania rozni sie od dekodowania tylko przy klatkach B - wstawianie od konca
            auto at = m_order.end();
            while (at != m_order.begin() && m_video[*(at - 1)].pts > m_video[d].pts) --at;
            m_order.insert(at, quint32(d));
        }
        if (!m_haveOrigin) {
            m_origin = m_video[m_order.front()].pts;
            m_haveOrigin = true;
        }
        // typowy odstep klatek: mediana z ostatnich kilkudziesieciu (pierwsze klatki bywaja nietypowe)
        const size_t n = m_order.size();
        if (n >= 3) {
            std::vector<qint64> delta;
            for (size_t i = n > 60 ? n - 60 : 1; i < n; ++i) {
                const qint64 v = m_video[m_order[i]].pts - m_video[m_order[i - 1]].pts;
                if (v > 1000 && v < 1000000) delta.push_back(v);
            }
            if (!delta.empty()) {
                std::nth_element(delta.begin(), delta.begin() + delta.size() / 2, delta.end());
                const qint64 median = delta[delta.size() / 2];
                // srednia z odstepow bliskich medianie: znaczniki Matroski maja dokladnosc 1 ms (29,97 -> 33 i 34 ms)
                qint64 sum = 0, count = 0;
                for (qint64 v : delta)
                    if (v * 4 > median * 3 && v * 4 < median * 5) { sum += v; ++count; }
                m_frameUs = count ? (sum + count / 2) / count : median;
            }
        } else if (m_video.back().duration) {
            m_frameUs = m_video.back().duration;
        }
    }
    m_audio.insert(m_audio.end(), batch.audio.begin(), batch.audio.end());
}

qint64 MediaFile::durationLocked() const {
    if (m_order.empty()) return 0;
    const Sample& last = m_video[m_order.back()];
    return last.pts - m_origin + (last.duration && last.duration < 1000000 ? qint64(last.duration) : m_frameUs);
}

MediaFile::State MediaFile::state() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    State s;
    s.video = m_vt;
    s.audio = m_at;
    s.frames = qint64(m_order.size());
    s.durationUs = durationLocked();
    s.declaredUs = m_declared;
    if (m_frameUs > 0 && m_order.size() > 1) s.fps = 1e6 / double(m_frameUs);
    s.size = qMax<qint64>(0, m_size);
    s.indexedBytes = m_indexed;
    s.changedAtMs = m_changedAt;
    s.caughtUp = m_caughtUp;
    s.missing = m_missing;
    s.unsupported = m_unsupported;
    return s;
}

qint64 MediaFile::durationUs() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return durationLocked();
}

qint64 MediaFile::frames() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return qint64(m_order.size());
}

qint64 MediaFile::originUs() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_origin;
}

qint64 MediaFile::frameAt(qint64 timeUs) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_order.empty()) return -1;
    const qint64 t = timeUs + m_origin;
    const auto it = std::upper_bound(m_order.begin(), m_order.end(), t, [this](qint64 v, quint32 d) { return v < m_video[d].pts; });
    return it == m_order.begin() ? 0 : qint64(it - m_order.begin()) - 1;
}

qint64 MediaFile::frameTimeUs(qint64 n) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (n < 0 || n >= qint64(m_order.size())) return 0;
    return m_video[m_order[size_t(n)]].pts - m_origin;
}

qint64 MediaFile::decodeIndex(qint64 n) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (n < 0 || n >= qint64(m_order.size())) return -1;
    return qint64(m_order[size_t(n)]);
}

qint64 MediaFile::keyBefore(qint64 d) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    d = qMin(d, qint64(m_video.size()) - 1);
    while (d > 0 && !m_video[size_t(d)].key) --d;
    return qMax<qint64>(0, d);
}

bool MediaFile::videoSample(qint64 d, Sample& s) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (d < 0 || d >= qint64(m_video.size())) return false;
    s = m_video[size_t(d)];
    return true;
}

qint64 MediaFile::audioIndexAt(qint64 timeUs) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_audio.empty()) return -1;
    const qint64 t = timeUs + m_origin;
    const auto it = std::upper_bound(m_audio.begin(), m_audio.end(), t, [](qint64 v, const Sample& s) { return v < s.pts; });
    return it == m_audio.begin() ? -1 : qint64(it - m_audio.begin()) - 1;
}

bool MediaFile::audioSample(qint64 i, Sample& s) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (i < 0 || i >= qint64(m_audio.size())) return false;
    s = m_audio[size_t(i)];
    return true;
}

bool MediaFile::readSample(const FileReader& f, const Sample& s, bool video, QByteArray& out) const {
    // czytnik kontenera powstaje przed pierwsza probka i nie jest juz wymieniany
    return m_demux && m_demux->readSample(f, s, video, out);
}
