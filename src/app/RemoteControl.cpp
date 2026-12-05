#include "RemoteControl.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QNetworkDatagram>
#include <QThread>
#include <QUdpSocket>
#include <algorithm>
#include <cmath>
#include <functional>

#include <windows.h>
#include <mmsystem.h>

#include "MainWindow.h"
#include "Widgets.h"
#include "core/Lang.h"
#include "core/Osc.h"

namespace {
const QString kRoot = QStringLiteral("/isogp");
constexpr int kFiles = 16;          // tyle pozycji listy plikow ma informacje zwrotna i przypisania MIDI
constexpr int kClips = 32;          // markery w informacji zwrotnej
constexpr int kCueNotes = 16;

QString at(const QString& leaf) { return kRoot + QLatin1Char('/') + leaf; }
double round2(double v) { return std::round(v * 100.0) / 100.0; }
QString clockText(qint64 us) {
    const qint64 s = qMax<qint64>(0, us) / 1000000;
    const QChar z = QLatin1Char('0');
    return QStringLiteral("%1:%2:%3").arg(s / 3600, 2, 10, z).arg(s / 60 % 60, 2, 10, z).arg(s % 60, 2, 10, z);
}
QString stateName(PlayerStatus::State s) {
    static const char* const names[] = {"EMPTY", "LOADING", "PAUSED", "PLAYING", "BUFFER", "END"};
    return QLatin1String(names[s]);
}

// ---- przypisania MIDI: lista polecen ----
// text = napis angielski (klucz tlumaczenia), arg = liczba wstawiana w %1
struct Command {
    QString path;
    int group;                      // 0 odtwarzacz, 1 playlista, 2 pozostale
    const char* text;
    int arg;
    bool analog;
};

const QList<Command>& commands() {
    static const QList<Command> list = [] {
        QList<Command> c;
        auto add = [&c](const QString& path, int group, const char* text, int arg = -1) { c.append({kRoot + path, group, text, arg, false}); };
        const auto P = QStringLiteral("/player/");
        add(P + "toggle", 0, "play / pause");
        add(P + "play", 0, "play");
        add(P + "pause", 0, "pause");
        add(P + "live", 0, "go to the live end");
        add(P + "start", 0, "start of the file");
        add(P + "end", 0, "end of the file");
        add(P + "frame/back", 0, "one frame back");
        add(P + "frame/forward", 0, "one frame forward");
        add(P + "jump/-1", 0, "%1 s back", 1);
        add(P + "jump/1", 0, "%1 s forward", 1);
        add(P + "jump/-5", 0, "%1 s back", 5);
        add(P + "jump/5", 0, "%1 s forward", 5);
        for (int s : {0, 25, 33, 50, 100, 150, 200}) add(P + QStringLiteral("speed/%1").arg(s), 0, "speed %1%", s);
        add(P + "speed/down", 0, "speed −5%");
        add(P + "speed/up", 0, "speed +5%");
        add(P + "a", 0, "set point A");
        add(P + "b", 0, "set point B");
        add(P + "ab/clear", 0, "clear A–B");
        add(P + "ab/play", 0, "play A–B");
        add(P + "ab/loop", 0, "repeat A–B");
        add(P + "ab/add", 0, "add A–B to the playlist");
        for (int s : {1, 2, 3, 5, 10, 15, 30}) add(P + QStringLiteral("mark/%1").arg(s), 0, "mark the last %1 s", s);
        for (int i = 1; i <= 4; ++i) add(P + QStringLiteral("custom/%1").arg(i), 0, "mark custom length C%1", i);
        add(P + "from/toggle", 0, "mark from playhead / live end");
        add(QStringLiteral("/file/next"), 0, "next file");
        add(QStringLiteral("/file/previous"), 0, "previous file");
        const auto L = QStringLiteral("/playlist/");
        add(L + "toggle", 1, "play / pause");
        add(L + "play", 1, "play");
        add(L + "pause", 1, "pause");
        add(L + "stop", 1, "stop");
        add(L + "previous", 1, "previous marker");
        add(L + "next", 1, "next marker");
        add(L + "auto", 1, "automatic next marker");
        add(L + "loop", 1, "loop the list");
        for (int s : {25, 50, 100}) add(L + QStringLiteral("speed/%1").arg(s), 1, "speed %1%", s);
        add(L + "select/previous", 1, "select the previous marker");
        add(L + "select/next", 1, "select the next marker");
        add(L + "selected/cue", 1, "cue the selected marker");
        add(L + "selected/play", 1, "play the selected marker");
        add(L + "selected/toplayer", 1, "show the selected marker in the player");
        add(L + "selected/remove", 1, "remove the selected marker");
        add(QStringLiteral("/ndi/player"), 2, "NDI output of the player");
        add(QStringLiteral("/ndi/playlist"), 2, "NDI output of the playlist");
        add(QStringLiteral("/monitor/player"), 2, "listen to the player");
        add(QStringLiteral("/monitor/playlist"), 2, "listen to the playlist");
        for (int i = 1; i <= kFiles; ++i) add(QStringLiteral("/file/%1").arg(i), 0, "open file %1 of the list", i);
        for (int i = 1; i <= kCueNotes; ++i) add(L + QStringLiteral("cue/%1").arg(i), 1, "cue marker %1", i);
        // markery z ISO Recordera (0.5) - na koncu przyciskow, zeby wczesniejsze nuty sie nie przesunely
        add(P + "recmarker/previous", 0, "previous recorder marker");
        add(P + "recmarker/next", 0, "next recorder marker");
        add(P + "recmarker/add", 0, "add the recorder marker to the playlist");
        // suwaki (CC): domyslnie bez przypisania
        c.append({kRoot + P + "speed", 0, "speed (fader)", -1, true});
        c.append({kRoot + L + "speed", 1, "speed (fader)", -1, true});
        c.append({kRoot + P + "position", 0, "position in the file (fader)", -1, true});
        return c;
    }();
    return list;
}

void CALLBACK midiInProc(HMIDIIN, UINT msg, DWORD_PTR instance, DWORD_PTR p1, DWORD_PTR) {
    if (msg != MIM_DATA) return;
    auto* self = reinterpret_cast<RemoteControl*>(instance);
    const int status = int(p1 & 0xFF), d1 = int((p1 >> 8) & 0xFF), d2 = int((p1 >> 16) & 0xFF);
    QMetaObject::invokeMethod(self, [self, status, d1, d2] { self->handleMidi(status, d1, d2); }, Qt::QueuedConnection);
}

void closeIn(quintptr& handle) {
    if (!handle) return;
    const HMIDIIN h = HMIDIIN(handle);
    midiInStop(h);
    midiInReset(h);
    midiInClose(h);
    handle = 0;
}
}  // namespace

