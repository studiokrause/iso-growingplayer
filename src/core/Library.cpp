#include "Library.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <chrono>

namespace {
const QStringList kMedia{QStringLiteral("mp4"), QStringLiteral("mov"), QStringLiteral("mkv"), QStringLiteral("ts"), QStringLiteral("m4v")};
// Po tylu ms bez przyrostu nagranie opisane jako "w toku" uznajemy za porzucone (awaria programu nagrywajacego).
constexpr qint64 kAbandonedMs = 10 * 60 * 1000;

QString key(const QString& path) { return path.toLower(); }
QString normalized(const QString& path) { return QDir::cleanPath(QFileInfo(path).absoluteFilePath()); }

QDateTime timeFromName(const QString& name) {
    static const QRegularExpression re(QStringLiteral("(\\d{4}-\\d{2}-\\d{2})[_ T](\\d{2})-(\\d{2})-(\\d{2})"));
    const auto m = re.match(name);
    if (!m.hasMatch()) return {};
    return QDateTime::fromString(m.captured(1) + QLatin1Char(' ') + m.captured(2) + m.captured(3) + m.captured(4),
                                 QStringLiteral("yyyy-MM-dd HHmmss"));
}

bool same(const ClipInfo& a, const ClipInfo& b) {
    return a.path == b.path && a.name == b.name && a.channel == b.channel && a.start == b.start && a.durationUs == b.durationUs &&
           a.status == b.status && a.idleSeconds == b.idleSeconds && a.part == b.part && a.parts == b.parts && a.width == b.width &&
           a.height == b.height && a.fps == b.fps && a.codec == b.codec && a.pauses.size() == b.pauses.size() && a.markers == b.markers && a.added == b.added;
}
}  // namespace

QDateTime ClipInfo::wallTime(qint64 posUs) const {
    if (!start.isValid()) return {};
    double ms = double(posUs) / 1000.0;
    double paused = 0;
    for (const Sidecar::Pause& p : pauses)
        if (p.atMs <= ms) paused += p.durationMs;
    return start.addMSecs(qint64(ms + paused));
}

Library::Library(QObject* parent) : QObject(parent) {
    m_thread = std::thread([this] { run(); });
}

Library::~Library() {
    m_quit = true;
    m_wake.notify_all();
    m_thread.join();
}

void Library::setFolder(const QString& folder, bool subfolders) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_folder = folder.isEmpty() ? QString() : normalized(folder);
        m_subfolders = subfolders;
        ++m_folderGen;
        m_published.clear();
        m_next.clear();
    }
    m_wake.notify_all();
    emit changed();
}

bool Library::isMedia(const QString& path) { return kMedia.contains(QFileInfo(path).suffix().toLower()); }

void Library::setExtraFiles(const QStringList& files) {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_extra.clear();
        for (const QString& f : files) m_extra << normalized(f);
        ++m_extraGen;
    }
    m_wake.notify_all();
}

QString Library::folder() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_folder;
}

std::vector<ClipInfo> Library::clips() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_published;
}

bool Library::clip(const QString& path, ClipInfo& out) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (const ClipInfo& c : m_published)
        if (c.path.compare(path, Qt::CaseInsensitive) == 0) { out = c; return true; }
    return false;
}

MediaFilePtr Library::open(const QString& path) {
    if (path.isEmpty()) return {};
    MediaFilePtr f = file(normalized(path), true);
    m_wake.notify_all();
    return f;
}

QString Library::nextPart(const QString& path) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_next.value(key(normalized(path)));
}

MediaFilePtr Library::file(const QString& path, bool create, bool* inUse) {
    std::lock_guard<std::mutex> lock(m_mutex);
    auto it = m_files.find(key(path));
    if (it != m_files.end()) {
        if (inUse) *inUse = it->use_count() > 1;
        return *it;
    }
    if (inUse) *inUse = false;
    if (!create) return {};
    auto f = std::make_shared<MediaFile>(path);
    m_files.insert(key(path), f);
    if (inUse) *inUse = false;
    return f;
}

