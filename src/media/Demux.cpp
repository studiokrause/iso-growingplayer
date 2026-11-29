#include "Demux.h"

#include <cstring>

bool Demuxer::readSample(const FileReader& f, const Sample& s, bool, QByteArray& out) const {
    if (s.size == 0 || s.size > 256u * 1024 * 1024) return false;
    out.resize(qsizetype(s.size));
    return f.readExact(s.offset, out.data(), s.size);
}

std::unique_ptr<Demuxer> Demuxer::create(const FileReader& f, const QString&) {
    unsigned char h[400];
    const qint64 n = f.read(0, h, sizeof(h));
    if (n < 12) return nullptr;
    if (h[0] == 0x1a && h[1] == 0x45 && h[2] == 0xdf && h[3] == 0xa3) return makeMkvDemuxer();
    for (const char* t : {"ftyp", "moov", "mdat", "free", "wide", "skip"})
        if (std::memcmp(h + 4, t, 4) == 0) return makeMp4Demuxer();
    if (h[0] == 0x47 && (n < 189 || h[188] == 0x47) && (n < 377 || h[376] == 0x47)) return makeTsDemuxer();
    return nullptr;
}
