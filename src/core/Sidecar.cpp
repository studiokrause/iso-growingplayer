#include "Sidecar.h"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "media/FileReader.h"

QString Sidecar::baseName() const { return QFileInfo(path).completeBaseName(); }

double Sidecar::pausedBeforeMs(double recordMs) const {
    double sum = 0;
    for (const Pause& p : pauses)
        if (p.atMs <= recordMs) sum += p.durationMs;
    return sum;
}

bool Sidecar::load(const QString& path, Sidecar& out) {
    FileReader f;
    if (!f.open(path)) return false;
    const qint64 size = f.size();
    if (size <= 2 || size > 4 * 1024 * 1024) return false;
    QByteArray data(qsizetype(size), Qt::Uninitialized);
    if (!f.readExact(0, data.data(), size)) return false;
    const QJsonDocument doc = QJsonDocument::fromJson(data);     // odczyt w chwili przepisywania daje blad - ponowimy
    const QJsonObject o = doc.object();
    if (o.value(QStringLiteral("schema")).toString() != QLatin1String("isorec.recording")) return false;
    Sidecar s;
    s.path = path;
    s.channel = o.value(QStringLiteral("channel")).toString();
    s.session = o.value(QStringLiteral("session")).toString();
    s.startedUtc = QDateTime::fromString(o.value(QStringLiteral("startedUtc")).toString(), Qt::ISODateWithMs);
    s.inProgress = o.value(QStringLiteral("inProgress")).toBool();
    s.growing = o.value(QStringLiteral("growing")).toBool();
    s.container = o.value(QStringLiteral("container")).toString();
    const QJsonObject v = o.value(QStringLiteral("video")).toObject();
    s.codec = v.value(QStringLiteral("codec")).toString();
    s.fps = v.value(QStringLiteral("fps")).toDouble();
    s.width = v.value(QStringLiteral("width")).toInt();
    s.height = v.value(QStringLiteral("height")).toInt();
    const QDir dir = QFileInfo(path).absoluteDir();
    for (const QJsonValue& value : o.value(QStringLiteral("parts")).toArray()) {
        const QJsonObject p = value.toObject();
        Part part;
        const QString file = p.value(QStringLiteral("file")).toString();
        if (file.isEmpty()) continue;
        part.file = QDir::cleanPath(dir.absoluteFilePath(file));
        part.startMs = p.value(QStringLiteral("startMs")).toDouble();
        part.endMs = p.value(QStringLiteral("endMs")).toDouble(-1);
        s.parts.append(part);
    }
    for (const QJsonValue& value : o.value(QStringLiteral("pauses")).toArray()) {
        const QJsonObject p = value.toObject();
        s.pauses.append({p.value(QStringLiteral("atMs")).toDouble(), p.value(QStringLiteral("durationMs")).toDouble()});
    }
    for (const QJsonValue& value : o.value(QStringLiteral("markers")).toArray()) {
        const QJsonObject m = value.toObject();
        s.markers.append({m.value(QStringLiteral("atMs")).toDouble(), m.value(QStringLiteral("name")).toString()});
    }
    out = s;
    return true;
}