RemoteControl::RemoteControl(AppCore* core, QObject* parent) : QObject(parent), m_core(core), m_bind(defaultBindings()) {
    m_timer.setInterval(100);
    connect(&m_timer, &QTimer::timeout, this, &RemoteControl::tick);
}

RemoteControl::~RemoteControl() {
    m_timer.stop();
    m_learning = false;
    closeIn(m_learnIn);
    closeOsc();
    closeMidi();
}

void RemoteControl::setWindow(MainWindow* w) { m_window = w; }

QStringList RemoteControl::midiInputs() {
    QStringList out;
    for (UINT i = 0; i < midiInGetNumDevs(); ++i) {
        MIDIINCAPSW caps{};
        if (midiInGetDevCapsW(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR) out << QString::fromWCharArray(caps.szPname);
    }
    return out;
}

QStringList RemoteControl::midiOutputs() {
    QStringList out;
    for (UINT i = 0; i < midiOutGetNumDevs(); ++i) {
        MIDIOUTCAPSW caps{};
        if (midiOutGetDevCapsW(i, &caps, sizeof(caps)) == MMSYSERR_NOERROR) out << QString::fromWCharArray(caps.szPname);
    }
    return out;
}

QString RemoteControl::statusText() const {
    QStringList parts;
    if (m_socket) parts << QStringLiteral("OSC :%1").arg(m_cfg.oscPort);
    if (m_midiIn) parts << QStringLiteral("MIDI in");
    if (m_midiOut) parts << QStringLiteral("MIDI out");
    return parts.join(QStringLiteral(", "));
}

void RemoteControl::apply(const RemoteSettings& s) {
    closeOsc();
    closeMidi();
    m_cfg = s;
    m_bind = parseBindings(s.midiMap);
    m_last.clear();
    m_forceMidi = true;
    m_clients.clear();
    m_errors.clear();
    if (m_cfg.osc) openOsc();
    if (m_cfg.midi) openMidi();
    if (m_socket || m_midiIn || m_midiOut) {
        m_timer.start();
        emit notice(T("Remote control: %1").arg(statusText()));
    } else {
        m_timer.stop();
    }
    // bledy po podsumowaniu - to one maja zostac na pasku stanu
    for (const QString& e : std::as_const(m_errors)) emit notice(e);
}

void RemoteControl::openOsc() {
    m_socket = new QUdpSocket(this);
    if (!m_socket->bind(QHostAddress::AnyIPv4, quint16(m_cfg.oscPort), QUdpSocket::DontShareAddress)) {
        m_errors << T("OSC: cannot listen on port %1 (%2)").arg(m_cfg.oscPort).arg(m_socket->errorString());
        delete m_socket;
        m_socket = nullptr;
        return;
    }
    m_fbHost = QHostAddress(m_cfg.fbHost.trimmed());
    connect(m_socket, &QUdpSocket::readyRead, this, &RemoteControl::onDatagrams);
}

void RemoteControl::closeOsc() {
    delete m_socket;
    m_socket = nullptr;
}

void RemoteControl::openMidi() {
    if (!m_cfg.midiIn.isEmpty()) {
        const int idx = int(midiInputs().indexOf(m_cfg.midiIn));
        HMIDIIN h = nullptr;
        if (idx >= 0 && midiInOpen(&h, UINT(idx), DWORD_PTR(&midiInProc), DWORD_PTR(this), CALLBACK_FUNCTION) == MMSYSERR_NOERROR) {
            midiInStart(h);
            m_midiIn = quintptr(h);
        } else {
            m_errors << T("MIDI: cannot open the input “%1”").arg(m_cfg.midiIn);
        }
    }
    if (!m_cfg.midiOut.isEmpty()) {
        const int idx = int(midiOutputs().indexOf(m_cfg.midiOut));
        HMIDIOUT h = nullptr;
        if (idx >= 0 && midiOutOpen(&h, UINT(idx), 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR) m_midiOut = quintptr(h);
        else m_errors << T("MIDI: cannot open the output “%1”").arg(m_cfg.midiOut);
    }
    m_midiLast.clear();
}

void RemoteControl::closeMidi() {
    closeIn(m_midiIn);
    if (m_midiOut) {
        const HMIDIOUT h = HMIDIOUT(m_midiOut);
        midiOutReset(h);
        midiOutClose(h);
        m_midiOut = 0;
    }
}

// ---------------------------------------------------------------- polecenia
bool RemoteControl::runCommand(const QString& path, const QVariantList& args) {
    if (!m_window) return false;
    QStringList p = path.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (p.size() < 2 || p.takeFirst().compare(QStringLiteral("isogp"), Qt::CaseInsensitive) != 0) return false;
    for (QString& s : p) s = s.toLower();
    const bool hasArg = !args.isEmpty() && args.first().isValid();
    bool numeric = false;
    const double value = hasArg ? args.first().toDouble(&numeric) : 0.0;
    const QString text = hasArg ? args.first().toString().toLower() : QString();
    // Przycisk w TouchOSC i podobnych wysyla 1 przy nacisnieciu i 0 przy zwolnieniu: dla polecen bez wartosci
    // argument 0 jest ignorowany.
    const bool release = hasArg && numeric && value == 0.0;
    auto window = [this](const char* name, const QStringList& a = {}) { return m_window->command(QLatin1String(name), a); };
    auto press = [&](const std::function<void()>& action) {
        if (!release) action();
        return true;
    };
    auto number = [](const QString& s, int& out) {
        bool ok = false;
        out = s.toInt(&ok);
        return ok;
    };
    const QString group = p.value(0), a = p.value(1), b = p.value(2);
    const int n = int(p.size());
    int i = 0;

    if (group == QLatin1String("status") && n == 1) {
        m_last.clear();             // pelny stan przy najblizszym takcie
        m_forceMidi = true;
        return true;
    }
    if (group == QLatin1String("player") && n >= 2) {
        Player& player = m_core->player;
        if (n == 2) {
            if (a == QLatin1String("play") || a == QLatin1String("pause") || a == QLatin1String("toggle") || a == QLatin1String("live") ||
                a == QLatin1String("end") || a == QLatin1String("a") || a == QLatin1String("b"))
                return press([&] { window(a.toLatin1().constData()); });
            if (a == QLatin1String("start")) return press([&] { player.seek(0); });
            // polecenia z wartoscia (0 jest zwykla wartoscia)
            if (!numeric) {
                if (a == QLatin1String("from") && (text == QLatin1String("live") || text == QLatin1String("playhead")))
                    return window("from", {text});
                return false;
            }
            if (a == QLatin1String("speed")) { player.setSpeed(value / 100.0); return true; }
            if (a == QLatin1String("seek")) { player.seek(qint64(value * 1e6)); return true; }
            if (a == QLatin1String("jump")) { player.jump(value); return true; }
            if (a == QLatin1String("step")) { player.step(int(std::lround(value))); return true; }
            if (a == QLatin1String("position")) {
                const qint64 d = player.status().durationUs;
                player.seek(qint64(qBound(0.0, value, 1.0) * double(qMax<qint64>(0, d - 1))));
                return true;
            }
            if (a == QLatin1String("mark")) {
                if (value <= 0 || value > 3600) return false;
                return window("last", {QString::number(value, 'f', 3)});
            }
            return false;
        }
        if (n != 3) return false;
        if (a == QLatin1String("recmarker")) {
            const QString what = b == QLatin1String("previous") ? QStringLiteral("prev") : b;
            if (what != QLatin1String("prev") && what != QLatin1String("next") && what != QLatin1String("add")) return false;
            return press([&] { window("recmarker", {what}); });
        }
        if (a == QLatin1String("frame") && (b == QLatin1String("back") || b == QLatin1String("forward")))
            return press([&] { player.step(b == QLatin1String("back") ? -1 : 1); });
        if (a == QLatin1String("jump")) {
            bool ok = false;
            const double s = b.toDouble(&ok);
            return ok && press([&] { player.jump(s); });
        }
        if (a == QLatin1String("speed")) {
            if (b == QLatin1String("up") || b == QLatin1String("down"))
                return press([&] { player.setSpeed(player.status().speed + (b == QLatin1String("up") ? 0.05 : -0.05)); });
            return number(b, i) && i >= 0 && i <= 200 && press([&] { player.setSpeed(i / 100.0); });
        }
        if (a == QLatin1String("ab")) {
            if (b == QLatin1String("clear")) return press([&] { window("clearab"); });
            if (b == QLatin1String("play")) return press([&] { window("playab"); });
            if (b == QLatin1String("add")) return press([&] { window("addab"); });
            if (b == QLatin1String("loop")) return press([&] { window("loop"); });
            return false;
        }
        if (a == QLatin1String("loop") && (b == QLatin1String("on") || b == QLatin1String("off")))
            return press([&] { if (m_core->repeatAB != (b == QLatin1String("on"))) window("loop"); });
        if (a == QLatin1String("mark")) {
            bool ok = false;
            const double s = b.toDouble(&ok);
            return ok && s > 0 && s <= 3600 && press([&] { window("last", {b}); });
        }
        if (a == QLatin1String("custom")) return number(b, i) && i >= 1 && i <= 4 && press([&] { window("custom", {b}); });
        if (a == QLatin1String("from")) {
            if (b == QLatin1String("toggle"))
                return press([&] { window("from", {m_core->settings.markFromLive ? QStringLiteral("playhead") : QStringLiteral("live")}); });
            if (b == QLatin1String("live") || b == QLatin1String("playhead")) return press([&] { window("from", {b}); });
        }
        return false;
    }
    if (group == QLatin1String("file")) {
        if (a == QLatin1String("open") && n == 2) {              // numer na liscie (od 1) albo fragment nazwy
            if (!hasArg) return false;
            if (numeric) return value >= 1 && window("openrow", {QString::number(int(value)), QStringLiteral("auto")});
            return window("openname", {args.first().toString()});
        }
        if ((a == QLatin1String("next") || a == QLatin1String("previous")) && n == 2)
            return press([&] { window("filestep", {a == QLatin1String("next") ? QStringLiteral("1") : QStringLiteral("-1")}); });
        if (number(a, i) && i >= 1 && (n == 2 || n == 3)) {
            const QString how = n == 3 ? b : QStringLiteral("auto");
            if (how != QLatin1String("auto") && how != QLatin1String("live") && how != QLatin1String("start")) return false;
            if (release) return true;
            return window("openrow", {a, how});
        }
        return false;
    }
    if (group == QLatin1String("playlist") && n >= 2) {
        PlaylistRunner& r = m_core->runner;
        if (n == 2) {
            if (a == QLatin1String("play") || a == QLatin1String("pause") || a == QLatin1String("stop"))
                return press([&] { window("pl", {a}); });
            if (a == QLatin1String("toggle")) return press([&] { window("pl", {a}); });
            if (a == QLatin1String("next")) return press([&] { r.next(); });
            if (a == QLatin1String("previous")) return press([&] { r.previous(); });
            if (a == QLatin1String("auto")) return press([&] { window("pl", {QStringLiteral("auto"), r.autoNext() ? QStringLiteral("0") : QStringLiteral("1")}); });
            if (a == QLatin1String("loop")) return press([&] { window("pl", {QStringLiteral("loop"), r.loopList() ? QStringLiteral("0") : QStringLiteral("1")}); });
            if (a == QLatin1String("speed") && numeric) { r.setSpeed(value / 100.0); return true; }
            if ((a == QLatin1String("cue") || a == QLatin1String("select")) && numeric) {
                if (value < 1 || value > m_core->playlist.clips().size()) return false;
                return window("pl", {a, QString::number(int(value))});
            }
            return false;
        }
        if (n != 3) return false;
        const bool onOff = b == QLatin1String("on") || b == QLatin1String("off");
        if ((a == QLatin1String("auto") || a == QLatin1String("loop")) && onOff)
            return press([&] { window("pl", {a, b == QLatin1String("on") ? QStringLiteral("1") : QStringLiteral("0")}); });
        if (a == QLatin1String("speed")) return number(b, i) && i >= 0 && i <= 200 && press([&] { r.setSpeed(i / 100.0); });
        if (a == QLatin1String("cue") || a == QLatin1String("playclip")) {
            if (!number(b, i) || i < 1 || i > m_core->playlist.clips().size()) return false;
            return press([&] { window("pl", {QStringLiteral("cue"), b, a == QLatin1String("playclip") ? QStringLiteral("play") : QString()}); });
        }
        if (a == QLatin1String("select")) {
            if (b == QLatin1String("next") || b == QLatin1String("previous"))
                return press([&] { window("pl", {QStringLiteral("selectstep"), b == QLatin1String("next") ? QStringLiteral("1") : QStringLiteral("-1")}); });
            if (!number(b, i) || i < 1 || i > m_core->playlist.clips().size()) return false;
            return press([&] { window("pl", {QStringLiteral("select"), b}); });
        }
        if (a == QLatin1String("selected")) {
            if (b == QLatin1String("speed")) return numeric && window("pl", {QStringLiteral("selectedspeed"), QString::number(value, 'f', 1)});
            if (b == QLatin1String("cue") || b == QLatin1String("play") || b == QLatin1String("toplayer") || b == QLatin1String("remove") ||
                b == QLatin1String("update"))
                return press([&] { window("pl", {QStringLiteral("selected"), b}); });
        }
        return false;
    }
    if (group == QLatin1String("ndi") && (a == QLatin1String("player") || a == QLatin1String("playlist"))) {
        const int deck = a == QLatin1String("player") ? AppCore::kPlayer : AppCore::kPlaylist;
        if (n == 2) {
            if (numeric) { m_core->setNdi(deck, value != 0); return true; }
            m_core->setNdi(deck, !m_core->settings.ndi[deck]);
            return true;
        }
        if (n == 3 && (b == QLatin1String("on") || b == QLatin1String("off")))
            return press([&] { m_core->setNdi(deck, b == QLatin1String("on")); });
        if (n == 3 && b == QLatin1String("toggle")) return press([&] { m_core->setNdi(deck, !m_core->settings.ndi[deck]); });
        return false;
    }
    if (group == QLatin1String("monitor") && n == 2) {
        if (a == QLatin1String("off")) return press([&] { m_core->setMonitor(-1); });
        if (a == QLatin1String("player") || a == QLatin1String("playlist")) {
            const int deck = a == QLatin1String("player") ? AppCore::kPlayer : AppCore::kPlaylist;
            // ten sam przycisk drugi raz wylacza odsluch
            return press([&] { m_core->setMonitor(m_core->settings.monitor == deck ? -1 : deck); });
        }
    }
    return false;
}

// ---------------------------------------------------------------- MIDI
int RemoteControl::midiCommandCount() { return int(commands().size()); }
QString RemoteControl::midiCommandPath(int i) { return i >= 0 && i < midiCommandCount() ? commands().at(i).path : QString(); }
bool RemoteControl::midiCommandAnalog(int i) { return i >= 0 && i < midiCommandCount() && commands().at(i).analog; }

QString RemoteControl::midiCommandName(int i) {
    if (i < 0 || i >= midiCommandCount()) return {};
    const Command& c = commands().at(i);
    QString text = T(c.text);
    if (c.arg >= 0) text = text.arg(c.arg);
    if (c.group == 0) return T("Player") + QStringLiteral(" — ") + text;
    if (c.group == 1) return T("Playlist") + QStringLiteral(" — ") + text;
    return text;
}

QList<RemoteControl::MidiBinding> RemoteControl::defaultBindings() {
    QList<MidiBinding> list;
    for (int i = 0; i < midiCommandCount(); ++i)
        list.append(!midiCommandAnalog(i) && i < 128 ? MidiBinding{1, i, 0} : MidiBinding{});
    return list;
}

// Zapis: "indeks:typ:numer:kanal" rozdzielone przecinkami, tylko pozycje rozne od domyslnych
QList<RemoteControl::MidiBinding> RemoteControl::parseBindings(const QString& text) {
    QList<MidiBinding> list = defaultBindings();
    for (const QString& part : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const QStringList f = part.split(QLatin1Char(':'));
        if (f.size() != 4) continue;
        bool ok[4];
        const int i = f[0].toInt(&ok[0]), t = f[1].toInt(&ok[1]), n = f[2].toInt(&ok[2]), c = f[3].toInt(&ok[3]);
        if (!ok[0] || !ok[1] || !ok[2] || !ok[3] || i < 0 || i >= list.size() || t < 0 || t > 2 || n < 0 || n > 127 || c < 0 || c > 16) continue;
        list[i] = {t, t ? n : 0, t ? c : 0};
    }
    return list;
}

QString RemoteControl::serializeBindings(const QList<MidiBinding>& list) {
    const QList<MidiBinding> def = defaultBindings();
    QStringList parts;
    for (int i = 0; i < list.size() && i < def.size(); ++i) {
        const MidiBinding& b = list.at(i);
        if (b.type != def[i].type || b.number != def[i].number || b.channel != def[i].channel)
            parts << QStringLiteral("%1:%2:%3:%4").arg(i).arg(b.type).arg(b.number).arg(b.channel);
    }
    return parts.join(QLatin1Char(','));
}

QString RemoteControl::describeBinding(const MidiBinding& b) {
    if (b.type == 0) return T("not assigned");
    const QString what = (b.type == 1 ? T("Note %1") : T("CC %1")).arg(b.number);
    return b.channel > 0 ? what + QStringLiteral(" · ") + T("channel %1").arg(b.channel) : what;
}

void RemoteControl::beginLearn(const QString& inputName) {
    cancelLearn();
    m_learning = true;
    if (!inputName.isEmpty() && (inputName != m_cfg.midiIn || !m_midiIn)) {     // wejscie inne niz robocze: tylko na czas nasluchu
        const int idx = int(midiInputs().indexOf(inputName));
        HMIDIIN h = nullptr;
        if (idx >= 0 && midiInOpen(&h, UINT(idx), DWORD_PTR(&midiInProc), DWORD_PTR(this), CALLBACK_FUNCTION) == MMSYSERR_NOERROR) {
            midiInStart(h);
            m_learnIn = quintptr(h);
        } else {
            emit notice(T("MIDI: cannot open the input “%1”").arg(inputName));
        }
    }
}

void RemoteControl::cancelLearn() {
    const bool was = m_learning;
    m_learning = false;
    closeIn(m_learnIn);
    if (was) emit learnEnded();
}

void RemoteControl::runMidi(int index, int value) {
    const Command& c = commands().at(index);
    if (!c.analog) {
        runCommand(c.path);
        return;
    }
    // suwak predkosci: srodek = 100%; suwak pozycji: caly plik
    if (c.path.endsWith(QLatin1String("/speed"))) {
        const double percent = value <= 64 ? value / 64.0 * 100.0 : 100.0 + (value - 64) / 63.0 * 100.0;
        runCommand(c.path, {std::round(percent)});
    } else {
        runCommand(c.path, {value / 127.0});
    }
}

void RemoteControl::handleMidi(int status, int d1, int d2) {
    const int type = status & 0xF0;
    if (type != 0x90 && type != 0xB0) return;
    const int kind = type == 0x90 ? 1 : 2, channel = (status & 0x0F) + 1;
    if (m_learning) {                                   // MIDI learn: wiadomosc nie wykonuje polecenia
        if (d2 == 0) return;
        emit midiLearned(kind, d1, channel);
        cancelLearn();
        return;
    }
    // Przypisanie z kanalem MIDI ma pierwszenstwo przed przypisaniem "dowolny kanal" o tym samym numerze.
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < m_bind.size(); ++i) {
            const MidiBinding& b = m_bind.at(i);
            if (b.type != kind || b.number != d1) continue;
            if (pass == 0 ? b.channel != channel : (b.channel != 0 || (m_cfg.midiChannel > 0 && m_cfg.midiChannel != channel))) continue;
            // przycisk: nacisk to wartosc > 0; suwak (CC): kazda wartosc, tez 0
            const bool fader = commands().at(i).analog;
            if (fader ? kind == 2 : d2 > 0) runMidi(i, d2);
            return;
        }
}

// ---------------------------------------------------------------- stan i informacja zwrotna
QMap<QString, QVariant> RemoteControl::snapshot() const {
    QMap<QString, QVariant> v;
    v[at("version")] = QStringLiteral(APP_VERSION);
    v[at("folder")] = m_core->library.folder();
    const std::vector<ClipInfo> files = m_core->library.clips();
    v[at("files")] = int(files.size());
    const double need = m_core->settings.bufferSeconds;
    const PlayerStatus s = m_core->player.status(), p = m_core->playlistPlayer.status();
    int openNumber = 0;
    for (int i = 0; i < int(files.size()); ++i)
        if (files[size_t(i)].path.compare(s.path, Qt::CaseInsensitive) == 0) openNumber = i + 1;
    for (int i = 1; i <= kFiles; ++i) {
        const ClipInfo* c = i <= int(files.size()) ? &files[size_t(i - 1)] : nullptr;
        const QString base = at(QStringLiteral("file/%1/").arg(i));
        QString state = QStringLiteral("NONE");
        const double seconds = c ? qMax<qint64>(0, c->durationUs) / 1e6 : 0.0;
        if (c) {
            const bool open = c->status == ClipInfo::Growing || c->status == ClipInfo::Stalled;
            if (open && seconds < need) state = QStringLiteral("BUFFER");
            else if (c->status == ClipInfo::Growing) state = QStringLiteral("GROWING");
            else if (c->status == ClipInfo::Stalled) state = QStringLiteral("NO DATA");
            else if (c->status == ClipInfo::Finished) state = QStringLiteral("FINISHED");
            else if (c->status == ClipInfo::Unreadable) state = QStringLiteral("UNREADABLE");
            else state = QStringLiteral("PROBING");
        }
        v[base + "name"] = c ? c->name : QString();
        v[base + "channel"] = c ? c->channel : QString();
        v[base + "status"] = state;
        v[base + "start"] = c && c->start.isValid() ? c->start.toString(QStringLiteral("HH:mm:ss")) : QString();
        v[base + "duration"] = c ? clockText(c->durationUs) : QString();
        v[base + "seconds"] = round2(seconds);
    }
    auto deck = [&v](const QString& base, const PlayerStatus& st) {
        const bool playing = st.state == PlayerStatus::Playing && st.speed > 0;
        v[base + "state"] = stateName(st.state);
        v[base + "playing"] = playing ? 1 : 0;
        v[base + "waiting"] = st.state == PlayerStatus::Waiting || st.state == PlayerStatus::Loading ? 1 : 0;
        v[base + "speed"] = int(std::lround(st.speed * 100));
        v[base + "ndi"] = st.ndi ? 1 : 0;
    };
    deck(at("player/"), s);
    deck(at("playlist/"), p);
    const bool empty = s.state == PlayerStatus::Empty;
    const double fps = s.fps > 1 ? s.fps : 25;
    ClipInfo info;
    const bool known = !s.path.isEmpty() && m_core->library.clip(s.path, info);
    v[at("player/file")] = QFileInfo(s.path).fileName();
    v[at("player/channel")] = known ? info.channel : QString();
    v[at("player/filenumber")] = openNumber;
    v[at("player/position")] = Timeline::timecode(s.posUs, fps);
    v[at("player/seconds")] = round2(s.posUs / 1e6);
    v[at("player/duration")] = Timeline::timecode(s.durationUs, fps);
    v[at("player/length")] = round2(s.durationUs / 1e6);
    const QDateTime wall = known && !empty ? info.wallTime(s.posUs) : QDateTime();
    v[at("player/time")] = wall.isValid() ? wall.toString(QStringLiteral("HH:mm:ss")) : QString();
    v[at("player/growing")] = s.open ? 1 : 0;
    v[at("player/live")] = s.state == PlayerStatus::Playing && s.atLive && std::abs(s.speed - 1.0) < 0.001 && s.outUs < 0 ? 1 : 0;
    // zapas tylko przy rosnacym pliku; w gotowym nie ma czego czekac
    v[at("player/buffer")] = s.open ? std::round(qMin(s.bufferHave, 9999.0) * 10.0) / 10.0 : 0.0;
    v[at("player/buffer/need")] = need;
    const AppCore::Points pts = m_core->points.value(s.path);
    v[at("player/a")] = pts.a >= 0 ? 1 : 0;
    v[at("player/b")] = pts.b >= 0 ? 1 : 0;
    v[at("player/ab/loop")] = m_core->repeatAB ? 1 : 0;
    v[at("player/from")] = m_core->settings.markFromLive ? QStringLiteral("live") : QStringLiteral("playhead");
    for (int i = 1; i <= 4; ++i) v[at(QStringLiteral("player/custom/%1").arg(i))] = m_core->settings.custom[size_t(i - 1)];

    const QList<Clip>& clips = m_core->playlist.clips();
    const Clip* current = m_core->playlist.find(p.cueId);
    const int currentNumber = current ? m_core->playlist.indexOf(current->id) + 1 : 0;
    v[at("playlist/count")] = int(clips.size());
    v[at("playlist/current")] = currentNumber;
    v[at("playlist/selected")] = m_window ? m_window->selectedClipNumber() : 0;
    v[at("playlist/auto")] = m_core->runner.autoNext() ? 1 : 0;
    v[at("playlist/loop")] = m_core->runner.loopList() ? 1 : 0;
    v[at("playlist/name")] = current ? current->name : QString();
    v[at("playlist/position")] = Timeline::timecode(current ? p.posUs - current->inUs : 0, p.fps > 1 ? p.fps : 25);
    qint64 left = current && p.state != PlayerStatus::Ended ? qMax<qint64>(0, current->outUs - p.posUs) : 0;
    v[at("playlist/left")] = clockText(left + 999999);
    for (int i = 1; i <= kClips; ++i) {
        const Clip* c = i <= clips.size() ? &clips.at(i - 1) : nullptr;
        const QString base = at(QStringLiteral("playlist/%1/").arg(i));
        v[base + "name"] = c ? c->name : QString();
        v[base + "channel"] = c ? c->channel : QString();
        v[base + "length"] = c ? round2(c->lengthUs() / 1e6) : 0.0;
        v[base + "speed"] = c ? int(std::lround(c->speed * 100)) : 0;
    }
    const int monitor = m_core->settings.monitor;
    v[at("monitor")] = monitor == AppCore::kPlayer ? QStringLiteral("player") : monitor == AppCore::kPlaylist ? QStringLiteral("playlist") : QStringLiteral("off");
    return v;
}

void RemoteControl::sendTo(const QHostAddress& host, quint16 port, const QString& path, const QVariant& value) {
    if (m_socket) m_socket->writeDatagram(Osc::encode(path, {value}), host, port);
}

void RemoteControl::sendAll(const QMap<QString, QVariant>& values) {
    if (!m_socket) return;
    const QDateTime now = QDateTime::currentDateTime();
    m_clients.erase(std::remove_if(m_clients.begin(), m_clients.end(), [&](const Client& c) { return c.seen.secsTo(now) > 20; }), m_clients.end());
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        if (!m_fbHost.isNull() && m_cfg.fbPort > 0) sendTo(m_fbHost, quint16(m_cfg.fbPort), it.key(), it.value());
        if (m_cfg.reply)
            for (const Client& c : m_clients) sendTo(c.host, c.port, it.key(), it.value());
    }
}

