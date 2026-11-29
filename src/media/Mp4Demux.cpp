#include <QHash>
#include <cstring>

#include "Demux.h"

// MP4 / MOV (ISO BMFF). Plik growing z ISO Recordera ma uklad:
//   ftyp, free, mdat (pierwszy fragment), moov, [free, mdat, moof] ...
// a po zakonczeniu nagrania pierwszy mdat obejmuje caly material i na koncu stoi pelny moov (probki nie zmieniaja
// polozenia). Pozycja czytania przesuwa sie dopiero za poprawny moov / moof, wiec mdat z niedopisanym rozmiarem
// nie wyprowadza czytnika w pole.

namespace {

quint16 be16(const uchar* p) { return quint16(p[0] << 8 | p[1]); }
quint32 be32(const uchar* p) { return quint32(p[0]) << 24 | quint32(p[1]) << 16 | quint32(p[2]) << 8 | p[3]; }
quint64 be64(const uchar* p) { return quint64(be32(p)) << 32 | be32(p + 4); }
constexpr quint32 fcc(const char (&s)[5]) {
    return quint32(uchar(s[0])) << 24 | quint32(uchar(s[1])) << 16 | quint32(uchar(s[2])) << 8 | uchar(s[3]);
}

struct Box {
    quint32 type = 0;
    const uchar* data = nullptr;
    qint64 size = 0;             // bez naglowka
};

// Kolejne pudelko wewnatrz bufora; false = koniec albo uszkodzenie.
bool nextBox(const uchar*& p, const uchar* end, Box& b) {
    if (end - p < 8) return false;
    quint64 size = be32(p);
    int head = 8;
    b.type = be32(p + 4);
    if (size == 1) {
        if (end - p < 16) return false;
        size = be64(p + 8);
        head = 16;
    } else if (size == 0) {
        size = quint64(end - p);
    }
    if (size < quint64(head) || size > quint64(end - p)) return false;
    b.data = p + head;
    b.size = qint64(size) - head;
    p += size;
    return true;
}

Box child(const Box& parent, quint32 type) {
    const uchar* p = parent.data;
    Box b;
    while (parent.data && nextBox(p, parent.data + parent.size, b))
        if (b.type == type) return b;
    return {};
}

struct Track {
    quint32 id = 0;
    int kind = 0;                 // 1 obraz, 2 dzwiek
    quint32 timescale = 0;
    qint64 shift = 0;             // przesuniecie znacznikow z listy edycji (jednostki toru)
    qint64 nextDts = 0;
    quint32 defDuration = 0, defSize = 0, defFlags = 0;
};

class Mp4Demux : public Demuxer {
public:
    void scan(const FileReader& f, qint64 budget, ScanBatch& out) override;
    qint64 declaredDurationUs() const override { return m_final ? m_durationUs : 0; }
    qint64 position() const override { return m_pos; }

private:
    struct State {
        qint64 pos = 0;
        qint64 mdatAt = -1, mdatSize = 0;     // pierwszy mdat: zmiana rozmiaru = plik sfinalizowany
        QHash<quint32, Track> tracks;
        bool haveMoov = false;
        bool final = false;
        size_t videoCount = 0;
    };
    void parse(const FileReader& f, qint64 budget, ScanBatch& out);
    bool parseMoov(const QByteArray& body, qint64 fileSize, ScanBatch& out);
    bool parseMoof(const FileReader& f, const QByteArray& body, qint64 moofAt, qint64 fileSize, ScanBatch& out);
    State save() const { return {m_pos, m_mdatAt, m_mdatSize, m_tracks, m_haveMoov, m_final, m_videoCount}; }
    void load(const State& s) {
        m_pos = s.pos; m_mdatAt = s.mdatAt; m_mdatSize = s.mdatSize; m_tracks = s.tracks;
        m_haveMoov = s.haveMoov; m_final = s.final; m_videoCount = s.videoCount;
    }

