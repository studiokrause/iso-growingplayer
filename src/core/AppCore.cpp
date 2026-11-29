#include "AppCore.h"

#include <QDir>
#include <QFileInfo>

#include "Lang.h"

AppCore::AppCore(const Settings& s)
    : settings(s), player(&library, &monitor, kPlayer), playlistPlayer(&library, &monitor, kPlaylist),
      runner(&playlist, &playlistPlayer) {
    playlist.setAutosave(QDir(Settings::dataDir()).filePath(QStringLiteral("playlist.autosave.json")));
    runner.setAutoNext(settings.autoNext);
    runner.setLoopList(settings.loopList);
    playlistPlayer.setFollowParts(false);
    for (Player* p : {&player, &playlistPlayer}) {
        const bool first = p == &player;
        connect(p, &Player::problem, this, [this, first](const QString& what, const QString& detail) {
            const QString who = first ? T("Player") : T("Playlist player");
            if (what == QLatin1String("ndi")) {
                settings.ndi[first ? kPlayer : kPlaylist] = false;
                emit message(T("%1: NDI output failed — %2").arg(who, detail));
            } else {
                emit message(T("%1: cannot decode the picture — %2").arg(who, QDir::toNativeSeparators(detail)));
            }
        });
        connect(p, &Player::caughtUp, this, [this] { emit message(T("Caught up with the recording — speed back to 100%")); });
    }
    library.setExtraFiles(settings.files);
    if (!settings.folder.isEmpty()) library.setFolder(settings.folder, settings.subfolders);
    applySettings();
}

AppCore::~AppCore() { playlist.flush(); }

void AppCore::applySettings() {
    for (int i = 0; i < 2; ++i) {
        Player& p = at(i);
        p.setBuffer(settings.bufferSeconds);
        p.setVarispeedAudio(settings.varispeedAudio);
        p.setOutputFormat(settings.format);
        p.setNdi(settings.ndi[i], settings.ndiName[i]);
    }
    player.setFollowParts(settings.followParts);
    runner.setKeepSpeed(settings.keepSpeed);
    monitor.setDevice(settings.monitorDevice);
    monitor.setVolume(settings.volume);
    monitor.setSource(settings.monitor);
}

void AppCore::setFolder(const QString& folder) {
    settings.folder = folder;
    library.setFolder(folder, settings.subfolders);
    settings.save();
}

int AppCore::addFiles(const QStringList& files) {
    int added = 0;
    for (const QString& f : files) {
        const QFileInfo fi(f);
        if (!fi.isFile() || !Library::isMedia(f)) continue;
        const QString path = QDir::cleanPath(fi.absoluteFilePath());
        if (settings.files.contains(path, Qt::CaseInsensitive)) continue;
        settings.files << path;
        ++added;
    }
    if (added) {
        library.setExtraFiles(settings.files);
        settings.save();
    }
    return added;
}

void AppCore::removeFile(const QString& file) {
    const QString path = QDir::cleanPath(QFileInfo(file).absoluteFilePath());
    for (int i = int(settings.files.size()) - 1; i >= 0; --i)
        if (settings.files.at(i).compare(path, Qt::CaseInsensitive) == 0) settings.files.removeAt(i);
    library.setExtraFiles(settings.files);
    settings.save();
}

void AppCore::setNdi(int index, bool on) {
    settings.ndi[index] = on;
    at(index).setNdi(on, settings.ndiName[index]);
    settings.save();
}

void AppCore::setMonitor(int index) {
    settings.monitor = index;
    monitor.setDevice(settings.monitorDevice);
    monitor.setSource(index);
    settings.save();
}