void Library::scanFolder() {
    QSet<QString> seen;
    QSet<QString> seenSidecars;
    std::vector<std::pair<QString, int>> dirs;
    if (!m_scanFolder.isEmpty()) dirs.push_back({m_scanFolder, 0});
    // plik opisu nagrania (.json) - czytany ponownie po zmianie i dopoki nagrywanie trwa
    auto sidecar = [&](const QFileInfo& fi, const QString& full) {
        const QString k = key(full);
        seenSidecars.insert(k);
        SidecarEntry& s = m_sidecars[k];
        const qint64 modified = fi.lastModified().toMSecsSinceEpoch();
        if (s.modified != modified || s.size != fi.size() || s.data.inProgress) {
            Sidecar data;
            if (Sidecar::load(full, data)) {
                s.data = data;
                s.modified = modified;
                s.size = fi.size();
            }
        }
    };
    for (size_t i = 0; i < dirs.size() && i < 500 && !m_quit; ++i) {
        const auto [path, depth] = dirs[i];
        const QDir dir(path);
        for (const QFileInfo& fi : dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot)) {
            if (fi.isDir()) {
                if (m_scanSub && depth < 3 && !fi.isSymLink() && !fi.isJunction()) dirs.push_back({fi.absoluteFilePath(), depth + 1});
                continue;
            }
            const QString ext = fi.suffix().toLower();
            const QString full = QDir::cleanPath(fi.absoluteFilePath());
            const QString k = key(full);
            if (kMedia.contains(ext)) {
                seen.insert(k);
                Entry& e = m_entries[k];
                if (e.info.path.isEmpty()) {
                    e.info.path = full;
                    e.info.name = fi.fileName();
                }
                e.listed = true;
                e.info.added = false;
            } else if (ext == QLatin1String("json")) {
                sidecar(fi, full);
            }
        }
    }
    // pliki dodane pojedynczo: sam plik i pliki opisu z jego folderu
    QSet<QString> extraDirs;
    for (const QString& path : std::as_const(m_scanExtra)) {
        const QFileInfo fi(path);
        if (!fi.isFile() || !isMedia(path)) continue;
        const QString k = key(path);
        seen.insert(k);
        Entry& e = m_entries[k];
        if (e.info.path.isEmpty()) {
            e.info.path = path;
            e.info.name = fi.fileName();
        }
        e.listed = true;
        e.info.added = true;
        const QString dir = fi.absolutePath();
        if (extraDirs.contains(dir.toLower())) continue;
        extraDirs.insert(dir.toLower());
        for (const QFileInfo& j : QDir(dir).entryInfoList({QStringLiteral("*.json")}, QDir::Files))
            sidecar(j, QDir::cleanPath(j.absoluteFilePath()));
    }
    for (auto it = m_sidecars.begin(); it != m_sidecars.end();)
        it = seenSidecars.contains(it.key()) ? std::next(it) : m_sidecars.erase(it);

    // pliki otwarte do odtwarzania spoza folderu tez sa sledzone; zapomniane indeksy zwalniamy
    std::vector<QString> external;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto it = m_files.begin(); it != m_files.end();) {
            if (seen.contains(it.key())) { ++it; continue; }
            if (it->use_count() > 1) { external.push_back(it.value()->path()); ++it; }
            else it = m_files.erase(it);
        }
    }
    for (const QString& path : external) {
        const QString k = key(path);
        seen.insert(k);
        Entry& e = m_entries[k];
        if (e.info.path.isEmpty()) {
            e.info.path = path;
            e.info.name = QFileInfo(path).fileName();
        }
        e.listed = false;
    }
    for (auto it = m_entries.begin(); it != m_entries.end();)
        it = seen.contains(it.key()) ? std::next(it) : m_entries.erase(it);
}

const Sidecar* Library::sidecarFor(const QString& path, int& part) const {
    part = -1;
    const QString k = key(path);
    for (const SidecarEntry& s : m_sidecars)
        for (int i = 0; i < s.data.parts.size(); ++i)
            if (key(s.data.parts.at(i).file) == k) { part = i; return &s.data; }
    // czesc jeszcze niewpisana: ten sam folder i nazwa "<opis>_NNN"
    const QFileInfo fi(path);
    const QString base = fi.completeBaseName();
    for (const SidecarEntry& s : m_sidecars) {
        if (s.data.path.isEmpty() || !s.data.inProgress) continue;
        const QString prefix = s.data.baseName();
        if (base.startsWith(prefix + QLatin1Char('_'), Qt::CaseInsensitive) &&
            QFileInfo(s.data.path).absolutePath().compare(fi.absolutePath(), Qt::CaseInsensitive) == 0)
            return &s.data;
    }
    return nullptr;
}

