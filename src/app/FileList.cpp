#include "FileList.h"

#include <QContextMenuEvent>
#include <QHelpEvent>
#include <QDate>
#include <QDir>
#include <QMenu>
#include <QPainter>
#include <QProcess>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QToolTip>

#include "Theme.h"
#include "core/Lang.h"

namespace {
enum Role { Path = Qt::UserRole, Title, Started, Duration, Format, Badge, BadgeColor, Note, NoteColor, Marks, Growing, Progress,
            Picture, PictureKey, StateRole, Buffer, Added };
// stan wiersza: od niego zalezy objasnienie paska i znacznika
enum RowState { RowFinished, RowBuffer, RowGrowing, RowNoData, RowUnreadable, RowProbing };
constexpr int kThumbW = 80, kThumbH = 45;

QString length(qint64 us) {
    if (us < 0) return QStringLiteral("…");
    const qint64 s = us / 1000000;
    const QChar z = QLatin1Char('0');
    return QStringLiteral("%1:%2:%3").arg(s / 3600, 2, 10, z).arg(s / 60 % 60, 2, 10, z).arg(s % 60, 2, 10, z);
}

QFont durationFont() { return Theme::font(15, QFont::DemiBold); }
QFont markFont() { return Theme::font(9, QFont::Bold, 0.4); }

// Polozenie elementow wiersza - wspolne dla rysowania i objasnien po najechaniu myszka.
struct Areas {
    QRect bar, thumb, duration, badge, note;
    QList<QPair<QString, QRect>> marks;
    int left = 0, right = 0;
};

Areas areas(const QRect& r, const QModelIndex& i) {
    Areas a;
    a.bar = QRect(r.left(), r.top(), 3, r.height() - 1);
    const int edge = r.left() + 9;
    a.right = r.right() - 9;
    a.thumb = QRect(edge, r.top() + (r.height() - kThumbH) / 2 - 1, kThumbW, kThumbH);
    a.left = a.thumb.right() + 9;
    const int dw = QFontMetrics(durationFont()).horizontalAdvance(i.data(Duration).toString());
    a.duration = QRect(a.right - dw, r.top() + 5, dw + 2, 20);
    int x = a.left;
    for (const QString& mark : i.data(Marks).toStringList()) {
        const int w = QFontMetrics(markFont()).horizontalAdvance(mark) + 8;
        a.marks.append({mark, QRect(x, r.top() + 8, w, 14)});
        x += w + 5;
    }
    const QString badge = i.data(Badge).toString();
    const int bw = badge.isEmpty() ? 0 : QFontMetrics(markFont()).horizontalAdvance(badge) + 10;
    if (bw) a.badge = QRect(a.right - bw, r.top() + 28, bw, 15);
    a.note = QRect(a.left, r.top() + 46, a.right - a.left, r.height() - 47);
    return a;
}

QString stateTip(const QModelIndex& i) {
    switch (i.data(StateRole).toInt()) {
    case RowBuffer:
        return T("BUFFER — there is less material than the live buffer (%1 s); playback starts when it is collected.")
            .arg(i.data(Buffer).toDouble(), 0, 'f', 1);
    case RowGrowing: return T("GROWING — the file is being recorded; the playable length keeps increasing.");
    case RowNoData: return T("NO DATA — the file is not closed, but nothing new arrives: recording paused or stopped.");
    case RowUnreadable:
        return T("UNREADABLE — an MP4 / MOV that is not a growing file can be read only after the recording is closed; the file may also be damaged.");
    case RowProbing: return T("The file is being read…");
    default: return T("Finished recording — the whole file can be played.");
    }
}

// Objasnienie elementu pod kursorem; w area zwraca jego prostokat (poza nim objasnienie sie zmienia).
QString tipAt(const QRect& r, const QModelIndex& i, const QPoint& pos, QRect* area) {
    const Areas a = areas(r, i);
    auto hit = [&](const QRect& where, const QString& text) {
        if (area) *area = where;
        return text;
    };
    for (const auto& mark : a.marks)
        if (mark.second.contains(pos))
            return hit(mark.second, mark.first == QLatin1String("PL") ? T("PL — this file is open in the playlist player.")
                                                                      : T("P — this file is open in the player."));
    if (a.badge.isValid() && a.badge.contains(pos)) return hit(a.badge, stateTip(i));
    const QRect bar = a.bar.adjusted(0, 0, 5, 0);       // wezszy pasek trudno trafic
    if (bar.contains(pos)) return hit(bar, stateTip(i));
    if (a.duration.contains(pos))
        return hit(a.duration, i.data(Growing).toBool() ? T("Length that can be played now; it grows while recording.") : T("Length of the recording."));
    if (a.thumb.contains(pos)) return hit(a.thumb, T("Picture from the middle of the file, with its format."));
    if (a.note.contains(pos) && i.data(StateRole).toInt() != RowFinished) return hit(a.note, stateTip(i));
    if (area) *area = QRect();
    return i.data(Qt::ToolTipRole).toString();
}

class Delegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override { return {200, 68}; }
    bool helpEvent(QHelpEvent* e, QAbstractItemView* view, const QStyleOptionViewItem& o, const QModelIndex& i) override {
        if (e->type() != QEvent::ToolTip || !i.isValid()) return QStyledItemDelegate::helpEvent(e, view, o, i);
        QRect area;
        const QString text = tipAt(o.rect, i, e->pos(), &area);
        QToolTip::showText(e->globalPos(), text, view->viewport(), area.isValid() ? area : o.rect);
        return true;
    }
    void paint(QPainter* p, const QStyleOptionViewItem& o, const QModelIndex& i) const override {
        p->save();
        const QRect r = o.rect;
        const bool selected = o.state & QStyle::State_Selected;
        p->fillRect(r, selected ? QColor(0x3a, 0x3a, 0x3a) : o.state & QStyle::State_MouseOver ? QColor(0x2e, 0x2e, 0x2e) : Theme::panel);
        p->fillRect(QRect(r.left(), r.bottom(), r.width(), 1), Theme::b1);
        const QColor badgeColor = i.data(BadgeColor).value<QColor>();
        const Areas a = areas(r, i);
        p->fillRect(a.bar, badgeColor);

        const int right = a.right;
        // miniatura ze srodka pliku; format obrazu na jej dole
        const QRect tr = a.thumb;
        p->fillRect(tr, Qt::black);
        const QImage picture = i.data(Picture).value<QImage>();
        if (!picture.isNull()) {
            p->setRenderHint(QPainter::SmoothPixmapTransform);
            const QSizeF s = QSizeF(picture.size()).scaled(QSizeF(tr.size()), Qt::KeepAspectRatio);
            p->drawImage(QRectF(QPointF(tr.x() + (tr.width() - s.width()) / 2, tr.y() + (tr.height() - s.height()) / 2), s), picture);
        } else {
            p->setPen(Qt::NoPen);
            p->setBrush(QColor(0x3c, 0x3c, 0x3c));
            const QPointF c = QRectF(tr).center();
            p->drawPolygon(QPolygonF{c + QPointF(-6, -9), c + QPointF(9, 0), c + QPointF(-6, 9)});
        }
        const QString format = i.data(Format).toString();
        if (!format.isEmpty()) {
            const QFont ff = Theme::font(8, QFont::DemiBold);
            const int w = qMin(tr.width(), QFontMetrics(ff).horizontalAdvance(format) + 6);
            const QRect fr(tr.right() - w + 1, tr.bottom() - 11, w, 12);
            p->fillRect(fr, QColor(0, 0, 0, 190));
            p->setFont(ff);
            p->setPen(Theme::t1);
            p->drawText(fr, Qt::AlignCenter, format);
        }
        const int left = a.left;
        // dlugosc
        const QString dur = i.data(Duration).toString();
        const int dw = a.duration.width() - 2;
        p->setFont(durationFont());
        p->setPen(i.data(Growing).toBool() ? Theme::white : Theme::t1);
        p->drawText(a.duration, Qt::AlignRight | Qt::AlignVCenter, dur);
        // tytul i oznaczenia odtwarzaczy
        int x = left;
        for (const auto& mark : a.marks) {
            p->fillRect(mark.second, mark.first == QLatin1String("PL") ? Theme::green : Theme::orange);
            p->setFont(markFont());
            p->setPen(Theme::b1);
            p->drawText(mark.second, Qt::AlignCenter, mark.first);
            x = mark.second.right() + 6;
        }
        const QFont title = Theme::font(12, QFont::Bold);
        p->setFont(title);
        p->setPen(Qt::white);
        p->drawText(QRect(x, r.top() + 5, right - dw - 8 - x, 20), Qt::AlignLeft | Qt::AlignVCenter,
                    QFontMetrics(title).elidedText(i.data(Title).toString(), Qt::ElideMiddle, right - dw - 8 - x));
        // start nagrania i stan
        const QString badge = i.data(Badge).toString();
        const int bw = a.badge.isValid() ? a.badge.width() : 0;
        if (bw) {
            p->fillRect(a.badge, badgeColor);
            p->setFont(markFont());
            p->setPen(badgeColor.lightness() > 110 ? Theme::b1 : QColor(Qt::white));
            p->drawText(a.badge, Qt::AlignCenter, badge);
        }
        p->setFont(Theme::font(11));
        p->setPen(Theme::t1);
        p->drawText(QRect(left, r.top() + 26, right - bw - 8 - left, 18), Qt::AlignLeft | Qt::AlignVCenter, i.data(Started).toString());
        // trzeci wiersz: bufor albo nazwa pliku
        const QFont small = Theme::font(10);
        const QColor noteColor = i.data(NoteColor).value<QColor>();
        p->setPen(noteColor);
        const QFont nf = noteColor == Theme::amber ? Theme::font(10, QFont::DemiBold) : small;
        p->setFont(nf);
        const int nw = right - left;
        p->drawText(QRect(left, r.top() + 46, nw, 16), Qt::AlignLeft | Qt::AlignVCenter,
                    QFontMetrics(nf).elidedText(i.data(Note).toString(), Qt::ElideMiddle, nw));
        const double progress = i.data(Progress).toDouble();
        if (progress >= 0) {
            p->fillRect(QRect(left, r.bottom() - 4, right - left, 3), QColor(0x15, 0x15, 0x15));
            p->fillRect(QRect(left, r.bottom() - 4, int((right - left) * qBound(0.0, progress, 1.0)), 3), Theme::amber);
        }
        p->restore();
    }
};
}  // namespace