// Swiatla kontrolera: nuta albo CC przypisane do polecenia dostaje 127 (wlaczone) lub 0; suwaki - swoja pozycje.
void RemoteControl::sendMidiFeedback(const QMap<QString, QVariant>& v, bool all) {
    if (!m_midiOut) return;
    auto num = [&v](const QString& key) { return v.value(at(key)).toInt(); };
    auto str = [&v](const QString& key) { return v.value(at(key)).toString(); };
    for (int i = 0; i < m_bind.size() && i < midiCommandCount(); ++i) {
        const MidiBinding& b = m_bind.at(i);
        if (b.type == 0) continue;
        const Command& c = commands().at(i);
        const QString p = c.path.mid(kRoot.size() + 1);
        int value = 0;
        if (c.analog) {
            if (p == QLatin1String("player/position")) {
                const double length = v.value(at("player/length")).toDouble();
                value = length > 0 ? int(std::lround(v.value(at("player/seconds")).toDouble() / length * 127.0)) : 0;
            } else {
                const int speed = num(p);
                value = speed <= 100 ? int(std::lround(speed / 100.0 * 64.0)) : 64 + int(std::lround((speed - 100) / 100.0 * 63.0));
            }
            value = qBound(0, value, 127);
        } else {
            bool on = false;
            if (p == QLatin1String("player/toggle") || p == QLatin1String("player/play")) on = num("player/playing");
            else if (p == QLatin1String("player/pause")) on = str("player/state") == QLatin1String("PAUSED");
            else if (p == QLatin1String("player/live")) on = num("player/live");
            else if (p.startsWith(QLatin1String("player/speed/"))) on = p.mid(13) == QString::number(num("player/speed"));
            else if (p == QLatin1String("player/a")) on = num("player/a");
            else if (p == QLatin1String("player/b")) on = num("player/b");
            else if (p == QLatin1String("player/ab/loop")) on = num("player/ab/loop");
            else if (p == QLatin1String("player/from/toggle")) on = str("player/from") == QLatin1String("live");
            else if (p == QLatin1String("playlist/toggle") || p == QLatin1String("playlist/play")) on = num("playlist/playing");
            else if (p == QLatin1String("playlist/pause")) on = str("playlist/state") == QLatin1String("PAUSED");
            else if (p == QLatin1String("playlist/auto")) on = num("playlist/auto");
            else if (p == QLatin1String("playlist/loop")) on = num("playlist/loop");
            else if (p.startsWith(QLatin1String("playlist/speed/"))) on = p.mid(15) == QString::number(num("playlist/speed"));
            else if (p.startsWith(QLatin1String("playlist/cue/"))) on = p.mid(13).toInt() == num("playlist/current");
            else if (p.startsWith(QLatin1String("file/"))) on = p.mid(5).toInt() > 0 && p.mid(5).toInt() == num("player/filenumber");
            else if (p == QLatin1String("ndi/player")) on = num("player/ndi");
            else if (p == QLatin1String("ndi/playlist")) on = num("playlist/ndi");
            else if (p == QLatin1String("monitor/player")) on = str("monitor") == QLatin1String("player");
            else if (p == QLatin1String("monitor/playlist")) on = str("monitor") == QLatin1String("playlist");
            value = on ? 127 : 0;
        }
        if (!all && m_midiLast.value(i, -1) == value) continue;
        m_midiLast[i] = value;
        const int ch = b.channel > 0 ? b.channel - 1 : std::max(0, m_cfg.midiChannel - 1);
        midiOutShortMsg(HMIDIOUT(m_midiOut), DWORD((b.type == 1 ? 0x90 : 0xB0) | ch) | (DWORD(b.number) << 8) | (DWORD(value) << 16));
    }
}