void Library::update(Entry& e, qint64 now) {
    ClipInfo& c = e.info;
    bool inUse = false;
    MediaFilePtr f = file(c.path, false, &inUse);

    // przyrost pliku: aktywne sprawdzamy w kazdym przejsciu, reszte raz na sekunde
    const bool active = inUse || e.open || e.size < 0;
    if (active || now - e.checkedAt >= 1000) {
        e.checkedAt = now;
        FileReader r;
        if (r.open(c.path)) {
            const qint64 size = r.size();
            if (size != e.size) {
                if (e.size < 0) e.changedAt = now - qMax<qint64>(0, QDateTime::currentMSecsSinceEpoch() - r.modifiedMs());
                else {
                    e.changedAt = now;
                    e.quickUs = 0;
                }
                e.size = size;
                e.pending = true;
            }
        }
    }
    c.size = qMax<qint64>(0, e.size);
    const qint64 idle = qMax<qint64>(0, now - e.changedAt);
    const bool recent = idle < kFlowTimeoutMs;

    int part = -1;
    const Sidecar* s = sidecarFor(c.path, part);
    e.nextPart.clear();
    if (s) {
        const bool last = part < 0 || part == s->parts.size() - 1;
        e.open = s->inProgress && last && (part < 0 || s->parts.at(part).endMs < 0) && idle < kAbandonedMs;
        if (part >= 0 && part + 1 < s->parts.size()) e.nextPart = s->parts.at(part + 1).file;
    } else {
        e.open = idle < 6000;
    }
    const bool flowing = e.open && recent;

    // czas poczatku i dane z pliku opisu
    c.pauses.clear();
    c.markers.clear();
    if (s) {
        c.channel = s->channel;
        c.part = part >= 0 ? part + 1 : 0;
        c.parts = int(s->parts.size());
        c.fps = s->fps;
        c.width = s->width;
        c.height = s->height;
        c.codec = s->codec == QLatin1String("h264") ? Codec::H264 : s->codec == QLatin1String("h265") ? Codec::H265
                  : s->codec == QLatin1String("av1") ? Codec::AV1 : s->codec == QLatin1String("prores") ? Codec::ProRes : Codec::None;
        const double startMs = part >= 0 ? s->parts.at(part).startMs : 0;
        if (s->startedUtc.isValid()) {
            c.start = s->startedUtc.addMSecs(qint64(startMs + s->pausedBeforeMs(startMs))).toLocalTime();
            c.startExact = part >= 0 || s->parts.isEmpty();
        }
        for (const Sidecar::Pause& p : s->pauses)
            if (p.atMs > startMs) c.pauses.append({p.atMs - startMs, p.durationMs});
        // markery tej czesci: od jej poczatku do poczatku nastepnej
        const double endMs = part >= 0 && part + 1 < s->parts.size() ? s->parts.at(part + 1).startMs : -1;
        for (const Sidecar::Marker& m : s->markers)
            if (m.atMs >= startMs && (endMs < 0 || m.atMs < endMs)) c.markers.append({m.atMs - startMs, m.name});
    }
    if (!c.start.isValid()) {
        c.start = timeFromName(c.name);
        c.startExact = false;
        if (!c.start.isValid()) {
            const QFileInfo fi(c.path);
            c.start = fi.birthTime().isValid() ? fi.birthTime() : fi.lastModified();
        }
    }

    // dlugosc z pliku opisu (czesc zamknieta) - bez czytania pliku
    qint64 declared = 0;
    if (!e.open && s && part >= 0 && s->parts.at(part).endMs >= 0)
        declared = qint64((s->parts.at(part).endMs - s->parts.at(part).startMs) * 1000.0);
    const QString ext = QFileInfo(c.path).suffix().toLower();
    if (!e.open && !inUse && !declared && !e.quickUs && ext == QLatin1String("ts")) {
        FileReader r;
        if (r.open(c.path)) e.quickUs = tsQuickDurationUs(r);
    }
    if (!declared) declared = e.quickUs;

    if (!f && (e.open || !declared)) f = file(c.path, true);
    MediaFile::State state;
    if (f) {
        f->setLive(e.open, flowing);
        state = f->state();
        // dlugosc zamknietego pliku znana z kontenera wystarcza; pelny indeks tylko dla otwartych i odtwarzanych
        const bool need = inUse || e.open || (!declared && !state.declaredUs);
        if (need && (e.pending || !state.caughtUp || state.frames == 0 || inUse)) {
            e.pending = f->poll(inUse || e.open ? 32 * 1024 * 1024 : 8 * 1024 * 1024);
            state = f->state();
        }
        if (state.video.width) { c.width = state.video.width; c.height = state.video.height; }
        if (state.fps > 0) c.fps = state.fps;
        if (state.video.codec != Codec::None) c.codec = state.video.codec;
    }

    // dlugosc do pokazania
    const bool indexed = f && state.frames > 0 && (state.caughtUp || e.open);
    if (e.open) c.durationUs = f ? state.durationUs : 0;
    else if (indexed && !e.pending) c.durationUs = state.durationUs;
    else if (declared) c.durationUs = declared;
    else if (state.declaredUs) c.durationUs = state.declaredUs;
    else c.durationUs = state.frames ? state.durationUs : -1;

    const bool notGrowing = s && !s->growing && (ext == QLatin1String("mp4") || ext == QLatin1String("mov"));
    if (f && state.unsupported) c.status = ClipInfo::Unreadable;
    else if (e.open) c.status = notGrowing && state.frames == 0 ? ClipInfo::Unreadable : flowing ? ClipInfo::Growing : ClipInfo::Stalled;
    else if (c.durationUs > 0) c.status = ClipInfo::Finished;
    else if (f && state.caughtUp && state.frames == 0) c.status = ClipInfo::Unreadable;
    else c.status = ClipInfo::Probing;
    c.idleSeconds = c.status == ClipInfo::Stalled ? int(idle / 1000) : 0;
}