FileList::FileList(Thumbnailer* thumbnails, QWidget* parent) : QListWidget(parent), m_thumbnails(thumbnails) {
    setItemDelegate(new Delegate(this));
    setMouseTracking(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    setFocusPolicy(Qt::NoFocus);        // klawiatura zawsze steruje odtwarzaczami; pliki otwiera sie mysza
    connect(this, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        emit openRequested(item->data(Path).toString(), item->data(Growing).toBool());
    });
}

QString FileList::note(const ClipInfo& c, double buffer) {
    const double have = qMax<qint64>(0, c.durationUs) / 1e6;
    const bool open = c.status == ClipInfo::Growing || c.status == ClipInfo::Stalled;
    if (open && have < buffer)
        return T("Waiting for buffer: %1 of %2 s").arg(have, 0, 'f', 1).arg(buffer, 0, 'f', 1) +
               (c.status == ClipInfo::Stalled ? QStringLiteral(" · ") + T("no new data for %1 s").arg(c.idleSeconds) : QString());
    if (c.status == ClipInfo::Stalled) return T("No new data for %1 s — recording paused or stopped").arg(c.idleSeconds);
    if (c.status == ClipInfo::Unreadable) return T("Cannot be read — not a growing file or damaged");
    return {};
}

void FileList::setClips(const std::vector<ClipInfo>& clips, double buffer, const QString& inPlayer, const QString& inPlaylist,
                        const QString& waiting, double waitingHave) {
    // pozycje sa aktualizowane w miejscu - zaznaczenie i przewiniecie zostaja
    const QString selected = selectedPath();
    const int scroll = verticalScrollBar()->value();
    bool order = count() == int(clips.size());
    for (int i = 0; order && i < count(); ++i) order = item(i)->data(Path).toString() == clips[size_t(i)].path;
    if (!order) {
        clear();
        for (const ClipInfo& c : clips) {
            auto* it = new QListWidgetItem(this);
            it->setData(Path, c.path);
            if (c.path == selected) setCurrentItem(it);
        }
        verticalScrollBar()->setValue(scroll);
    }
    const QDate today = QDate::currentDate();
    for (int row = 0; row < int(clips.size()); ++row) {
        const ClipInfo& c = clips[size_t(row)];
        QListWidgetItem* it = item(row);
        auto set = [it](int role, const QVariant& v) { if (it->data(role) != v) it->setData(role, v); };
        QString title = c.channel.isEmpty() ? c.name : c.channel;
        if (!c.channel.isEmpty() && c.parts > 1 && c.part > 0) title += QStringLiteral(" · ") + T("part %1").arg(c.part);
        set(Title, title);
        QString started = QStringLiteral("—");
        if (c.start.isValid()) {
            started = c.start.toString(c.start.date() == today ? QStringLiteral("HH:mm:ss") : QStringLiteral("yyyy-MM-dd HH:mm:ss"));
            started = T("Started %1").arg((c.startExact ? QString() : QStringLiteral("≈ ")) + started);
        }
        set(Started, started);
        set(Duration, c.status == ClipInfo::Unreadable ? QStringLiteral("—") : length(c.durationUs));
        QString format;
        if (c.height) format = QStringLiteral("%1p%2").arg(c.height).arg(c.fps > 0 ? QString::number(c.fps, 'f', qAbs(c.fps - qRound(c.fps)) < 0.01 ? 0 : 2) : QString());
        static const char* const codecs[] = {"", "H.264", "H.265", "AV1", "ProRes", ""};
        const QString codec = QLatin1String(codecs[int(c.codec)]);
        if (!codec.isEmpty()) format += (format.isEmpty() ? QString() : QStringLiteral(" ")) + codec;
        set(Format, format);
        const bool open = c.status == ClipInfo::Growing || c.status == ClipInfo::Stalled;
        const bool needBuffer = open && qMax<qint64>(0, c.durationUs) / 1e6 < buffer;
        QString badge;
        QColor color = Theme::idle;
        if (needBuffer) { badge = T("BUFFER"); color = Theme::amber; }
        else if (c.status == ClipInfo::Growing) { badge = T("GROWING"); color = Theme::red; }
        else if (c.status == ClipInfo::Stalled) { badge = T("NO DATA"); color = Theme::amber; }
        else if (c.status == ClipInfo::Unreadable) { badge = T("UNREADABLE"); color = QColor(0x70, 0x1c, 0x1f); }
        set(Badge, badge);
        set(BadgeColor, color);
        set(StateRole, int(needBuffer ? RowBuffer : c.status == ClipInfo::Growing ? RowGrowing : c.status == ClipInfo::Stalled ? RowNoData
                       : c.status == ClipInfo::Unreadable ? RowUnreadable : c.status == ClipInfo::Probing ? RowProbing : RowFinished));
        set(Buffer, buffer);
        QString text = note(c, buffer);
        QColor textColor = text.isEmpty() ? Theme::t3 : Theme::amber;
        double progress = needBuffer ? double(qMax<qint64>(0, c.durationUs)) / 1e6 / buffer : -1.0;
        if (!waiting.isEmpty() && c.path.compare(waiting, Qt::CaseInsensitive) == 0 && !needBuffer) {
            text = T("Player waiting for buffer: %1 of %2 s").arg(waitingHave, 0, 'f', 1).arg(buffer, 0, 'f', 1);
            textColor = Theme::amber;
            progress = waitingHave / buffer;
        }
        if (text.isEmpty()) text = c.name;
        set(Note, text);
        set(NoteColor, textColor);
        set(Progress, progress);
        if (c.status != ClipInfo::Unreadable) {
            const QImage picture = m_thumbnails->image(c.path, c.durationUs, c.size, open);
            if (it->data(PictureKey).toLongLong() != picture.cacheKey()) {
                it->setData(PictureKey, picture.cacheKey());
                it->setData(Picture, picture);
            }
        }
        QStringList marks;
        if (c.path.compare(inPlayer, Qt::CaseInsensitive) == 0) marks << QStringLiteral("P");
        if (c.path.compare(inPlaylist, Qt::CaseInsensitive) == 0) marks << QStringLiteral("PL");
        set(Marks, marks);
        set(Growing, open);
        set(Added, c.added);
        it->setToolTip(QDir::toNativeSeparators(c.path) +
                       (c.added ? QLatin1Char('\n') + T("Added individually — right-click to remove it from the list.") : QString()));
    }
}

