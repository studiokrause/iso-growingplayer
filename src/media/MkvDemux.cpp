#include <cstring>

#include "Demux.h"

// Matroska zapisywana przez matroskamux: segment i biezacy klaster maja w trakcie nagrania nieznany rozmiar
// (uzupelniany pozniej). Czytnik idzie element po elemencie i zatrzymuje sie na pierwszym niedopisanym.

namespace {

enum : quint32 {
    ID_EBML = 0x1A45DFA3, ID_SEGMENT = 0x18538067, ID_INFO = 0x1549A966, ID_SCALE = 0x2AD7B1, ID_DURATION = 0x4489,
    ID_TRACKS = 0x1654AE6B, ID_TRACK = 0xAE, ID_NUMBER = 0xD7, ID_TYPE = 0x83, ID_CODEC = 0x86, ID_PRIVATE = 0x63A2,
    ID_DEFDUR = 0x23E383, ID_VIDEO = 0xE0, ID_WIDTH = 0xB0, ID_HEIGHT = 0xBA, ID_AUDIO = 0xE1, ID_RATE = 0xB5,
    ID_CHANNELS = 0x9F, ID_CLUSTER = 0x1F43B675, ID_TIMESTAMP = 0xE7, ID_SIMPLE = 0xA3, ID_GROUP = 0xA0, ID_BLOCK = 0xA1,
    ID_REFERENCE = 0xFB, ID_CUES = 0x1C53BB6B, ID_SEEKHEAD = 0x114D9B74, ID_TAGS = 0x1254C367, ID_VOID = 0xEC,
    ID_CHAPTERS = 0x1043A770, ID_ATTACH = 0x1941A469
};

struct Elem {
    quint32 id = 0;
    qint64 size = 0;         // -1 = nieznany
    int head = 0;
};

// Naglowek elementu z bufora; false = za malo danych albo smieci.
bool parseHead(const uchar* p, qint64 n, Elem& e) {
    if (n < 2 || !p[0]) return false;
    int il = 1;
    while (il <= 4 && !(p[0] & (0x100 >> il))) ++il;
    if (il > 4 || n < il + 1) return false;
    e.id = 0;
    for (int i = 0; i < il; ++i) e.id = e.id << 8 | p[i];
    const uchar* s = p + il;
    if (!s[0]) return false;
    int sl = 1;
    while (sl <= 8 && !(s[0] & (0x100 >> sl))) ++sl;
    if (sl > 8 || n < il + sl) return false;
    quint64 v = s[0] & ((0x100 >> sl) - 1);
    bool unknown = v == quint64((0x100 >> sl) - 1);
    for (int i = 1; i < sl; ++i) {
        v = v << 8 | s[i];
        unknown = unknown && s[i] == 0xff;
    }
    e.size = unknown ? -1 : qint64(v);
    e.head = il + sl;
    return true;
}

quint64 uintOf(const uchar* p, qint64 n) {
    quint64 v = 0;
    for (qint64 i = 0; i < n && i < 8; ++i) v = v << 8 | p[i];
    return v;
}

double floatOf(const uchar* p, qint64 n) {
    if (n == 4) { const quint32 v = quint32(uintOf(p, 4)); float f; std::memcpy(&f, &v, 4); return f; }
    if (n == 8) { const quint64 v = uintOf(p, 8); double d; std::memcpy(&d, &v, 8); return d; }
    return 0;
}

struct Child { quint32 id; const uchar* data; qint64 size; };

bool nextChild(const uchar*& p, const uchar* end, Child& c) {
    Elem e;
    if (!parseHead(p, end - p, e) || e.size < 0 || e.size > end - p - e.head) return false;
    c = {e.id, p + e.head, e.size};
    p += e.head + e.size;
    return true;
}

// Czytanie naglowkow przez bufor - kolejne bloki leza obok siebie, wiec jeden odczyt obsluguje wiele naglowkow.
class Window {
public:
    explicit Window(const FileReader& f) : m_f(f), m_size(f.size()) {}
    qint64 fileSize() const { return m_size; }
    // wskaznik na co najmniej min(want, reszta pliku) bajtow od pos; got = ile jest dostepnych
    const uchar* at(qint64 pos, qint64 want, qint64& got) {
        if (pos < m_start || pos + want > m_start + m_buf.size()) {
            const qint64 len = qMin(qMax<qint64>(want, 64 * 1024), m_size - pos);
            if (len <= 0) { got = 0; return nullptr; }
            m_buf.resize(qsizetype(len));
            m_buf.resize(qsizetype(m_f.read(pos, m_buf.data(), len)));
            m_start = pos;
        }
        got = m_start + m_buf.size() - pos;
        return reinterpret_cast<const uchar*>(m_buf.constData()) + (pos - m_start);
    }

private:
    const FileReader& m_f;
    qint64 m_size;
    qint64 m_start = -1;
    QByteArray m_buf;
};

class MkvDemux : public Demuxer {
public:
    void scan(const FileReader& f, qint64 budget, ScanBatch& out) override;
    qint64 declaredDurationUs() const override { return m_durationUs; }
    qint64 position() const override { return m_pos; }
    bool seekNear(const FileReader& f, qint64 offset) override;

private:
    void parseInfo(const uchar* p, qint64 n);
    void parseTracks(const uchar* p, qint64 n);
    void addBlock(Window& w, qint64 dataAt, qint64 size, bool key, ScanBatch& out);
    void refreshDuration(const FileReader& f);

