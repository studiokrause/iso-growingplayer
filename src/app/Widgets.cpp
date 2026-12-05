#include "Widgets.h"

#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QToolTip>
#include <QWheelEvent>
#include <cmath>

#include "Theme.h"

// ---------------------------------------------------------------- KeyButton
KeyButton::KeyButton(const QString& text, Glyph glyph, QWidget* parent) : QAbstractButton(parent), m_glyph(glyph) {
    setText(text);
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);   // przyciski w wierszu dziela szerokosc
    m_width = idealWidth();
    setFixedHeight(m_height);
}

QFont KeyButton::textFont() const {
    const bool small = m_compact || text().contains(QLatin1Char('\n'));
    return Theme::font(small ? 9 : 10, QFont::Bold, small ? 0.3 : 0.6);
}

int KeyButton::idealWidth() const {
    int w = 0;
    for (const QString& line : text().split(QLatin1Char('\n'))) w = qMax(w, QFontMetrics(textFont()).horizontalAdvance(line));
    return qMax(m_glyph != None ? 36 : 28, w + 12);
}

void KeyButton::setLabel(const QString& t) {
    if (t == text()) return;
    setText(t);
    m_width = idealWidth();
    updateGeometry();
    update();
}

void KeyButton::setCompact(int height) {
    m_compact = true;
    m_height = height;
    m_width = idealWidth();
    setFixedHeight(height);
    updateGeometry();
}

void KeyButton::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::RightButton) { emit rightClicked(); return; }
    QAbstractButton::mousePressEvent(e);
}

void KeyButton::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    if (!isEnabled()) p.setOpacity(0.35);
    const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    QPainterPath path;
    path.addRoundedRect(r, 4, 4);
    const bool lit = m_lit || isChecked();
    const QColor accent = m_color.isValid() ? m_color : Theme::orange;
    if (lit) {
        p.fillPath(path, accent);
    } else {
        QLinearGradient g(0, 0, 0, height());
        g.setColorAt(0, isDown() ? QColor(0x30, 0x30, 0x30) : QColor(0x3e, 0x3e, 0x3e));
        g.setColorAt(1, isDown() ? QColor(0x2b, 0x2b, 0x2b) : QColor(0x33, 0x33, 0x33));
        p.fillPath(path, g);
    }
    p.setPen(QColor(0x12, 0x12, 0x12));
    p.drawPath(path);
    p.setPen(lit ? accent.lighter(135) : QColor(0x4d, 0x4d, 0x4d));
    p.drawLine(QPointF(4, 1.5), QPointF(width() - 4, 1.5));

    const bool darkText = lit && accent.lightness() > 110;
    const QColor fg = lit ? (darkText ? QColor(0x14, 0x0a, 0x00) : QColor(Qt::white)) : (m_color.isValid() ? m_color.lighter(120) : QColor(0xd9, 0xd9, 0xd9));
    p.setPen(Qt::NoPen);
    p.setBrush(fg);
    const bool label = !text().isEmpty();
    const double cx = width() / 2.0, cy = label ? 12.0 : height() / 2.0;
    auto tri = [&](double x, double dir) {
        p.drawPolygon(QPolygonF{QPointF(x - 4.5 * dir, cy - 6), QPointF(x + 4.5 * dir, cy), QPointF(x - 4.5 * dir, cy + 6)});
    };
    auto bar = [&](double x) { p.drawRect(QRectF(x - 1.2, cy - 6, 2.4, 12)); };
    switch (m_glyph) {
    case Play: tri(cx + 1, 1); break;
    case Pause: p.drawRect(QRectF(cx - 5.5, cy - 6, 4, 12)); p.drawRect(QRectF(cx + 1.5, cy - 6, 4, 12)); break;
    case Square: p.drawRect(QRectF(cx - 5.5, cy - 5.5, 11, 11)); break;
    case Dot: p.drawEllipse(QRectF(cx - 5.5, cy - 5.5, 11, 11)); break;
    case Prev: bar(cx - 7); tri(cx - 1, -1); tri(cx + 6, -1); break;
    case Next: tri(cx - 6, 1); tri(cx + 1, 1); bar(cx + 7); break;
    case StepBack: tri(cx - 3, -1); bar(cx + 5); break;
    case StepForward: bar(cx - 5); tri(cx + 3, 1); break;
    case ToStart: bar(cx - 6); tri(cx + 2, -1); break;
    case ToEnd: tri(cx - 2, 1); bar(cx + 6); break;
    case None: break;
    }
    if (label) {
        p.setPen(fg);
        p.setFont(textFont());
        p.drawText(m_glyph != None ? QRect(0, 21, width(), height() - 22) : rect(), Qt::AlignCenter, text());
    }
}

