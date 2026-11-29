#include "Playlist.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

Cue Clip::cue() const {
    Cue c;
    c.path = file;
    c.inUs = inUs;
    c.outUs = outUs;
    c.speed = speed;
    c.id = id;
    return c;
}

Playlist::Playlist(QObject* parent) : QObject(parent) {
    m_timer.setSingleShot(true);
    m_timer.setInterval(400);
    connect(&m_timer, &QTimer::timeout, this, &Playlist::flush);
    connect(this, &Playlist::changed, this, [this] { if (!m_autosave.isEmpty()) m_timer.start(); });
}

int Playlist::indexOf(quint64 id) const {
    for (int i = 0; i < m_clips.size(); ++i)
        if (m_clips.at(i).id == id) return i;
    return -1;
}

const Clip* Playlist::find(quint64 id) const {
    const int i = indexOf(id);
    return i < 0 ? nullptr : &m_clips.at(i);
}

quint64 Playlist::add(Clip clip) {
    clip.id = m_nextId++;
    ++m_number;
    if (clip.name.isEmpty()) clip.name = QStringLiteral("M%1").arg(m_number, 3, 10, QLatin1Char('0'));
    m_clips.append(clip);
    emit changed();
    return clip.id;
}

void Playlist::update(const Clip& clip) {
    const int i = indexOf(clip.id);
    if (i < 0) return;
    m_clips[i] = clip;
    emit changed();
}

void Playlist::remove(quint64 id) {
    const int i = indexOf(id);
    if (i < 0) return;
    m_clips.removeAt(i);
    emit changed();
}

void Playlist::move(int from, int to) {
    if (from < 0 || from >= m_clips.size() || to < 0 || to >= m_clips.size() || from == to) return;
    m_clips.move(from, to);
    emit changed();
}

void Playlist::clear() {
    m_clips.clear();
    m_number = 0;
    emit changed();
}

bool Playlist::save(const QString& path) const {
    const QDir dir = QFileInfo(path).absoluteDir();
    QJsonArray clips;
    for (const Clip& c : m_clips) {
        // pliki lezace obok playlisty zapisywane sa wzglednie - folder mozna przeniesc w calosci
        QString file = dir.relativeFilePath(c.file);
        if (file.startsWith(QLatin1String("..")) || QDir::isAbsolutePath(file)) file = c.file;
        clips.append(QJsonObject{{QStringLiteral("name"), c.name}, {QStringLiteral("file"), file},
                                 {QStringLiteral("inMs"), double(c.inUs) / 1000.0}, {QStringLiteral("outMs"), double(c.outUs) / 1000.0},
                                 {QStringLiteral("speed"), c.speed}, {QStringLiteral("channel"), c.channel},
                                 {QStringLiteral("start"), c.start.toString(Qt::ISODateWithMs)}});
    }
    const QJsonObject root{{QStringLiteral("schema"), QStringLiteral("isogp.playlist")}, {QStringLiteral("version"), 1},
                           {QStringLiteral("counter"), m_number}, {QStringLiteral("clips"), clips}};
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.write(QJsonDocument(root).toJson());
    return f.commit();
}

bool Playlist::load(const QString& path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > 16 * 1024 * 1024) return false;
    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    if (root.value(QStringLiteral("schema")).toString() != QLatin1String("isogp.playlist")) return false;
    const QDir dir = QFileInfo(path).absoluteDir();
    QList<Clip> clips;
    for (const QJsonValue& v : root.value(QStringLiteral("clips")).toArray()) {
        const QJsonObject o = v.toObject();
        Clip c;
        c.name = o.value(QStringLiteral("name")).toString();
        const QString file = o.value(QStringLiteral("file")).toString();
        if (file.isEmpty()) continue;
        c.file = QDir::cleanPath(dir.absoluteFilePath(file));
        c.inUs = qMax<qint64>(0, qint64(o.value(QStringLiteral("inMs")).toDouble() * 1000.0));
        c.outUs = qint64(o.value(QStringLiteral("outMs")).toDouble() * 1000.0);
        if (c.outUs <= c.inUs) continue;
        c.speed = qBound(0.0, o.value(QStringLiteral("speed")).toDouble(1.0), Player::kMaxSpeed);
        c.channel = o.value(QStringLiteral("channel")).toString();
        c.start = QDateTime::fromString(o.value(QStringLiteral("start")).toString(), Qt::ISODateWithMs);
        c.id = m_nextId++;
        clips.append(c);
    }
    m_clips = clips;
    m_number = qMax(int(clips.size()), root.value(QStringLiteral("counter")).toInt());
    emit changed();
    return true;
}

void Playlist::setAutosave(const QString& path) {
    if (QFileInfo::exists(path)) load(path);
    m_autosave = path;
}

void Playlist::flush() {
    m_timer.stop();
    if (m_autosave.isEmpty()) return;
    QDir().mkpath(QFileInfo(m_autosave).absolutePath());
    save(m_autosave);
}