    qint64 m_pos = 0;
    qint64 m_mdatAt = -1, m_mdatSize = 0;
    QHash<quint32, Track> m_tracks;
    bool m_haveMoov = false;
    bool m_final = false;
    bool m_rewritten = false;
    size_t m_videoCount = 0;
    qint64 m_durationUs = 0;
};

qint64 toUs(qint64 v, quint32 scale) {
    if (!scale) return 0;
    return (v / scale) * 1000000 + (v % scale) * 1000000 / scale;
}

// Czy probka jest klatka kluczowa - wedlug samego strumienia. mp4mux (GStreamer) we fragmentach pliku growing potrafi
// oznaczyc zwykle klatki jako kluczowe (brak flag w przebiegu = domyslne z trex), a dekodowanie od takiej "kluczowej"
// daje zly obraz. Zwraca 1 / 0, albo -1, gdy nie da sie ustalic (zostaja flagi z kontenera).
int bitstreamKey(const FileReader& f, const Sample& s, const VideoTrack& v) {
    if (v.codec == Codec::ProRes) return 1;
    const uchar* x = reinterpret_cast<const uchar*>(v.extradata.constData());
    qint64 at = 0;
    if (v.codec == Codec::H264 || v.codec == Codec::H265) {
        const int where = v.codec == Codec::H264 ? 4 : 21;
        if (v.extradata.size() <= where) return -1;
        const int n = (x[where] & 3) + 1;          // dlugosc pola z rozmiarem jednostki NAL
        for (int unit = 0; unit < 64 && at + n < s.size; ++unit) {
            uchar h[6];
            if (!f.readExact(s.offset + at, h, n + 1)) return -1;
            quint32 len = 0;
            for (int i = 0; i < n; ++i) len = len << 8 | h[i];
            if (v.codec == Codec::H264) {
                const int type = h[n] & 0x1f;
                if (type == 5) return 1;
                if (type >= 1 && type <= 4) return 0;
            } else {
                const int type = (h[n] >> 1) & 0x3f;
                if (type >= 16 && type <= 23) return 1;
                if (type <= 9) return 0;
            }
            at += n + qint64(len);
        }
        return -1;
    }
    if (v.codec == Codec::AV1) {
        for (int unit = 0; unit < 64 && at + 2 <= s.size; ++unit) {
            uchar h[16];
            const qint64 got = f.read(s.offset + at, h, qMin<qint64>(16, s.size - at));
            if (got < 2 || !(h[0] & 0x02)) return -1;
            const int type = (h[0] >> 3) & 0x0f;
            int p = 1 + ((h[0] >> 2) & 1);
            quint64 len = 0;
            for (int i = 0; i < 8 && p < got; ++i) {
                const uchar c = h[p++];
                len |= quint64(c & 0x7f) << (7 * i);
                if (!(c & 0x80)) break;
            }
            if ((type == 3 || type == 6) && p < got)       // naglowek klatki: show_existing_frame, frame_type
                return !(h[p] & 0x80) && ((h[p] >> 5) & 3) == 0;
            at += p + qint64(len);
        }
    }
    return -1;
}

// Opis probki: kodek i dane inicjalizujace dekoder.
void parseStsd(const Box& stsd, Track& t, VideoTrack& video, AudioTrack& audio) {
    if (stsd.size < 16) return;
    const uchar* p = stsd.data + 8;
    Box entry;
    if (!nextBox(p, stsd.data + stsd.size, entry)) return;
    if (t.kind == 1) {
        if (entry.size < 78) return;
        VideoTrack v;
        v.width = be16(entry.data + 24);
        v.height = be16(entry.data + 26);
        Box rest{0, entry.data + 78, entry.size - 78};
        quint32 cfg = 0;
        switch (entry.type) {
        case fcc("avc1"): case fcc("avc3"): v.codec = Codec::H264; cfg = fcc("avcC"); break;
        case fcc("hvc1"): case fcc("hev1"): v.codec = Codec::H265; cfg = fcc("hvcC"); break;
        case fcc("av01"): v.codec = Codec::AV1; cfg = fcc("av1C"); break;
        case fcc("apco"): case fcc("apcs"): case fcc("apcn"): case fcc("apch"): case fcc("ap4h"): case fcc("ap4x"):
            v.codec = Codec::ProRes; break;
        default: return;
        }
        if (cfg) {
            const Box c = child(rest, cfg);
            if (c.data) v.extradata = QByteArray(reinterpret_cast<const char*>(c.data), qsizetype(c.size));
        }
        video = v;
    } else if (t.kind == 2) {
        if (entry.size < 28 || entry.type != fcc("mp4a")) return;
        AudioTrack a;
        a.codec = Codec::AAC;
        const int version = be16(entry.data + 8);           // QuickTime: wersje 1 i 2 maja dluzszy naglowek
        a.channels = be16(entry.data + 16);
        a.rate = int(be32(entry.data + 24) >> 16);
        const qint64 skip = version == 1 ? 44 : version == 2 ? 64 : 28;
        if (entry.size < skip) return;
        const Box rest{0, entry.data + skip, entry.size - skip};
        Box esds = child(rest, fcc("esds"));
        if (!esds.data) esds = child(child(rest, fcc("wave")), fcc("esds"));
        if (esds.data && esds.size > 4) {
            // deskryptory MPEG-4: szukamy DecoderSpecificInfo (znacznik 5)
            const uchar* d = esds.data + 4;
            const uchar* end = esds.data + esds.size;
            while (end - d >= 2) {
                const int tag = *d++;
                quint32 len = 0;
                for (int i = 0; i < 4 && d < end; ++i) {
                    const uchar c = *d++;
                    len = (len << 7) | (c & 0x7f);
                    if (!(c & 0x80)) break;
                }
                if (tag == 3) d += qMin<qint64>(3, end - d);
                else if (tag == 4) d += qMin<qint64>(13, end - d);
                else {
                    if (tag == 5 && qint64(len) <= end - d) { a.extradata = QByteArray(reinterpret_cast<const char*>(d), qsizetype(len)); break; }
                    d += qMin<qint64>(len, end - d);
                }
            }
        }
        audio = a;
    }
}

bool Mp4Demux::parseMoov(const QByteArray& body, qint64 fileSize, ScanBatch& out) {
    const Box moov{fcc("moov"), reinterpret_cast<const uchar*>(body.constData()), body.size()};
    const Box mvhd = child(moov, fcc("mvhd"));
    if (!mvhd.data || mvhd.size < 24) return false;
    const bool v1 = mvhd.data[0] == 1;
    const quint32 movieScale = be32(mvhd.data + (v1 ? 20 : 12));
    const qint64 movieDuration = v1 ? qint64(be64(mvhd.data + 24)) : qint64(be32(mvhd.data + 16));

    // Drugi moov (pelny, dopisany przy finalizacji) zastepuje wszystko, co wiemy.
    if (m_haveMoov) {
        out.reset = true;
        out.video.clear();
        out.audio.clear();
        m_videoCount = 0;
    }
    m_tracks.clear();

    const uchar* p = moov.data;
    Box trak;
    while (nextBox(p, moov.data + moov.size, trak)) {
        if (trak.type != fcc("trak")) continue;
        const Box tkhd = child(trak, fcc("tkhd"));
        const Box mdia = child(trak, fcc("mdia"));
        const Box mdhd = child(mdia, fcc("mdhd"));
        const Box hdlr = child(mdia, fcc("hdlr"));
        const Box stbl = child(child(mdia, fcc("minf")), fcc("stbl"));
        if (!tkhd.data || !mdhd.data || !hdlr.data || !stbl.data || tkhd.size < 24 || mdhd.size < 24 || hdlr.size < 12) continue;
        Track t;
        t.id = be32(tkhd.data + (tkhd.data[0] == 1 ? 20 : 12));
        t.timescale = be32(mdhd.data + (mdhd.data[0] == 1 ? 20 : 12));
        const quint32 handler = be32(hdlr.data + 8);
        t.kind = handler == fcc("vide") ? 1 : handler == fcc("soun") ? 2 : 0;
        if (!t.kind || !t.timescale) continue;
        parseStsd(child(stbl, fcc("stsd")), t, m_video, m_audio);

        // lista edycji: pusta edycja opoznia tor, media_time obcina poczatek
        const Box elst = child(child(trak, fcc("edts")), fcc("elst"));
        if (elst.data && elst.size >= 8) {
            const bool e1 = elst.data[0] == 1;
            const quint32 n = be32(elst.data + 4);
            const int stride = e1 ? 20 : 12;
            const uchar* e = elst.data + 8;
            for (quint32 i = 0; i < n && e + stride <= elst.data + elst.size; ++i, e += stride) {
                const qint64 dur = e1 ? qint64(be64(e)) : qint64(be32(e));
                const qint64 media = e1 ? qint64(be64(e + 8)) : qint64(qint32(be32(e + 4)));
                if (media < 0) { if (movieScale) t.shift += dur * t.timescale / movieScale; }
                else { t.shift -= media; break; }
            }
        }

        // tablice probek
        const Box stts = child(stbl, fcc("stts")), ctts = child(stbl, fcc("ctts")), stsc = child(stbl, fcc("stsc")),
                  stsz = child(stbl, fcc("stsz")), stco = child(stbl, fcc("stco")), co64 = child(stbl, fcc("co64")),
                  stss = child(stbl, fcc("stss"));
        const Box& co = stco.data ? stco : co64;
        if (stsz.data && stsz.size >= 12 && stsc.data && stsc.size >= 8 && co.data && co.size >= 8 && stts.data && stts.size >= 8) {
            const quint32 fixed = be32(stsz.data + 4);
            quint32 count = be32(stsz.data + 8);
            if (!fixed) count = quint32(qMin<qint64>(count, (stsz.size - 12) / 4));
            if (qint64(count) > fileSize) count = 0;
            const int coStride = stco.data ? 4 : 8;
            const quint32 chunks = quint32(qMin<qint64>(be32(co.data + 4), (co.size - 8) / coStride));
            const quint32 stscN = quint32(qMin<qint64>(be32(stsc.data + 4), (stsc.size - 8) / 12));
            const quint32 sttsN = quint32(qMin<qint64>(be32(stts.data + 4), (stts.size - 8) / 8));
            const quint32 cttsN = ctts.data && ctts.size >= 8 ? quint32(qMin<qint64>(be32(ctts.data + 4), (ctts.size - 8) / 8)) : 0;
            const quint32 stssN = stss.data && stss.size >= 8 ? quint32(qMin<qint64>(be32(stss.data + 4), (stss.size - 8) / 4)) : 0;
            std::vector<Sample>& dst = t.kind == 1 ? out.video : out.audio;
            dst.reserve(dst.size() + count);
            quint32 sample = 0, sc = 0, ti = 0, tleft = 0, delta = 0, ci = 0, cleft = 0, si = 0;
            qint32 comp = 0;
            qint64 dts = 0;
            for (quint32 chunk = 0; chunk < chunks && sample < count; ++chunk) {
                while (sc + 1 < stscN && be32(stsc.data + 8 + (sc + 1) * 12) <= chunk + 1) ++sc;
                if (!stscN) break;
                const quint32 per = be32(stsc.data + 8 + sc * 12 + 4);
                qint64 off = stco.data ? qint64(be32(co.data + 8 + chunk * 4)) : qint64(be64(co.data + 8 + chunk * 8));
                for (quint32 k = 0; k < per && sample < count; ++k, ++sample) {
                    while (!tleft && ti < sttsN) {
                        tleft = be32(stts.data + 8 + ti * 8);
                        delta = be32(stts.data + 8 + ti * 8 + 4);
                        ++ti;
                    }
                    if (cttsN) {
                        while (!cleft && ci < cttsN) {
                            cleft = be32(ctts.data + 8 + ci * 8);
                            comp = qint32(be32(ctts.data + 8 + ci * 8 + 4));
                            ++ci;
                        }
                        if (cleft) --cleft;
                    }
                    Sample s;
                    s.offset = off;
                    s.size = fixed ? fixed : be32(stsz.data + 12 + sample * 4);
                    s.pts = toUs(dts + comp + t.shift, t.timescale);
                    s.duration = quint32(toUs(delta, t.timescale));
                    if (!stss.data) s.key = true;
                    else {
                        while (si < stssN && be32(stss.data + 8 + si * 4) < sample + 1) ++si;
                        s.key = si < stssN && be32(stss.data + 8 + si * 4) == sample + 1;
                    }
                    off += s.size;
                    dts += delta;
                    if (tleft) --tleft;
                    if (s.size && s.offset + s.size <= fileSize) {
                        dst.push_back(s);
                        if (t.kind == 1) ++m_videoCount;
                    }
                }
            }
            t.nextDts = dts;
        }
        m_tracks.insert(t.id, t);
    }
    const Box mvex = child(moov, fcc("mvex"));
    if (mvex.data) {
        const uchar* q = mvex.data;
        Box trex;
        while (nextBox(q, mvex.data + mvex.size, trex)) {
            if (trex.type != fcc("trex") || trex.size < 24) continue;
            auto it = m_tracks.find(be32(trex.data + 4));
            if (it == m_tracks.end()) continue;
            it->defDuration = be32(trex.data + 12);
            it->defSize = be32(trex.data + 16);
            it->defFlags = be32(trex.data + 20);
        }
    }
    m_haveMoov = true;
    m_final = !mvex.data;
    m_durationUs = toUs(movieDuration, movieScale);
    return true;
}

bool Mp4Demux::parseMoof(const FileReader& f, const QByteArray& body, qint64 moofAt, qint64 fileSize, ScanBatch& out) {
    const Box moof{fcc("moof"), reinterpret_cast<const uchar*>(body.constData()), body.size()};
    const uchar* p = moof.data;
    Box traf;
    qint64 prevEnd = moofAt;
    std::vector<Sample> video, audio;
    QHash<quint32, qint64> next;
    while (nextBox(p, moof.data + moof.size, traf)) {
        if (traf.type != fcc("traf")) continue;
        const Box tfhd = child(traf, fcc("tfhd"));
        if (!tfhd.data || tfhd.size < 8) return false;
        const quint32 fl = be32(tfhd.data) & 0xffffff;
        auto it = m_tracks.find(be32(tfhd.data + 4));
        if (it == m_tracks.end()) continue;
        const Track& t = *it;
        const uchar* q = tfhd.data + 8;
        const uchar* qe = tfhd.data + tfhd.size;
        qint64 base = (fl & 0x020000) ? moofAt : prevEnd;
        quint32 dur = t.defDuration, size = t.defSize, flags = t.defFlags;
        if ((fl & 0x01) && q + 8 <= qe) { base = qint64(be64(q)); q += 8; }
        if ((fl & 0x02) && q + 4 <= qe) q += 4;
        if ((fl & 0x08) && q + 4 <= qe) { dur = be32(q); q += 4; }
        if ((fl & 0x10) && q + 4 <= qe) { size = be32(q); q += 4; }
        if ((fl & 0x20) && q + 4 <= qe) { flags = be32(q); q += 4; }
        const Box tfdt = child(traf, fcc("tfdt"));
        qint64 dts = next.value(t.id, t.nextDts);
        if (tfdt.data && tfdt.size >= 8) dts = tfdt.data[0] == 1 && tfdt.size >= 12 ? qint64(be64(tfdt.data + 4)) : qint64(be32(tfdt.data + 4));
        qint64 off = base;
        const uchar* r = traf.data;
        Box trun;
        while (nextBox(r, traf.data + traf.size, trun)) {
            if (trun.type != fcc("trun") || trun.size < 8) continue;
            const quint32 rf = be32(trun.data) & 0xffffff;
            const quint32 count = be32(trun.data + 4);
            const uchar* s = trun.data + 8;
            const uchar* se = trun.data + trun.size;
            if ((rf & 0x001) && s + 4 <= se) { off = base + qint32(be32(s)); s += 4; }
            quint32 first = 0;
            bool haveFirst = false;
            if ((rf & 0x004) && s + 4 <= se) { first = be32(s); haveFirst = true; s += 4; }
            const int stride = ((rf & 0x100) ? 4 : 0) + ((rf & 0x200) ? 4 : 0) + ((rf & 0x400) ? 4 : 0) + ((rf & 0x800) ? 4 : 0);
            if (count > 1000000 || (stride && qint64(count) * stride > se - s)) return false;
            for (quint32 i = 0; i < count; ++i) {
                quint32 d = dur, z = size, fg = (i == 0 && haveFirst) ? first : flags;
                qint32 comp = 0;
                if (rf & 0x100) { d = be32(s); s += 4; }
                if (rf & 0x200) { z = be32(s); s += 4; }
                if (rf & 0x400) { fg = be32(s); s += 4; }
                if (rf & 0x800) { comp = qint32(be32(s)); s += 4; }
                Sample sm;
                sm.offset = off;
                sm.size = z;
                sm.pts = toUs(dts + comp + t.shift, t.timescale);
                sm.duration = quint32(toUs(d, t.timescale));
                sm.key = t.kind == 2 || !(fg & 0x00010000);
                if (sm.offset < 0 || sm.offset + sm.size > fileSize) return false;      // dane jeszcze nie dopisane
                (t.kind == 1 ? video : audio).push_back(sm);
                off += z;
                dts += d;
            }
        }
        prevEnd = off;
        next.insert(t.id, dts);
    }
    // mp4mux (GStreamer) bywa, ze ostatniemu przebiegowi fragmentu nie wpisuje rozmiaru probki (jest tylko w pelnym
    // indeksie po zamknieciu pliku). Probka konczy sie wtedy tam, gdzie zaczynaja sie nastepne dane albo sam moof.
    std::vector<Sample*> unsized;
    for (auto* list : {&video, &audio})
        for (Sample& s : *list)
            if (!s.size) unsized.push_back(&s);
    for (Sample* s : unsized) {
        qint64 end = s->offset < moofAt ? moofAt : -1;
        for (auto* list : {&video, &audio})
            for (const Sample& o : *list)
                if (o.offset > s->offset && (end < 0 || o.offset < end)) end = o.offset;
        if (end > s->offset && end - s->offset < 64 * 1024 * 1024) s->size = quint32(end - s->offset);
    }
    std::erase_if(video, [](const Sample& s) { return !s.size; });
    std::erase_if(audio, [](const Sample& s) { return !s.size; });
    for (Sample& s : video) {
        const int key = bitstreamKey(f, s, m_video);
        if (key >= 0) s.key = key;
    }
    for (auto it = next.begin(); it != next.end(); ++it) m_tracks[it.key()].nextDts = it.value();
    m_videoCount += video.size();
    out.video.insert(out.video.end(), video.begin(), video.end());
    out.audio.insert(out.audio.end(), audio.begin(), audio.end());
    return true;
}

void Mp4Demux::parse(const FileReader& f, qint64 budget, ScanBatch& out) {
    const qint64 fileSize = f.size();
    qint64 at = m_pos, used = 0;
    qint64 mdatAt = -1, mdatSize = 0;       // pierwszy mdat przed pierwszym moov
    while (at + 8 <= fileSize) {
        uchar h[16];
        const qint64 got = f.read(at, h, 16);
        if (got < 8) return;
        quint64 size = be32(h);
        const quint32 type = be32(h + 4);
        qint64 head = 8;
        if (size == 1) {
            if (got < 16) return;
            size = be64(h + 8);
            head = 16;
        }
        if (size < quint64(head) || size > quint64(fileSize - at)) {
            // pudelko niekompletne (albo rozmiar jeszcze nie wpisany) - sprawdzimy przy nastepnym przejsciu
            return;
        }
        if (type == fcc("mdat")) {
            if (mdatAt < 0) { mdatAt = at; mdatSize = qint64(size); }
        } else if (type == fcc("moov") || type == fcc("moof")) {
            if (qint64(size) > 256 * 1024 * 1024) return;
            QByteArray body;
            body.resize(qsizetype(size) - qsizetype(head));
            if (!f.readExact(at + head, body.data(), body.size())) return;
            const bool ok = type == fcc("moov") ? parseMoov(body, fileSize, out) : (m_haveMoov && parseMoof(f, body, at, fileSize, out));
            if (!ok) return;
            if (type == fcc("moov") && mdatAt >= 0) { m_mdatAt = mdatAt; m_mdatSize = mdatSize; }
            m_pos = at + qint64(size);
            used += qint64(size);
        } else {
            bool printable = true;
            for (int i = 4; i < 8; ++i) printable = printable && h[i] >= 0x20;
            if (!printable) return;
        }
        at += qint64(size);
        if (used > budget) { out.more = at < fileSize; return; }
    }
}

void Mp4Demux::scan(const FileReader& f, qint64 budget, ScanBatch& out) {
    // Finalizacja: rozmiar pierwszego mdat zmienia sie i obejmuje caly material - czytamy plik od nowa.
    if (m_mdatAt >= 0 && m_haveMoov && !m_rewritten) {
        uchar h[16];
        if (f.read(m_mdatAt, h, 16) >= 8 && be32(h + 4) == fcc("mdat")) {
            const qint64 now = be32(h) == 1 ? qint64(be64(h + 8)) : qint64(be32(h));
            if (now != m_mdatSize) m_rewritten = true;
        } else {
            m_rewritten = true;
        }
    }
    if (m_rewritten) {
        const State old = save();
        load(State{});
        ScanBatch fresh;
        parse(f, 1LL << 40, fresh);
        if (m_haveMoov && m_videoCount >= old.videoCount) {
            fresh.reset = true;
            out = std::move(fresh);
            m_rewritten = false;
        } else {
            load(old);          // pelny indeks jeszcze nie zapisany - zostaje dotychczasowy, sprobujemy ponownie
        }
        return;
    }
    // Nowy, mniejszy plik pod ta sama nazwa
    if (m_pos > f.size()) {
        load(State{});
        out.reset = true;
    }
    parse(f, budget, out);
}

}  // namespace

std::unique_ptr<Demuxer> makeMp4Demuxer() { return std::make_unique<Mp4Demux>(); }