// ---------------------------------------------------------------- VideoView
VideoView::VideoView(QWidget* parent) : QWidget(parent) {
    setMinimumSize(200, 112);
    setAttribute(Qt::WA_OpaquePaintEvent);
}

void VideoView::setImage(const QImage& image) {
    if (image.cacheKey() == m_image.cacheKey()) return;
    m_image = image;
    update();
}

void VideoView::setOverlay(const Overlay& o) {
    if (o == m_overlay) return;
    m_overlay = o;
    update();
}

void VideoView::resizeEvent(QResizeEvent*) { emit pixelSizeChanged(size() * devicePixelRatioF()); }
void VideoView::mousePressEvent(QMouseEvent*) { emit clicked(); }

void VideoView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), Qt::black);
    if (!m_image.isNull()) {
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        const QSizeF s = QSizeF(m_image.size()).scaled(QSizeF(size()), Qt::KeepAspectRatio);
        p.drawImage(QRectF(QPointF((width() - s.width()) / 2, (height() - s.height()) / 2), s), m_image);
    }
    auto box = [&](const QString& text, const QFont& f, Qt::Alignment where, const QColor& back, const QColor& fg, int maxWidth) {
        if (text.isEmpty()) return;
        const QString t = QFontMetrics(f).elidedText(text, Qt::ElideMiddle, maxWidth);
        const int w = QFontMetrics(f).horizontalAdvance(t) + 20, h = QFontMetrics(f).height() + 6;
        const int x = where & Qt::AlignLeft ? 8 : where & Qt::AlignRight ? width() - w - 8 : (width() - w) / 2;
        const int y = where & Qt::AlignTop ? 8 : height() - h - 8;
        p.fillRect(QRect(x, y, w, h), back);
        p.setFont(f);
        p.setPen(fg);
        p.drawText(QRect(x, y, w, h), Qt::AlignCenter, t);
    };
    box(m_overlay.tag, Theme::font(10, QFont::Bold, 0.6), Qt::AlignLeft | Qt::AlignTop, QColor(0, 0, 0, 190), Theme::t1, width() / 2);
    box(m_overlay.badge, Theme::font(11, QFont::Bold, 0.5), Qt::AlignRight | Qt::AlignTop,
        m_overlay.badgeColor.isValid() ? m_overlay.badgeColor : QColor(0, 0, 0, 190),
        m_overlay.badgeColor.isValid() && m_overlay.badgeColor.lightness() > 110 ? Theme::b1 : QColor(Qt::white), width() / 2);
    box(m_overlay.title, Theme::font(12, QFont::DemiBold), Qt::AlignHCenter | Qt::AlignBottom, QColor(0, 0, 0, 209), Qt::white, width() - 40);
    if (!m_overlay.message.isEmpty()) {
        const QFont big = Theme::font(width() > 500 ? 20 : 14, QFont::Bold, 0.8), small = Theme::font(11);
        const int w = qMin(width() - 24, qMax(260, qMax(QFontMetrics(big).horizontalAdvance(m_overlay.message),
                                                      QFontMetrics(small).horizontalAdvance(m_overlay.detail)) + 40));
        const int h = 24 + QFontMetrics(big).height() + (m_overlay.detail.isEmpty() ? 0 : 18) + (m_overlay.progress >= 0 ? 14 : 0);
        const QRect r((width() - w) / 2, (height() - h) / 2, w, h);
        p.fillRect(r, QColor(0, 0, 0, 200));
        int y = r.top() + 10;
        p.setFont(big);
        p.setPen(m_overlay.progress >= 0 ? Theme::amber : Theme::white);
        p.drawText(QRect(r.left(), y, w, QFontMetrics(big).height()), Qt::AlignCenter, m_overlay.message);
        y += QFontMetrics(big).height() + 2;
        if (!m_overlay.detail.isEmpty()) {
            p.setFont(small);
            p.setPen(Theme::t1);
            p.drawText(QRect(r.left() + 8, y, w - 16, 18), Qt::AlignCenter, QFontMetrics(small).elidedText(m_overlay.detail, Qt::ElideMiddle, w - 16));
            y += 18;
        }
        if (m_overlay.progress >= 0) {
            const QRect bar(r.left() + 20, y + 5, w - 40, 6);
            p.fillRect(bar, QColor(0x33, 0x33, 0x33));
            p.fillRect(QRect(bar.left(), bar.top(), int(bar.width() * qBound(0.0, m_overlay.progress, 1.0)), bar.height()), Theme::amber);
        }
    }
    if (m_overlay.frame.isValid()) {
        p.setPen(QPen(m_overlay.frame, 3));
        p.setBrush(Qt::NoBrush);
        p.drawRect(rect().adjusted(1, 1, -2, -2));
    }
}