void RemoteControl::tick() {
    if (!m_window) return;
    const QMap<QString, QVariant> now = snapshot();
    QMap<QString, QVariant> changed;
    for (auto it = now.cbegin(); it != now.cend(); ++it)
        if (!m_last.contains(it.key()) || m_last.value(it.key()) != it.value()) changed[it.key()] = it.value();
    m_last = now;
    if (!changed.isEmpty()) sendAll(changed);
    sendMidiFeedback(now, m_forceMidi);
    m_forceMidi = false;
}

void RemoteControl::onDatagrams() {
    while (m_socket && m_socket->hasPendingDatagrams()) {
        const QNetworkDatagram dg = m_socket->receiveDatagram();
        QList<Osc::Message> messages;
        if (!Osc::decode(dg.data(), messages)) continue;
        for (const Osc::Message& m : messages) runCommand(m.path, m.args);
        if (!m_cfg.reply) continue;
        const QHostAddress from = dg.senderAddress();
        const quint16 port = quint16(dg.senderPort());
        bool found = false;
        for (Client& c : m_clients)
            if (c.host == from && c.port == port) {
                c.seen = QDateTime::currentDateTime();
                found = true;
            }
        if (!found && m_clients.size() < 16) {
            m_clients.append({from, port, QDateTime::currentDateTime()});
            const QMap<QString, QVariant> full = snapshot();       // nowy klient dostaje pelny stan od razu
            for (auto it = full.cbegin(); it != full.cend(); ++it) sendTo(from, port, it.key(), it.value());
        }
    }
}

