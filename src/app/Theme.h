#pragma once
#include <QColor>
#include <QFont>
#include <QPainter>
#include <QString>

// Kolory i typografia jak w ISO Recorderze - jedno zrodlo prawdy dla wygladu.
namespace Theme {
inline const QColor bg{0x1f, 0x1f, 0x1f}, bar{0x26, 0x26, 0x26}, panel{0x2a, 0x2a, 0x2a}, sec{0x23, 0x23, 0x23},
    field{0x1a, 0x1a, 0x1a}, b1{0x15, 0x15, 0x15}, t1{0xd6, 0xd6, 0xd6}, t2{0x9d, 0x9d, 0x9d}, t3{0x6e, 0x6e, 0x6e},
    red{0xe0, 0x24, 0x2b}, amber{0xf2, 0xa5, 0x16}, green{0x1f, 0xae, 0x52}, orange{0xe8, 0x84, 0x2a},
    white{0xf0, 0xf0, 0xf0}, idle{0x3c, 0x3c, 0x3c}, blue{0x1f, 0x6f, 0xd6};

inline QFont font(int px, QFont::Weight weight = QFont::Normal, qreal spacing = 0) {
    QFont f;
    f.setFamilies({QStringLiteral("Open Sans"), QStringLiteral("Segoe UI")});
    f.setPixelSize(px);
    f.setWeight(weight);
    if (spacing != 0) f.setLetterSpacing(QFont::AbsoluteSpacing, spacing);
    return f;
}

// Ikona sluchawek (odsluch): wlaczona - pomaranczowa, wylaczona - ciemna z jasnym rysunkiem.
inline void paintHeadphones(QPainter& p, const QRectF& r, bool on) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(on ? orange : QColor(0, 0, 0, 178));
    p.drawRoundedRect(r, 3, 3);
    const QColor fg = on ? QColor(0x14, 0x0a, 0x00) : QColor(0xd6, 0xd6, 0xd6);
    const double w = r.width(), h = r.height();
    const QRectF band(r.left() + w * 0.24, r.top() + h * 0.20, w * 0.52, h * 0.80);
    p.setPen(QPen(fg, qMax(1.4, h / 9.0)));
    p.setBrush(Qt::NoBrush);
    p.drawArc(band, 0, 180 * 16);
    p.setPen(Qt::NoPen);
    p.setBrush(fg);
    const double cupW = qMax(3.0, w * 0.18), cupH = h * 0.36, cupY = r.top() + h * 0.50;
    p.drawRoundedRect(QRectF(band.left() - cupW / 2, cupY, cupW, cupH), 1.5, 1.5);
    p.drawRoundedRect(QRectF(band.right() - cupW / 2, cupY, cupW, cupH), 1.5, 1.5);
    p.restore();
}