// ---------------------------------------------------------------- Timeline
Timeline::Timeline(QWidget* parent) : QWidget(parent) {
    setFixedHeight(46);
    setCursor(Qt::PointingHandCursor);
}

QString Timeline::timecode(qint64 us, double fps) {
    if (us < 0) us = 0;
    if (fps < 1) fps = 25;
    const int base = int(std::lround(fps));
    const qint64 frames = qint64((double(us) + 500.0) * fps / 1e6);
    const qint64 secs = frames / qMax(1, base);
    const QChar z = QLatin1Char('0');
    return QStringLiteral("%1:%2:%3:%4").arg(secs / 3600, 2, 10, z).arg(secs / 60 % 60, 2, 10, z).arg(secs % 60, 2, 10, z)
        .arg(frames % qMax(1, base), base > 99 ? 3 : 2, 10, z);
}

void Timeline::setData(const Data& d) {
    if (d == m_d) return;
    const bool moved = d.posUs != m_d.posUs;
    m_d = d;
    if (m_zoomLength > 0 && moved) {       // okno przyblizenia idzie za pozycja
        if (m_d.posUs < m_zoomStart || m_d.posUs > m_zoomStart + m_zoomLength) m_zoomStart = m_d.posUs - m_zoomLength / 2;
    }
    update();
}

bool Timeline::event(QEvent* e) {
    if (e->type() == QEvent::ToolTip) {
        auto* help = static_cast<QHelpEvent*>(e);
        for (const auto& [us, name] : m_d.flags)
            if (std::abs(xAt(us) - help->pos().x()) <= 5) {
                QToolTip::showText(help->globalPos(), name, this);
                return true;
            }
    }
    return QWidget::event(e);
}

void Timeline::resetZoom() {
    m_zoomLength = 0;
    update();
}

void Timeline::window(qint64& from, qint64& to) const {
    from = m_d.startUs;
    to = qMax(m_d.endUs, from + 1000000);
    if (m_zoomLength > 0 && m_zoomLength < to - from) {
        from = qBound(from, m_zoomStart, to - m_zoomLength);
        to = from + m_zoomLength;
    }
}

qint64 Timeline::timeAt(double x) const {
    qint64 from, to;
    window(from, to);
    return from + qint64(qBound(0.0, (x - 10.0) / qMax(1, width() - 20), 1.0) * double(to - from));
}

double Timeline::xAt(qint64 us) const {
    qint64 from, to;
    window(from, to);
    return 10.0 + double(us - from) / double(to - from) * (width() - 20);
}