// ---------------------------------------------------------------- samokontrola
int RemoteControl::selfTest(QString* report) {
    int bad = 0;
    QString out;
    auto check = [&](const QString& what, bool ok, const QString& got = {}) {
        out += QStringLiteral("%1  %2  %3\n").arg(ok ? QStringLiteral("ok  ") : QStringLiteral("BLAD"), what, got);
        if (!ok) ++bad;
    };
    auto wait = [](const std::function<bool()>& condition, int ms = 5000) {
        QElapsedTimer t;
        t.start();
        while (t.elapsed() < ms) {
            QCoreApplication::processEvents();
            if (condition()) return true;
            QThread::msleep(15);
        }
        return false;
    };
    auto pause = [&wait](int ms) { wait([] { return false; }, ms); };
    auto st = [this] { return m_core->player.status(); };
    auto pl = [this] { return m_core->playlistPlayer.status(); };

    // OSC
    const QByteArray bytes = Osc::encode(at("player/speed"), {50, 1.5, QStringLiteral("x")});
    QList<Osc::Message> m;
    check(QStringLiteral("OSC: komunikat przechodzi tam i z powrotem"),
          Osc::decode(bytes, m) && m.size() == 1 && m[0].path == at("player/speed") && m[0].args.size() == 3 && m[0].args[0].toInt() == 50 &&
              qAbs(m[0].args[1].toDouble() - 1.5) < 1e-6 && m[0].args[2].toString() == QLatin1String("x") && bytes.size() % 4 == 0);
    QList<Osc::Message> junk;
    check(QStringLiteral("OSC: uszkodzone dane sa odrzucane"), !Osc::decode(QByteArray("abc"), junk) && !Osc::decode(QByteArray("/x\0\0,i\0\0", 8), junk));

    // mapa MIDI
    const QList<MidiBinding> def = defaultBindings();
    int buttons = 0, faders = 0;
    bool unique = true;
    QStringList paths;
    for (int i = 0; i < midiCommandCount(); ++i) {
        unique = unique && !paths.contains(midiCommandPath(i) + (midiCommandAnalog(i) ? "~" : ""));
        paths << midiCommandPath(i) + (midiCommandAnalog(i) ? "~" : "");
        midiCommandAnalog(i) ? ++faders : ++buttons;
        unique = unique && !midiCommandName(i).isEmpty() && (midiCommandAnalog(i) ? def[i].type == 0 : def[i].type == 1 && def[i].number == i);
    }
    check(QStringLiteral("MIDI: przyciski domyslnie na nutach o numerze polecenia, suwaki bez przypisania"), unique && buttons <= 128 && faders == 3,
          QStringLiteral("(%1 przyciskow, %2 suwaki)").arg(buttons).arg(faders));
    {
        QList<MidiBinding> b = def;
        b[0] = {2, 41, 0};
        b[1] = {1, 10, 3};
        b[2] = {0, 0, 0};
        const QString text = serializeBindings(b);
        const QList<MidiBinding> back = parseBindings(text);
        bool same = back.size() == b.size();
        for (int i = 0; same && i < b.size(); ++i) same = back[i].type == b[i].type && back[i].number == b[i].number && back[i].channel == b[i].channel;
        check(QStringLiteral("MIDI learn: zapis i odczyt przypisan"), same && serializeBindings(def).isEmpty() &&
              parseBindings(QStringLiteral("zly:zapis,999:1:1:1,0:9:1:1")).size() == b.size(), text);
    }

    // polecenia na otwartym pliku
    check(QStringLiteral("biblioteka: pliki do testu"), wait([this] { return !m_core->library.clips().empty() && m_core->library.clips()[0].durationUs > 8000000; }, 20000));
    m_core->playlist.clear();
    check(QStringLiteral("polecenie: file/1/start otwiera pierwszy plik"),
          runCommand(at("file/1/start")) && wait([&] { return st().state == PlayerStatus::Paused && st().posUs == 0; }));
    runCommand(at("player/seek"), {5.0});
    check(QStringLiteral("polecenie: seek 5"), wait([&] { return qAbs(st().posUs - 5000000) < 1000; }));
    runCommand(at("player/frame/forward"));
    check(QStringLiteral("polecenie: frame/forward"), wait([&] { return st().posUs > 5000000 && st().posUs < 5100000; }));
    runCommand(at("player/frame/forward"), {0});
    pause(150);
    check(QStringLiteral("polecenie: argument 0 (zwolnienie przycisku) jest ignorowany"), st().posUs > 5000000 && st().posUs < 5050000);
    runCommand(at("player/speed"), {0});
    check(QStringLiteral("polecenie: speed 0 jest wartoscia"), wait([&] { return st().speed == 0.0; }));
    runCommand(at("player/speed/50"));
    check(QStringLiteral("polecenie: speed/50"), wait([&] { return qAbs(st().speed - 0.5) < 1e-6; }));
    // MIDI: domyslna nuta dla "toggle" = 0
    handleMidi(0x90, 0, 127);
    check(QStringLiteral("MIDI: nuta 0 uruchamia odtwarzanie"), wait([&] { return st().state == PlayerStatus::Playing; }));
    handleMidi(0x90, 0, 0);
    pause(150);
    check(QStringLiteral("MIDI: zwolnienie nuty nic nie robi"), st().state == PlayerStatus::Playing);
    handleMidi(0x90, 0, 100);
    check(QStringLiteral("MIDI: druga nuta 0 zatrzymuje"), wait([&] { return st().state == PlayerStatus::Paused; }));
    // przypisania: suwak i przycisk CC
    {
        const QList<MidiBinding> keep = m_bind;
        const int speedFader = midiCommandCount() - 3, positionFader = midiCommandCount() - 1;
        m_bind[speedFader] = {2, 0, 0};
        m_bind[positionFader] = {2, 1, 0};
        m_bind[0] = {2, 41, 0};
        handleMidi(0xB0, 0, 0);
        check(QStringLiteral("MIDI: suwak predkosci na dole = 0%"), wait([&] { return st().speed == 0.0; }));
        handleMidi(0xB0, 0, 64);
        check(QStringLiteral("MIDI: suwak predkosci w srodku = 100%"), wait([&] { return st().speed == 1.0; }));
        handleMidi(0xB0, 0, 127);
        check(QStringLiteral("MIDI: suwak predkosci na gorze = 200%"), wait([&] { return st().speed == 2.0; }));
        handleMidi(0xB0, 0, 64);
        handleMidi(0xB0, 1, 0);
        check(QStringLiteral("MIDI: suwak pozycji na poczatek"), wait([&] { return st().posUs == 0; }));
        handleMidi(0xB0, 1, 127);
        check(QStringLiteral("MIDI: suwak pozycji na koniec"), wait([&] { return st().posUs > st().durationUs - 200000; }));
        runCommand(at("player/start"));
        handleMidi(0x90, 0, 127);                   // stara nuta nie dziala po zmianie przypisania
        pause(150);
        check(QStringLiteral("MIDI learn: stare przypisanie nie dziala"), st().state != PlayerStatus::Playing);
        handleMidi(0xB0, 41, 127);
        check(QStringLiteral("MIDI learn: przycisk CC 41"), wait([&] { return st().state == PlayerStatus::Playing; }));
        handleMidi(0xB0, 41, 0);
        pause(150);
        check(QStringLiteral("MIDI learn: zwolnienie CC nic nie robi"), st().state == PlayerStatus::Playing);
        m_bind = keep;
        runCommand(at("player/pause"));
    }
    // nasluch MIDI learn
    {
        int gotType = 0, gotNumber = -1, gotChannel = 0, ended = 0;
        const auto c1 = connect(this, &RemoteControl::midiLearned, this, [&](int t, int num, int ch) { gotType = t; gotNumber = num; gotChannel = ch; });
        const auto c2 = connect(this, &RemoteControl::learnEnded, this, [&] { ++ended; });
        runCommand(at("player/seek"), {5.0});
        pause(150);
        beginLearn(QString());
        handleMidi(0x90, 3, 0);
        check(QStringLiteral("MIDI learn: zwolnienie nie konczy nasluchu"), learning() && gotNumber < 0);
        handleMidi(0xB1, 74, 90);
        check(QStringLiteral("MIDI learn: przechwycenie CC 74 na kanale 2"), !learning() && gotType == 2 && gotNumber == 74 && gotChannel == 2 && ended == 1);
        beginLearn(QString());
        handleMidi(0x90, 4, 100);
        pause(150);
        check(QStringLiteral("MIDI learn: przechwycona nuta nie wykonuje polecenia"), qAbs(st().posUs - 5000000) < 1000);
        beginLearn(QString());
        cancelLearn();
        check(QStringLiteral("MIDI learn: anulowanie"), !learning() && ended == 3);
        disconnect(c1);
        disconnect(c2);
    }
    // markery i playlista
    runCommand(at("player/seek"), {2.0});
    pause(150);
    runCommand(at("player/a"));
    runCommand(at("player/seek"), {3.0});
    pause(150);
    runCommand(at("player/b"));
    runCommand(at("player/ab/add"));
    runCommand(at("player/seek"), {8.0});
    pause(150);
    runCommand(at("player/mark/3"));
    runCommand(at("player/mark"), {2.5});
    runCommand(at("player/custom/1"));
    check(QStringLiteral("polecenia: A, B, dodaj, mark/3, mark 2.5, custom/1"), m_core->playlist.clips().size() == 4 &&
              qAbs(m_core->playlist.clips()[1].lengthUs() - 3000000) < 1000 && qAbs(m_core->playlist.clips()[2].lengthUs() - 2500000) < 1000);
    runCommand(at("player/ab/clear"));
    runCommand(at("player/ab/loop"));
    check(QStringLiteral("polecenie: repeat A-B"), m_core->repeatAB);
    runCommand(at("player/loop/off"));
    check(QStringLiteral("polecenie: loop/off"), !m_core->repeatAB);
    runCommand(at("player/from/live"));
    check(QStringLiteral("polecenie: from/live"), m_core->settings.markFromLive);
    runCommand(at("player/from/toggle"));
    check(QStringLiteral("polecenie: from/toggle"), !m_core->settings.markFromLive);
    runCommand(at("playlist/cue/1"));
    check(QStringLiteral("polecenie: playlist/cue/1"), wait([&] { return pl().state == PlayerStatus::Paused && qAbs(pl().posUs - 2000000) < 1000; }));
    runCommand(at("playlist/play"));
    check(QStringLiteral("polecenie: playlist/play"), wait([&] { return pl().state == PlayerStatus::Playing; }));
    runCommand(at("playlist/pause"));
    runCommand(at("playlist/next"));
    check(QStringLiteral("polecenie: playlist/next"), wait([&] { return m_core->playlist.indexOf(pl().cueId) == 1; }));
    runCommand(at("playlist/select"), {1});
    runCommand(at("playlist/select/next"));
    runCommand(at("playlist/select/next"));
    check(QStringLiteral("polecenie: wybor markera nastepny"), m_window->selectedClipNumber() == 3, QString::number(m_window->selectedClipNumber()));
    runCommand(at("playlist/selected/speed"), {50});
    check(QStringLiteral("polecenie: predkosc wybranego markera"), qAbs(m_core->playlist.clips()[2].speed - 0.5) < 1e-6);
    runCommand(at("playlist/selected/cue"));
    check(QStringLiteral("polecenie: cue wybranego"), wait([&] { return m_core->playlist.indexOf(pl().cueId) == 2 && qAbs(pl().speed - 0.5) < 1e-6; }));
    runCommand(at("playlist/selected/remove"));
    check(QStringLiteral("polecenie: usuniecie wybranego"), m_core->playlist.clips().size() == 3);
    const bool autoNext = m_core->runner.autoNext(), loopList = m_core->runner.loopList();
    runCommand(at("playlist/auto"));
    runCommand(at("playlist/loop"));
    check(QStringLiteral("polecenie: auto i petla listy"), m_core->runner.autoNext() != autoNext && m_core->runner.loopList() != loopList);
    runCommand(at("playlist/auto/on"));
    runCommand(at("playlist/loop/off"));
    runCommand(at("playlist/stop"));
    check(QStringLiteral("polecenia: odrzucone nieznane i spoza zakresu"),
          !runCommand(at("player/nic")) && !runCommand(at("playlist/cue/99")) && !runCommand(at("player/mark"), {-1}) &&
              !runCommand(QStringLiteral("/other/player/play")) && !runCommand(at("player/speed/500")) && !runCommand(at("file/0")));
    // stan
    const QMap<QString, QVariant> v = snapshot();
    check(QStringLiteral("stan: wersja, pliki, playlista"), v.value(at("version")).toString() == QLatin1String(APP_VERSION) &&
              v.value(at("files")).toInt() == int(m_core->library.clips().size()) && v.value(at("playlist/count")).toInt() == 3 &&
              v.value(at("player/filenumber")).toInt() == 1);
    if (report) *report = out;
    return bad;
}
