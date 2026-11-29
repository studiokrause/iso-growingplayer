#include <cstring>

#include "Demux.h"

// MPEG-TS z mpegtsmux: H.264 / H.265 w postaci Annex B, AAC z naglowkami ADTS. Probka = jeden pakiet PES; zapamietywany
// jest odcinek pliku od pierwszego do ostatniego pakietu transportowego tego PES, a dane sklada readSample.

namespace {
constexpr int kPacket = 188;

struct Packet {
    int pid = -1;
    bool start = false;
    bool random = false;
    const uchar* payload = nullptr;
    int length = 0;
};

bool parsePacket(const uchar* p, Packet& out) {
    if (p[0] != 0x47) return false;
    out.pid = (p[1] & 0x1f) << 8 | p[2];
    out.start = p[1] & 0x40;
    const int afc = (p[3] >> 4) & 3;
    int off = 4;
    out.random = false;
    if (afc & 2) {
        const int len = p[4];
        if (len > 0) out.random = p[5] & 0x40;
        off = 5 + len;
    }
    out.length = (afc & 1) && off < kPacket ? kPacket - off : 0;
    out.payload = out.length ? p + off : nullptr;
    return true;
}

// Naglowek PES: dlugosc naglowka, znacznik czasu (jednostki 90 kHz, -1 gdy brak), dlugosc danych (-1 = nieokreslona).
bool parsePes(const uchar* p, int n, int& head, qint64& pts, int& dataLength) {
    if (n < 9 || p[0] != 0 || p[1] != 0 || p[2] != 1) return false;
    const int declared = p[4] << 8 | p[5];
    head = 9 + p[8];
    if (head > n) return false;
    pts = -1;
    if ((p[7] & 0x80) && n >= 14)
        pts = qint64((p[9] >> 1) & 7) << 30 | qint64(p[10]) << 22 | qint64(p[11] >> 1) << 15 | qint64(p[12]) << 7 | qint64(p[13] >> 1);
    dataLength = declared ? declared + 6 - head : -1;
    return true;
}

// Czy poczatek danych obrazu zawiera klatke kluczowa (IDR / IRAP)?
bool startsKeyframe(const uchar* p, int n, Codec codec) {
    for (int i = 0; i + 3 < n; ++i) {
        if (p[i] != 0 || p[i + 1] != 0 || p[i + 2] != 1) continue;
        const uchar h = p[i + 3];
        if (codec == Codec::H264) {
            const int t = h & 0x1f;
            if (t == 5 || t == 7) return true;
            if (t == 1) return false;
        } else {
            const int t = (h >> 1) & 0x3f;
            if ((t >= 16 && t <= 23) || t == 32 || t == 33) return true;
            if (t <= 9) return false;
        }
    }
    return false;
}

struct Stream {
    int pid = -1;
    bool open = false;
    Sample sample;
    int expected = -1, collected = 0;
    qint64 last = -1;            // ostatni znacznik 90 kHz (po rozwinieciu licznika 33-bitowego)
};

class TsDemux : public Demuxer {
public:
    void scan(const FileReader& f, qint64 budget, ScanBatch& out) override;
    void flush(const FileReader& f, ScanBatch& out) override;
    bool readSample(const FileReader& f, const Sample& s, bool video, QByteArray& out) const override;
    qint64 position() const override { return m_pos; }
    bool seekNear(const FileReader& f, qint64 offset) override;

private:
    void packet(const Packet& p, qint64 at, ScanBatch& out);
    void parsePat(const Packet& p);
    void parsePmt(const Packet& p);
    void emitSample(Stream& s, bool video, ScanBatch& out);