void Timeline::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), Theme::bar);
    const QRectF track(10, 8, width() - 20, 20);
    p.fillRect(track, QColor(0x11, 0x11, 0x11));
    qint64 from, to;
    window(from, to);
    p.save();
    p.setClipRect(track);
    auto span = [&](qint64 a, qint64 b, double top, double h, const QColor& c) {
        if (b <= a) return;
        p.fillRect(QRectF(xAt(a), top, qMax(1.0, xAt(b) - xAt(a)), h), c);
    };
    span(m_d.startUs, qMin(m_d.availableUs, m_d.endUs), track.top(), track.height(), QColor(0x45, 0x45, 0x45));
    if (m_d.bufferUs > 0) {        // koncowka rosnacego pliku trzymana jako bufor
        const qint64 a = qMax(m_d.startUs, m_d.availableUs - m_d.bufferUs);
        span(a, m_d.availableUs, track.top(), track.height(), QColor(0xf2, 0xa5, 0x16, 90));
        span(m_d.availableUs - qMax<qint64>(1, (to - from) / 400), m_d.availableUs, track.top(), track.height(), Theme::red);
    }
    for (const Mark& m : m_d.marks)
        span(m.inUs, m.outUs, track.bottom() - 5, 5, m.current ? Theme::green : QColor(0x1f, 0xae, 0x52, 150));
    if (m_d.aUs >= 0 && m_d.bUs > m_d.aUs) span(m_d.aUs, m_d.bUs, track.top(), track.height() - 6, QColor(0x1f, 0x6f, 0xd6, 130));
    p.restore();
    // znaczniki A i B
    p.setFont(Theme::font(9, QFont::Bold));
    for (const auto& [us, letter] : {std::pair{m_d.aUs, "A"}, std::pair{m_d.bUs, "B"}}) {
        if (us < 0 || us < from || us > to) continue;
        const double x = xAt(us);
        p.fillRect(QRectF(x - 1, track.top() - 1, 2, track.height() + 2), Theme::blue.lighter(140));
        const QRectF flag(letter[0] == 'A' ? x : x - 11, 0, 11, 10);
        p.fillRect(flag, Theme::blue);
        p.setPen(Qt::white);
        p.drawText(flag, Qt::AlignCenter, QLatin1String(letter));
    }
    // markery nagrania: zolta kreska z trojkatem u gory
    for (const auto& [us, name] : m_d.flags) {
        if (us < from || us > to) continue;
        const double x = xAt(us);
        p.fillRect(QRectF(x - 0.5, track.top(), 1.5, track.height()), QColor(0xff, 0xd8, 0x3d));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0xff, 0xd8, 0x3d));
        p.drawPolygon(QPolygonF() << QPointF(x - 4, track.top() - 6) << QPointF(x + 4, track.top() - 6) << QPointF(x, track.top() + 1));
    }
    // podzialka czasu
    const double seconds = double(to - from) / 1e6;
    double step = 1;
    for (double s : {1.0, 2.0, 5.0, 10.0, 15.0, 30.0, 60.0, 120.0, 300.0, 600.0, 900.0, 1800.0, 3600.0, 7200.0}) {
        step = s;
        if (seconds / s <= (width() - 20) / 70.0) break;
    }
    p.setFont(Theme::font(9));
    p.setPen(Theme::t3);
    const double firstTick = std::ceil((double(from - m_d.startUs) / 1e6) / step) * step;
    for (double s = firstTick; s <= double(to - m_d.startUs) / 1e6 + 0.001; s += step) {
        const double x = xAt(m_d.startUs + qint64(s * 1e6));
        p.fillRect(QRectF(x, track.bottom() + 1, 1, 3), Theme::t3);
        const int total = int(s);
        const QString text = total >= 3600 ? QStringLiteral("%1:%2:%3").arg(total / 3600).arg(total / 60 % 60, 2, 10, QLatin1Char('0'))
                                                 .arg(total % 60, 2, 10, QLatin1Char('0'))
                                           : QStringLiteral("%1:%2").arg(total / 60).arg(total % 60, 2, 10, QLatin1Char('0'));
        const int w = p.fontMetrics().horizontalAdvance(text);
        p.drawText(QPointF(qBound(2.0, x - w / 2.0, width() - w - 2.0), track.bottom() + 14), text);
    }
    if (m_zoomLength > 0) {
        p.setPen(Theme::orange);
        p.drawText(QRectF(track.right() - 90, track.top(), 86, track.height()), Qt::AlignRight | Qt::AlignVCenter,
                   QStringLiteral("zoom %1×").arg(double(qMax<qint64>(1, m_d.endUs - m_d.startUs)) / double(to - from), 0, 'f', 1));
    }
    // pozycja
    if (m_d.posUs >= from - 1 && m_d.posUs <= to + 1 && m_d.endUs > m_d.startUs) {
        const double x = xAt(m_d.posUs);
        p.fillRect(QRectF(x - 1, track.top() - 3, 2, track.height() + 6), Theme::white);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(Theme::white);
        p.drawPolygon(QPolygonF{QPointF(x - 5, track.top() - 7), QPointF(x + 5, track.top() - 7), QPointF(x, track.top() - 1)});
    }
}

