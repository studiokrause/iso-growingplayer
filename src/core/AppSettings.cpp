#include "AppSettings.h"

#include <QDir>
#include <QSettings>
#include <QStandardPaths>

QString Settings::profile() { return QString::fromLocal8Bit(qgetenv("ISOGP_PROFILE")).trimmed(); }

QString Settings::storeName() {
    const QString p = profile();
    return p.isEmpty() ? QStringLiteral("IsoGrowingPlayer") : QStringLiteral("IsoGrowingPlayer-") + p;
}

namespace {
QSettings store() { return QSettings(QStringLiteral("StudioKrause"), Settings::storeName()); }
}  // namespace

QString Settings::dataDir() {
    const QString p = profile();
    return QDir(QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation))
        .filePath(p.isEmpty() ? QStringLiteral("IsoGrowingPlayer") : QStringLiteral("IsoGrowingPlayer-") + p);
}

Settings Settings::load() {
    QSettings q = store();
    Settings s;
    s.folder = q.value(QStringLiteral("folder")).toString();
    s.subfolders = q.value(QStringLiteral("subfolders"), s.subfolders).toBool();
    s.files = q.value(QStringLiteral("files")).toStringList();
    s.files.removeAll(QString());
    s.language = q.value(QStringLiteral("language"), s.language).toString();
    s.bufferSeconds = qBound(0.5, q.value(QStringLiteral("buffer"), s.bufferSeconds).toDouble(), 30.0);
    for (int i = 0; i < 4; ++i)
        s.custom[size_t(i)] = qBound(0.5, q.value(QStringLiteral("custom%1").arg(i + 1), s.custom[size_t(i)]).toDouble(), 3600.0);
    s.markFromLive = q.value(QStringLiteral("markFromLive"), false).toBool();
    s.followParts = q.value(QStringLiteral("followParts"), true).toBool();
    s.varispeedAudio = q.value(QStringLiteral("varispeedAudio"), false).toBool();
    for (int i = 0; i < 2; ++i) {
        s.ndi[i] = q.value(QStringLiteral("ndi%1").arg(i), false).toBool();
        const QString n = q.value(QStringLiteral("ndiName%1").arg(i)).toString().trimmed();
        if (!n.isEmpty()) s.ndiName[i] = n;
    }
    s.format.width = qBound(0, q.value(QStringLiteral("outWidth"), 0).toInt(), 7680);
    s.format.height = qBound(0, q.value(QStringLiteral("outHeight"), 0).toInt(), 4320);
    s.format.fps = qBound(0.0, q.value(QStringLiteral("outFps"), 0.0).toDouble(), 120.0);
    s.monitor = qBound(-1, q.value(QStringLiteral("monitor"), 0).toInt(), 1);
    s.monitorDevice = q.value(QStringLiteral("monitorDevice")).toString();
    s.volume = qBound(0.0, q.value(QStringLiteral("volume"), s.volume).toDouble(), 1.0);
    s.autoNext = q.value(QStringLiteral("autoNext"), true).toBool();
    s.loopList = q.value(QStringLiteral("loopList"), false).toBool();
    s.keepSpeed = q.value(QStringLiteral("keepSpeed"), true).toBool();
    s.autoPlayFiles = q.value(QStringLiteral("autoPlayFiles"), true).toBool();
    s.autoPlayList = q.value(QStringLiteral("autoPlayList"), true).toBool();
    RemoteSettings& r = s.remote;
    r.osc = q.value(QStringLiteral("remote/osc"), false).toBool();
    r.oscPort = qBound(1, q.value(QStringLiteral("remote/oscPort"), r.oscPort).toInt(), 65535);
    r.reply = q.value(QStringLiteral("remote/reply"), true).toBool();
    r.fbHost = q.value(QStringLiteral("remote/fbHost")).toString();
    r.fbPort = qBound(1, q.value(QStringLiteral("remote/fbPort"), r.fbPort).toInt(), 65535);
    r.midi = q.value(QStringLiteral("remote/midi"), false).toBool();
    r.midiIn = q.value(QStringLiteral("remote/midiIn")).toString();
    r.midiOut = q.value(QStringLiteral("remote/midiOut")).toString();
    r.midiChannel = qBound(0, q.value(QStringLiteral("remote/midiChannel"), 0).toInt(), 16);
    r.midiMap = q.value(QStringLiteral("remote/midiMap")).toString();
    return s;
}

void Settings::save() const {
    QSettings q = store();
    q.setValue(QStringLiteral("folder"), folder);
    q.setValue(QStringLiteral("subfolders"), subfolders);
    q.setValue(QStringLiteral("files"), files);
    q.setValue(QStringLiteral("language"), language);
    q.setValue(QStringLiteral("buffer"), bufferSeconds);
    for (int i = 0; i < 4; ++i) q.setValue(QStringLiteral("custom%1").arg(i + 1), custom[size_t(i)]);
    q.setValue(QStringLiteral("markFromLive"), markFromLive);
    q.setValue(QStringLiteral("followParts"), followParts);
    q.setValue(QStringLiteral("varispeedAudio"), varispeedAudio);
    for (int i = 0; i < 2; ++i) {
        q.setValue(QStringLiteral("ndi%1").arg(i), ndi[i]);
        q.setValue(QStringLiteral("ndiName%1").arg(i), ndiName[i]);
    }
    q.setValue(QStringLiteral("outWidth"), format.width);
    q.setValue(QStringLiteral("outHeight"), format.height);
    q.setValue(QStringLiteral("outFps"), format.fps);
    q.setValue(QStringLiteral("monitor"), monitor);
    q.setValue(QStringLiteral("monitorDevice"), monitorDevice);
    q.setValue(QStringLiteral("volume"), volume);
    q.setValue(QStringLiteral("autoNext"), autoNext);
    q.setValue(QStringLiteral("loopList"), loopList);
    q.setValue(QStringLiteral("keepSpeed"), keepSpeed);
    q.setValue(QStringLiteral("autoPlayFiles"), autoPlayFiles);
    q.setValue(QStringLiteral("autoPlayList"), autoPlayList);
    q.setValue(QStringLiteral("remote/osc"), remote.osc);
    q.setValue(QStringLiteral("remote/oscPort"), remote.oscPort);
    q.setValue(QStringLiteral("remote/reply"), remote.reply);
    q.setValue(QStringLiteral("remote/fbHost"), remote.fbHost);
    q.setValue(QStringLiteral("remote/fbPort"), remote.fbPort);
    q.setValue(QStringLiteral("remote/midi"), remote.midi);
    q.setValue(QStringLiteral("remote/midiIn"), remote.midiIn);
    q.setValue(QStringLiteral("remote/midiOut"), remote.midiOut);
    q.setValue(QStringLiteral("remote/midiChannel"), remote.midiChannel);
    q.setValue(QStringLiteral("remote/midiMap"), remote.midiMap);
}