inline QString styleSheet(const QString& arrow = {}) {
    return QStringLiteral(R"(
QWidget { background:#1f1f1f; color:#d6d6d6; font-family:"Open Sans","Segoe UI"; font-size:12px; }
QToolTip { background:#141414; color:#d6d6d6; border:1px solid #3b3b3b; }
#header { background:#262626; border-bottom:1px solid #151515; }
#cell { background:#262626; border-right:1px solid #151515; }
#cell QLabel { background:transparent; }
QLabel#cap { font-size:10px; font-weight:700; color:#6e6e6e; }
QLabel#proj { font-size:14px; font-weight:600; }
QLabel#tc { font-size:34px; color:#f0f0f0; }
QLabel#tcSmall { font-size:22px; }
QLabel#big { font-size:18px; color:#f0f0f0; }
QLabel#dim { color:#9d9d9d; font-size:11px; }
QLabel#badge { font-weight:700; font-size:11px; padding:3px 8px; border-radius:2px; background:#3c3c3c; color:#d6d6d6; }
QLabel#badge[state="live"] { background:#e0242b; color:#fff; }
QLabel#badge[state="wait"] { background:#f2a516; color:#151515; }
QLabel#badge[state="play"] { background:#1fae52; color:#08160c; }
QProgressBar { background:#111; border:1px solid #0c0c0c; max-height:5px; min-height:5px; }
QProgressBar::chunk { background:#8a8a8a; }
QProgressBar[state="wait"]::chunk { background:#f2a516; }
#side, #side QWidget { background:#262626; }
#side QLabel#ph { font-weight:700; border-bottom:1px solid #151515; }
#side { border-right:1px solid #151515; }
#right { border-left:1px solid #151515; }
QLabel#ph { background:#262626; font-weight:600; padding:0 12px; min-height:31px; max-height:31px; }
#phbar { background:#262626; border-bottom:1px solid #151515; }
#phbar QLabel { background:transparent; }
#bar, #bar QWidget { background:#262626; }
#bar { border-top:1px solid #151515; }
#bar QLabel { background:transparent; }
QPushButton#vb { background:#333; border:1px solid #151515; color:#9d9d9d; font-size:11px; font-weight:600;
                 min-height:22px; min-width:30px; padding:0 10px; border-radius:2px; }
QPushButton#vb:checked { background:#e8842a; color:#151515; }
QPushButton#vb:disabled { color:#555; }
QPushButton#vb::menu-indicator { image:none; }
#status { background:#161616; border-top:1px solid #000; }
#status QLabel { background:transparent; color:#9d9d9d; font-size:11px; }
QSlider { background:transparent; min-height:22px; }
QSlider::groove:horizontal { background:#111; border:1px solid #0c0c0c; height:5px; }
QSlider::sub-page:horizontal { background:#e8842a; }
QSlider::handle:horizontal { background:#d9d9d9; border:1px solid #121212; width:12px; margin:-8px 0; border-radius:2px; }
QListWidget { background:#1f1f1f; border:0; outline:0; }
QTreeWidget { background:#1a1a1a; border:0; border-top:1px solid #151515; outline:0; font-size:11px; }
QTreeWidget::item { padding:4px 2px; border-bottom:1px solid #262626; }
QTreeWidget::item:selected { background:#4a4a4a; color:#f0f0f0; }
QHeaderView::section { background:#262626; color:#9d9d9d; border:0; border-bottom:1px solid #151515; padding:5px 6px;
                       font-size:10px; font-weight:700; }
QMenu { background:#262626; border:1px solid #151515; padding:4px 0; }
QMenu::item { padding:5px 22px; background:transparent; }
QMenu::item:selected { background:#4a4a4a; }
QMenu::item:disabled { color:#6e6e6e; }
QMenu::separator { height:1px; background:#151515; margin:4px 0; }
QScrollBar:vertical { background:#0b0b0b; width:10px; }
QScrollBar::handle:vertical { background:#3b3b3b; min-height:30px; }
QScrollBar:horizontal { height:0; }
QScrollBar::add-line, QScrollBar::sub-line { height:0; }
QComboBox, QLineEdit, QAbstractSpinBox { background:#1a1a1a; border:1px solid #3a3a3a; border-radius:2px; padding:0 8px; min-height:22px; }
QComboBox::drop-down { border:0; width:18px; }
QComboBox::down-arrow { image:url(%ARROW%); width:9px; height:6px; margin-right:8px; }
QComboBox QAbstractItemView { background:#1a1a1a; border:1px solid #3a3a3a; selection-background-color:#4a4a4a; }
QDialog QPushButton { background:#3a3a3a; border:1px solid #151515; border-radius:2px; padding:4px 14px; }
QDialog QLabel#note { color:#6e6e6e; font-size:11px; }
QTableWidget { background:#1a1a1a; border:1px solid #3a3a3a; }
QTableWidget::item { padding:4px 10px; border-bottom:1px solid #262626; }
QTableWidget::item:selected { background:#4a4a4a; color:#f0f0f0; }
QScrollBar::add-page, QScrollBar::sub-page { background:none; }
)")
        .replace(QLatin1String("%ARROW%"), arrow);
}
}