void Library::publish() {
    std::vector<ClipInfo> list;
    QHash<QString, QString> next;
    for (const Entry& e : m_entries) {
        if (!e.nextPart.isEmpty()) next.insert(key(e.info.path), e.nextPart);
        if (e.listed) list.push_back(e.info);
    }
    // najnowsze nagrania na gorze, kanaly o tym samym czasie wg nazwy
    std::sort(list.begin(), list.end(), [](const ClipInfo& a, const ClipInfo& b) {
        const qint64 x = a.start.toSecsSinceEpoch() / 3, y = b.start.toSecsSinceEpoch() / 3;
        return x != y ? x > y : a.name.compare(b.name, Qt::CaseInsensitive) < 0;
    });
    bool differs = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_scanFolder != m_folder) return;       // folder zmieniony w trakcie przejscia
        differs = list.size() != m_published.size() || !std::equal(list.begin(), list.end(), m_published.begin(), same);
        m_published = std::move(list);
        m_next = std::move(next);
    }
    if (differs) emit changed();
}

void Library::run() {
    quint64 generation = 0, extraGeneration = 0;
    qint64 scanned = 0, published = 0;
    while (!m_quit) {
        bool changedFolder = false;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (generation != m_folderGen) {
                generation = m_folderGen;
                m_scanFolder = m_folder;
                m_scanSub = m_subfolders;
                changedFolder = true;
            }
        }
        if (changedFolder) {
            m_entries.clear();
            m_sidecars.clear();
            scanned = 0;
        }
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (extraGeneration != m_extraGen) {
                extraGeneration = m_extraGen;
                m_scanExtra = m_extra;
                scanned = 0;
            }
        }
        const qint64 now = MediaFile::nowMs();
        bool unknown = false;
        {   // nowy plik otwarty przez odtwarzacz spoza folderu
            std::lock_guard<std::mutex> lock(m_mutex);
            for (auto it = m_files.begin(); it != m_files.end(); ++it) unknown = unknown || !m_entries.contains(it.key());
        }
        if (now - scanned >= 700 || unknown) {
            scanned = now;
            scanFolder();
        }
        bool busy = false;
        for (Entry& e : m_entries) {
            if (m_quit) break;
            update(e, MediaFile::nowMs());
            busy = busy || e.pending;
            // dlugie indeksowanie nie moze wstrzymac odswiezania listy
            if (MediaFile::nowMs() - published > 500) {
                published = MediaFile::nowMs();
                publish();
            }
        }
        published = MediaFile::nowMs();
        publish();
        std::unique_lock<std::mutex> lock(m_mutex);
        if (!m_quit) m_wake.wait_for(lock, std::chrono::milliseconds(busy ? 5 : 100));
    }
}