    qint64 m_pos = 0;
    int m_pmtPid = -1;
    Stream m_v, m_a;
};

void TsDemux::parsePat(const Packet& p) {
    if (!p.start || p.length < 1) return;
    const uchar* s = p.payload + 1 + p.payload[0];
    const uchar* end = p.payload + p.length;
    if (s + 8 > end || s[0] != 0x00) return;
    const int len = (s[1] & 0x0f) << 8 | s[2];
    for (const uchar* e = s + 8; e + 4 <= end && e + 4 <= s + 3 + len - 4; e += 4)
        if (e[0] || e[1]) { m_pmtPid = (e[2] & 0x1f) << 8 | e[3]; return; }
}

void TsDemux::parsePmt(const Packet& p) {
    if (!p.start || p.length < 1) return;
    const uchar* s = p.payload + 1 + p.payload[0];
    const uchar* end = p.payload + p.length;
    if (s + 12 > end || s[0] != 0x02) return;
    const int len = (s[1] & 0x0f) << 8 | s[2];
    const int info = (s[10] & 0x0f) << 8 | s[11];
    for (const uchar* e = s + 12 + info; e + 5 <= end && e + 5 <= s + 3 + len - 4; e += 5 + ((e[3] & 0x0f) << 8 | e[4])) {
        const int type = e[0], pid = (e[1] & 0x1f) << 8 | e[2];
        if ((type == 0x1b || type == 0x24) && m_v.pid < 0) {
            m_v.pid = pid;
            m_video.codec = type == 0x1b ? Codec::H264 : Codec::H265;
        } else if (type == 0x0f && m_a.pid < 0) {
            m_a.pid = pid;
            m_audio.codec = Codec::AAC;
        }
    }
}

void TsDemux::emitSample(Stream& s, bool video, ScanBatch& out) {
    if (s.open && s.sample.pts >= 0) (video ? out.video : out.audio).push_back(s.sample);
    s.open = false;
}

void TsDemux::packet(const Packet& p, qint64 at, ScanBatch& out) {
    if (p.pid == 0) { parsePat(p); return; }
    if (p.pid == m_pmtPid) { parsePmt(p); return; }
    const bool video = p.pid == m_v.pid;
    if (!video && p.pid != m_a.pid) return;
    Stream& s = video ? m_v : m_a;
    if (!p.length) return;
    int head = 0, data = 0;
    if (p.start) {
        if (video) emitSample(s, true, out);
        s.open = false;
        qint64 pts = -1;
        int length = -1;
        if (!parsePes(p.payload, p.length, head, pts, length)) return;
        if (pts >= 0 && s.last >= 0) {          // licznik 33-bitowy przewija sie co ok. 26,5 h
            constexpr qint64 wrap = 1LL << 33;
            while (pts < s.last - wrap / 2) pts += wrap;
        }
        if (pts >= 0) s.last = pts;
        s.open = true;
        s.sample = Sample{};
        s.sample.offset = at;
        s.sample.pts = pts < 0 ? -1 : pts * 100 / 9;
        s.sample.key = !video || p.random || startsKeyframe(p.payload + head, p.length - head, m_video.codec);
        s.expected = length;
        s.collected = 0;
        data = p.length - head;
    } else {
        if (!s.open) return;
        data = p.length;
    }
    s.sample.size = quint32(at + kPacket - s.sample.offset);
    s.collected += data;
    if (!video && s.expected >= 0 && s.collected >= s.expected) emitSample(s, false, out);
}

void TsDemux::scan(const FileReader& f, qint64 budget, ScanBatch& out) {
    const qint64 size = f.size();
    if (m_pos > size) {
        *this = TsDemux();
        out.reset = true;
    }
    QByteArray buf;
    const qint64 start = m_pos;
    while (size - m_pos >= kPacket) {
        if (m_pos - start > budget) { out.more = true; break; }
        const qint64 len = qMin<qint64>(size - m_pos, 1024 * kPacket) / kPacket * kPacket;
        buf.resize(qsizetype(len));
        if (!f.readExact(m_pos, buf.data(), len)) break;
        const uchar* d = reinterpret_cast<const uchar*>(buf.constData());
        qint64 i = 0;
        while (i + kPacket <= len) {
            Packet p;
            if (!parsePacket(d + i, p)) break;
            packet(p, m_pos + i, out);
            i += kPacket;
        }
        if (i == 0) {
            // zgubiona synchronizacja: przesuwamy sie do nastepnego bajtu 0x47
            qint64 j = 1;
            while (j < len && d[j] != 0x47) ++j;
            m_pos += j;
            continue;
        }
        m_pos += i;
    }
}

bool TsDemux::seekNear(const FileReader& f, qint64 offset) {
    for (int i = 0; i < 64 && m_v.pid < 0; ++i) {           // tablice PAT / PMT z poczatku
        ScanBatch skip;
        scan(f, 64 * 1024, skip);
        if (!skip.more) break;
    }
    if (m_v.pid < 0) return false;
    uchar probe[3 * kPacket];
    for (qint64 at = qMax<qint64>(0, offset); at < offset + 64 * kPacket; ++at) {
        if (!f.readExact(at, probe, sizeof(probe))) return false;
        if (probe[0] == 0x47 && probe[kPacket] == 0x47 && probe[2 * kPacket] == 0x47) {
            m_pos = at;
            m_v.open = m_a.open = false;
            m_v.last = m_a.last = -1;
            return true;
        }
    }
    return false;
}

void TsDemux::flush(const FileReader&, ScanBatch& out) {
    emitSample(m_v, true, out);
}

bool TsDemux::readSample(const FileReader& f, const Sample& s, bool video, QByteArray& out) const {
    if (s.size < kPacket || s.size > 64u * 1024 * 1024) return false;
    QByteArray span;
    span.resize(qsizetype(s.size));
    if (!f.readExact(s.offset, span.data(), s.size)) return false;
    const int pid = video ? m_v.pid : m_a.pid;
    out.clear();
    out.reserve(span.size());
    int expected = -1;
    bool first = true;
    for (qint64 i = 0; i + kPacket <= span.size(); i += kPacket) {
        Packet p;
        if (!parsePacket(reinterpret_cast<const uchar*>(span.constData()) + i, p) || p.pid != pid || !p.length) continue;
        int skip = 0;
        if (first) {
            qint64 pts = 0;
            if (!parsePes(p.payload, p.length, skip, pts, expected)) return false;
            first = false;
        } else if (p.start) {
            break;
        }
        out.append(reinterpret_cast<const char*>(p.payload) + skip, p.length - skip);
    }
    if (expected >= 0 && out.size() > expected) out.truncate(expected);
    return !out.isEmpty();
}

// Pierwszy / ostatni znacznik czasu strumienia obrazu w buforze.
qint64 videoPts(const QByteArray& buf, bool last) {
    const uchar* d = reinterpret_cast<const uchar*>(buf.constData());
    qint64 i = 0, found = -1;
    while (i + 2 * kPacket <= buf.size() && !(d[i] == 0x47 && d[i + kPacket] == 0x47)) ++i;
    for (; i + kPacket <= buf.size(); i += kPacket) {
        Packet p;
        if (!parsePacket(d + i, p) || !p.start || !p.length || p.length < 14) continue;
        if (p.payload[0] != 0 || p.payload[1] != 0 || p.payload[2] != 1 || (p.payload[3] & 0xf0) != 0xe0) continue;
        int head = 0, length = 0;
        qint64 pts = -1;
        if (!parsePes(p.payload, p.length, head, pts, length) || pts < 0) continue;
        found = pts;
        if (!last) break;
    }
    return found;
}

}  // namespace

std::unique_ptr<Demuxer> makeTsDemuxer() { return std::make_unique<TsDemux>(); }

qint64 tsQuickDurationUs(const FileReader& f) {
    const qint64 size = f.size();
    const qint64 chunk = qMin<qint64>(size, 4 * 1024 * 1024);
    QByteArray head(qsizetype(chunk), Qt::Uninitialized), tail(qsizetype(chunk), Qt::Uninitialized);
    if (!f.readExact(0, head.data(), chunk) || !f.readExact(size - chunk, tail.data(), chunk)) return 0;
    const qint64 a = videoPts(head, false), b = videoPts(tail, true);
    if (a < 0 || b < 0) return 0;
    qint64 d = b - a;
    if (d < 0) d += 1LL << 33;
    return d * 100 / 9;
}