// ---------------------------------------------------------------- sterowanie
PlaylistRunner::PlaylistRunner(Playlist* list, Player* player, QObject* parent) : QObject(parent), m_list(list), m_player(player) {
    connect(player, &Player::advanced, this, [this](quint64 id) {
        m_current = id;
        m_currentIndex = m_list->indexOf(id);
        m_armed = {};       // przygotowany klip zostal zuzyty - tez wtedy, gdy nastepny jest taki sam (petla jednego markera)
        arm();
        emit currentChanged();
    });
    connect(list, &Playlist::changed, this, [this] {
        if (m_list->clips().isEmpty()) m_chosen.reset();
        const int i = m_list->indexOf(m_current);
        if (i >= 0) {
            m_currentIndex = i;
            arm();
        } else if (m_current) {         // biezacy klip usuniety: gra dalej, a nastepnym jest klip, ktory zajal jego miejsce
            m_current = 0;
            m_player->setNext(std::nullopt);
            m_armed = {};
            emit currentChanged();
        }
    });
}

void PlaylistRunner::arm() {
    std::optional<Cue> next;
    const int i = m_list->indexOf(m_current);
    if (m_auto && i >= 0) {
        if (i + 1 < m_list->clips().size()) next = cueFor(m_list->clips().at(i + 1));
        else if (m_loop) next = cueFor(m_list->clips().at(0));
        // przy cieciu liczy sie predkosc z chwili przejscia - przesuwanie suwaka nie wymaga ponownego przygotowania
        if (next && next->keepSpeed) next->speed = m_list->clips().at(i + 1 < m_list->clips().size() ? i + 1 : 0).speed;
    }
    const Cue n = next.value_or(Cue{});
    if (n.id == m_armed.id && n.inUs == m_armed.inUs && n.outUs == m_armed.outUs && n.speed == m_armed.speed && n.keepSpeed == m_armed.keepSpeed &&
        n.path == m_armed.path)
        return;
    m_armed = n;
    m_player->setNext(next);
}

void PlaylistRunner::cue(quint64 id, bool play) {
    const Clip* c = m_list->find(id);
    if (!c) return;
    m_current = id;
    m_currentIndex = m_list->indexOf(id);
    m_player->cue(cueFor(*c), play);
    m_armed = {};
    arm();
    emit currentChanged();
}

void PlaylistRunner::play(quint64 selected) {
    const PlayerStatus s = m_player->status();
    if (m_list->find(m_current) && (!selected || selected == m_current)) {
        if (s.speed <= 0 && m_keep && m_chosen) m_player->setSpeed(*m_chosen);     // po 0% wraca wybrana predkosc
        if (s.state == PlayerStatus::Ended) {
            // po koncu klipu PLAY idzie do nastepnego, a z ostatniego - gra go jeszcze raz
            const int i = m_list->indexOf(m_current);
            cue(i + 1 < m_list->clips().size() ? m_list->clips().at(i + 1).id : m_current, true);
        } else {
            m_player->play();
        }
    } else if (selected) {
        cue(selected, true);
    } else if (!m_list->clips().isEmpty()) {
        cue(m_list->clips().at(qBound(0, m_currentIndex, int(m_list->clips().size()) - 1)).id, true);
    }
}

void PlaylistRunner::pause() { m_player->pause(); }

void PlaylistRunner::toggle(quint64 selected) {
    const PlayerStatus s = m_player->status();
    if (s.state == PlayerStatus::Playing || s.state == PlayerStatus::Waiting) pause();
    else play(selected);
}

void PlaylistRunner::stop() {
    if (const Clip* c = m_list->find(m_current)) {
        m_player->cue(cueFor(*c), false);
        m_armed = {};
        arm();
    } else {
        m_player->unload();
    }
}

void PlaylistRunner::step(int delta) {
    const int n = int(m_list->clips().size());
    if (!n) return;
    int i = m_list->indexOf(m_current);
    if (i < 0) i = delta > 0 ? m_currentIndex - 1 : m_currentIndex;
    int to = i + delta;
    if (m_loop) to = ((to % n) + n) % n;
    else to = qBound(0, to, n - 1);
    const PlayerStatus s = m_player->status();
    cue(m_list->clips().at(to).id, s.state == PlayerStatus::Playing || s.state == PlayerStatus::Waiting);
}

Cue PlaylistRunner::cueFor(const Clip& c) const {
    Cue q = c.cue();
    q.speed = speedFor(c);
    q.keepSpeed = m_keep && m_chosen.has_value();
    return q;
}

double PlaylistRunner::speedFor(const Clip& c) const { return m_keep && m_chosen ? *m_chosen : c.speed; }

void PlaylistRunner::setSpeed(double speed) {
    speed = qBound(0.0, speed, Player::kMaxSpeed);
    m_player->setSpeed(speed);
    if (speed > 0) {
        m_chosen = speed;
        arm();
    }
}

void PlaylistRunner::setKeepSpeed(bool on) {
    m_keep = on;
    arm();
}

void PlaylistRunner::resetSpeed() {
    m_chosen.reset();
    arm();
}

void PlaylistRunner::next() { step(1); }
void PlaylistRunner::previous() { step(-1); }

void PlaylistRunner::setAutoNext(bool on) {
    m_auto = on;
    arm();
}

void PlaylistRunner::setLoopList(bool on) {
    m_loop = on;
    arm();
}