void Timeline::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton && m_d.endUs > m_d.startUs) emit seek(timeAt(e->position().x()));
}
void Timeline::mouseMoveEvent(QMouseEvent* e) {
    if ((e->buttons() & Qt::LeftButton) && m_d.endUs > m_d.startUs) emit seek(timeAt(e->position().x()));
}
void Timeline::mouseDoubleClickEvent(QMouseEvent* e) {
    if (e->button() == Qt::RightButton) resetZoom();
}

void Timeline::wheelEvent(QWheelEvent* e) {
    const qint64 full = m_d.endUs - m_d.startUs;
    if (full <= 2000000) return;
    qint64 from, to;
    window(from, to);
    const qint64 under = timeAt(e->position().x());
    const double k = e->angleDelta().y() > 0 ? 0.7 : 1.0 / 0.7;
    const qint64 length = qint64(double(to - from) * k);
    if (length >= full) m_zoomLength = 0;
    else {
        m_zoomLength = qMax<qint64>(2000000, length);
        m_zoomStart = under - qint64(double(under - from) / double(to - from) * double(m_zoomLength));
    }
    update();
    e->accept();
}

// ---------------------------------------------------------------- SpeedSlider
SpeedSlider::SpeedSlider(QWidget* parent) : QSlider(Qt::Horizontal, parent) {
    setRange(0, 200);
    setValue(100);
    setPageStep(10);
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);
    connect(this, &QSlider::valueChanged, this, [this](int v) {
        if (qAbs(v - 100) <= 3 && v != 100 && isSliderDown()) { v = 100; }
        emit speedChosen(v / 100.0);
    });
}

void SpeedSlider::showSpeed(double speed) {
    if (isSliderDown()) return;
    const QSignalBlocker block(this);
    setValue(int(std::lround(speed * 100)));
}

// klik w dowolne miejsce suwaka ustawia od razu te wartosc i pozwala ciagnac
void SpeedSlider::mousePressEvent(QMouseEvent* e) {
    if (e->button() == Qt::LeftButton) {
        QStyleOptionSlider opt;
        initStyleOption(&opt);
        const QRect handle = style()->subControlRect(QStyle::CC_Slider, &opt, QStyle::SC_SliderHandle, this);
        if (!handle.contains(e->position().toPoint())) {
            const int span = qMax(1, width() - handle.width());
            setSliderPosition(QStyle::sliderValueFromPosition(minimum(), maximum(), int(e->position().x()) - handle.width() / 2, span));
        }
    }
    QSlider::mousePressEvent(e);
}

void SpeedSlider::mouseDoubleClickEvent(QMouseEvent*) { setValue(100); }

// ---------------------------------------------------------------- PhonesButton
PhonesButton::PhonesButton(QWidget* parent) : QAbstractButton(parent) {
    setCheckable(true);
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);
    setFixedSize(28, 22);
}

void PhonesButton::paintEvent(QPaintEvent*) {
    QPainter p(this);
    Theme::paintHeadphones(p, QRectF(rect()).adjusted(1, 1, -1, -1), isChecked());
}