    qint64 m_pos = 0;
    qint64 m_clusterTs = -1;
    quint64 m_scale = 1000000;
    int m_videoNo = -1, m_audioNo = -1;
    quint32 m_videoDur = 0;
    qint64 m_durationUs = 0;
    qint64 m_durationAt = -1;       // polozenie wartosci Duration - uzupelniana przy zamykaniu pliku
    int m_durationLen = 0;
};

void MkvDemux::parseInfo(const uchar* p, qint64 n) {
    const uchar* const start = p;
    const uchar* end = p + n;
    Child c;
    while (nextChild(p, end, c)) {
        if (c.id == ID_SCALE) m_scale = qMax<quint64>(1, uintOf(c.data, c.size));
        else if (c.id == ID_DURATION) { m_durationAt = c.data - start; m_durationLen = int(c.size); }
    }
}

void MkvDemux::parseTracks(const uchar* p, qint64 n) {
    const uchar* end = p + n;
    Child t;
    while (nextChild(p, end, t)) {
        if (t.id != ID_TRACK) continue;
        const uchar* q = t.data;
        Child c;
        int number = -1, type = 0;
        QByteArray codec, priv;
        quint64 defDur = 0;
        VideoTrack v;
        AudioTrack a;
        while (nextChild(q, t.data + t.size, c)) {
            if (c.id == ID_NUMBER) number = int(uintOf(c.data, c.size));
            else if (c.id == ID_TYPE) type = int(uintOf(c.data, c.size));
            else if (c.id == ID_CODEC) codec = QByteArray(reinterpret_cast<const char*>(c.data), qsizetype(c.size));
            else if (c.id == ID_PRIVATE) priv = QByteArray(reinterpret_cast<const char*>(c.data), qsizetype(c.size));
            else if (c.id == ID_DEFDUR) defDur = uintOf(c.data, c.size);
            else if (c.id == ID_VIDEO || c.id == ID_AUDIO) {
                const uchar* r = c.data;
                Child d;
                while (nextChild(r, c.data + c.size, d)) {
                    if (d.id == ID_WIDTH) v.width = int(uintOf(d.data, d.size));
                    else if (d.id == ID_HEIGHT) v.height = int(uintOf(d.data, d.size));
                    else if (d.id == ID_RATE) a.rate = int(floatOf(d.data, d.size));
                    else if (d.id == ID_CHANNELS) a.channels = int(uintOf(d.data, d.size));
                }
            }
        }
        while (codec.endsWith('\0')) codec.chop(1);
        if (type == 1 && m_videoNo < 0) {
            if (codec == "V_MPEG4/ISO/AVC") v.codec = Codec::H264;
            else if (codec == "V_MPEGH/ISO/HEVC") v.codec = Codec::H265;
            else if (codec == "V_AV1") v.codec = Codec::AV1;
            else if (codec == "V_PRORES") v.codec = Codec::ProRes;
            else continue;
            if (v.codec != Codec::ProRes) v.extradata = priv;
            m_videoNo = number;
            m_videoDur = quint32(defDur / 1000);
            m_video = v;
        } else if (type == 2 && m_audioNo < 0 && codec.startsWith("A_AAC")) {
            a.codec = Codec::AAC;
            a.extradata = priv;
            m_audioNo = number;
            m_audio = a;
        }
    }
}

void MkvDemux::addBlock(Window& w, qint64 dataAt, qint64 size, bool key, ScanBatch& out) {
    qint64 got = 0;
    const uchar* p = w.at(dataAt, qMin<qint64>(size, 12), got);
    if (!p || got < 4 || !p[0]) return;
    int tl = 1;
    while (tl <= 8 && !(p[0] & (0x100 >> tl))) ++tl;
    if (tl > 8 || size <= tl + 3 || got < tl + 3) return;
    quint64 track = p[0] & ((0x100 >> tl) - 1);
    for (int i = 1; i < tl; ++i) track = track << 8 | p[i];
    const qint16 rel = qint16(p[tl] << 8 | p[tl + 1]);
    const uchar flags = p[tl + 2];
    if (flags & 0x06) return;           // laczenie kilku ramek w bloku (matroskamux go nie uzywa)
    if (int(track) != m_videoNo && int(track) != m_audioNo) return;
    Sample s;
    s.offset = dataAt + tl + 3;
    s.size = quint32(size - tl - 3);
    s.pts = qint64(double(qMax<qint64>(0, m_clusterTs) + rel) * double(m_scale) / 1000.0);
    if (int(track) == m_videoNo) {
        s.duration = m_videoDur;
        s.key = key;
        out.video.push_back(s);
    } else {
        s.key = true;
        out.audio.push_back(s);
    }
}

void MkvDemux::refreshDuration(const FileReader& f) {
    if (m_durationAt < 0 || (m_durationLen != 4 && m_durationLen != 8)) return;
    uchar b[8];
    if (f.readExact(m_durationAt, b, m_durationLen)) {
        const double d = floatOf(b, m_durationLen);
        if (d > 0 && d < 1e12) m_durationUs = qint64(d * double(m_scale) / 1000.0);
    }
}

bool MkvDemux::seekNear(const FileReader& f, qint64 offset) {
    for (int i = 0; i < 64 && m_videoNo < 0; ++i) {         // opis sciezek jest na poczatku
        ScanBatch skip;
        scan(f, 64 * 1024, skip);
        if (!skip.more) break;
    }
    if (m_videoNo < 0) return false;
    // poczatek najblizszego klastra za offset
    QByteArray buf;
    qint64 at = qBound<qint64>(m_pos, offset, qMax<qint64>(m_pos, f.size() - 16));
    for (int block = 0; block < 32; ++block) {
        buf.resize(1024 * 1024);
        buf.resize(qsizetype(f.read(at, buf.data(), buf.size())));
        if (buf.size() < 16) return false;
        const qsizetype found = buf.indexOf(QByteArray::fromHex("1f43b675"));
        if (found >= 0) {
            m_pos = at + found;
            m_clusterTs = -1;
            return true;
        }
        at += buf.size() - 3;
    }
    return false;
}

void MkvDemux::scan(const FileReader& f, qint64 budget, ScanBatch& out) {
    if (m_pos > f.size()) {         // nowy plik pod ta sama nazwa
        *this = MkvDemux();
        out.reset = true;
    }
    refreshDuration(f);
    Window w(f);
    const qint64 fileSize = w.fileSize();
    const qint64 start = m_pos;
    while (m_pos < fileSize) {
        if (m_pos - start > budget) { out.more = true; break; }
        qint64 got = 0;
        const uchar* p = w.at(m_pos, 16, got);
        Elem e;
        if (!p || !parseHead(p, got, e)) break;
        if (e.id == ID_SEGMENT || e.id == ID_CLUSTER) {          // wchodzimy do srodka
            if (e.id == ID_CLUSTER) m_clusterTs = -1;
            m_pos += e.head;
            continue;
        }
        const bool known = e.id == ID_EBML || e.id == ID_INFO || e.id == ID_TRACKS || e.id == ID_TIMESTAMP || e.id == ID_SIMPLE ||
                           e.id == ID_GROUP || e.id == ID_CUES || e.id == ID_SEEKHEAD || e.id == ID_TAGS || e.id == ID_VOID ||
                           e.id == ID_CHAPTERS || e.id == ID_ATTACH || e.id == 0xA7 /*Position*/ || e.id == 0xAB /*PrevSize*/ ||
                           e.id == 0xBF /*CRC*/;
        if (!known || e.size < 0 || e.size > 256 * 1024 * 1024) break;
        const qint64 next = m_pos + e.head + e.size;
        if (next > fileSize) break;                               // jeszcze niedopisany
        const qint64 data = m_pos + e.head;
        if (e.id == ID_INFO || e.id == ID_TRACKS || e.id == ID_TIMESTAMP) {
            const uchar* d = w.at(data, e.size, got);
            if (!d || got < e.size) break;
            if (e.id == ID_INFO) {
                parseInfo(d, e.size);
                if (m_durationAt >= 0) m_durationAt += data;
                refreshDuration(f);
            } else if (e.id == ID_TRACKS) {
                parseTracks(d, e.size);
            } else {
                m_clusterTs = qint64(uintOf(d, e.size));
            }
        } else if (e.id == ID_SIMPLE) {
            qint64 g = 0;
            const uchar* d = w.at(data, qMin<qint64>(e.size, 12), g);
            if (!d || g < 4) break;
            int tl = 1;
            while (tl < 8 && !(d[0] & (0x100 >> tl))) ++tl;
            const bool key = g > tl + 2 && (d[tl + 2] & 0x80);
            addBlock(w, data, e.size, key, out);
        } else if (e.id == ID_GROUP) {
            qint64 at = data, blockAt = -1, blockSize = 0;
            bool ref = false;
            while (at < next) {
                const uchar* d = w.at(at, 16, got);
                Elem c;
                if (!d || !parseHead(d, got, c) || c.size < 0 || at + c.head + c.size > next) break;
                if (c.id == ID_BLOCK) { blockAt = at + c.head; blockSize = c.size; }
                if (c.id == ID_REFERENCE) ref = true;
                at += c.head + c.size;
            }
            if (blockAt >= 0) addBlock(w, blockAt, blockSize, !ref, out);
        }
        m_pos = next;
    }
}

}  // namespace

std::unique_ptr<Demuxer> makeMkvDemuxer() { return std::make_unique<MkvDemux>(); }