QString FileList::tip(const QString& name, const QString& part) const {
    for (int row = 0; row < count(); ++row) {
        const QModelIndex i = indexFromItem(item(row));
        if (!i.data(Path).toString().contains(name, Qt::CaseInsensitive)) continue;
        const QRect r = visualItemRect(item(row));
        const Areas a = areas(r, i);
        QRect where = part == QLatin1String("badge") ? a.badge : part == QLatin1String("bar") ? a.bar
                      : part == QLatin1String("duration") ? a.duration : part == QLatin1String("thumb") ? a.thumb : QRect();
        for (const auto& mark : a.marks)
            if (mark.first.compare(part, Qt::CaseInsensitive) == 0) where = mark.second;
        if (part == QLatin1String("title")) where = QRect(a.right - 120, r.top() + 28, 1, 1);
        return where.isValid() ? tipAt(r, i, where.center(), nullptr) : QString();
    }
    return {};
}

QString FileList::selectedPath() const { return currentItem() ? currentItem()->data(Path).toString() : QString(); }

void FileList::contextMenuEvent(QContextMenuEvent* e) {
    QListWidgetItem* it = itemAt(e->pos());
    if (!it) return;
    setCurrentItem(it);
    const QString path = it->data(Path).toString();
    QMenu menu(this);
    menu.addAction(T("Open in player (from the start)"), this, [this, path] { emit openRequested(path, false); });
    menu.addAction(T("Open at the live end"), this, [this, path] { emit openRequested(path, true); });
    menu.addSeparator();
    if (it->data(Added).toBool()) menu.addAction(T("Remove from the list"), this, [this, path] { emit removeRequested(path); });
    menu.addAction(T("Show in Explorer"), this, [path] {
        QProcess::startDetached(QStringLiteral("explorer.exe"), {QStringLiteral("/select,"), QDir::toNativeSeparators(path)});
    });
    menu.exec(e->globalPos());
}
