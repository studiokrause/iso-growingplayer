#include "MainWindow.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QStyle>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <cmath>
#include <cstdio>
#include <functional>

#include <windows.h>
#include <dwmapi.h>

#include "Dialogs.h"
#include "FileList.h"
#include "RemoteControl.h"
#include "Theme.h"
#include "core/Lang.h"

namespace {
constexpr double kLast[] = {1, 2, 3, 5, 10, 15, 30};

QLabel* label(const QString& text, const char* name = nullptr) {
    auto* l = new QLabel(text);
    if (name) l->setObjectName(QLatin1String(name));
    return l;
}

QWidget* box(const char* name, QLayout* layout, int h = 12, int v = 0) {
    auto* w = new QWidget;
    w->setObjectName(QLatin1String(name));
    w->setAttribute(Qt::WA_StyledBackground);
    layout->setContentsMargins(h, v, h, v);
    w->setLayout(layout);
    return w;
}

QHBoxLayout* row(int spacing = 4) {
    auto* h = new QHBoxLayout;
    h->setSpacing(spacing);
    return h;
}

QString seconds(double s) {
    return qAbs(s - std::round(s)) < 0.01 ? QString::number(int(std::round(s))) : QString::number(s, 'f', 1);
}

void setState(QLabel* l, const char* state) {
    if (l->property("state").toByteArray() == state) return;
    l->setProperty("state", QByteArray(state));
    l->style()->unpolish(l);
    l->style()->polish(l);
}

// Lista markerow z przeciaganiem wierszy.
class ClipTree : public QTreeWidget {
public:
    std::function<void(quint64 id, int to)> moved;
    ClipTree() {
        setRootIsDecorated(false);
        setSelectionMode(QAbstractItemView::SingleSelection);
        setDragDropMode(QAbstractItemView::InternalMove);
        setUniformRowHeights(true);
        setAllColumnsShowFocus(true);
        setFocusPolicy(Qt::ClickFocus);
    }

protected:
    void dropEvent(QDropEvent* e) override {
        QTreeWidgetItem* dragged = currentItem();
        QTreeWidgetItem* target = itemAt(e->position().toPoint());
        if (!dragged) return;
        const int from = indexOfTopLevelItem(dragged);
        int to = target ? indexOfTopLevelItem(target) : topLevelItemCount() - 1;
        if (target) {
            const bool below = e->position().y() > visualItemRect(target).center().y();
            if (below && to < from) ++to;
            if (!below && to > from) --to;
        }
        e->setDropAction(Qt::IgnoreAction);       // kolejnosc zmienia model playlisty, nie widok
        e->accept();
        if (moved && to != from) moved(dragged->data(0, Qt::UserRole).toULongLong(), to);
    }
};
}  // namespace

MainWindow::MainWindow(AppCore* core, QWidget* parent) : QMainWindow(parent), m_core(core) {
    setWindowTitle(QStringLiteral("ISO GrowingPlayer"));
    auto* central = new QWidget;
    auto* v = new QVBoxLayout(central);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);
    v->addWidget(buildHeader());
    auto* body = row(0);
    body->addWidget(buildSide());
    body->addWidget(buildPlayer(), 1);
    body->addWidget(buildPlaylist());
    v->addLayout(body, 1);
    v->addWidget(buildStatus());
    setCentralWidget(central);
    setMinimumSize(1280, 720);
    setAcceptDrops(true);

    connect(&m_core->library, &Library::changed, this, [this] { m_filesDirty = true; });
    connect(&m_core->playlist, &Playlist::changed, this, &MainWindow::refreshClips);
    connect(&m_core->runner, &PlaylistRunner::currentChanged, this, [this] {
        refreshClips();
        if (m_core->runner.current()) selectClip(m_core->runner.current());
    });
    connect(m_core, &AppCore::message, this, &MainWindow::notify);
    loadShortcuts();
    updateCustomButtons();
    refreshClips();
    connect(&m_timer, &QTimer::timeout, this, &MainWindow::refresh);
    m_timer.start(30);
    connect(&m_filesTimer, &QTimer::timeout, this, &MainWindow::refreshFiles);
    m_filesTimer.start(200);
    qApp->installEventFilter(this);
}

// ---------------------------------------------------------------- budowa okna
KeyButton* MainWindow::button(const QString& objectName, const QString& text, KeyButton::Glyph glyph, std::function<void()> action,
                              const QString& tip, bool compact) {
    auto* b = new KeyButton(text, glyph);
    b->setObjectName(objectName);
    if (compact) b->setCompact();
    b->setProperty("baseTip", tip);
    if (!tip.isEmpty()) b->setToolTip(tip);
    connect(b, &QAbstractButton::clicked, this, action);
    return b;
}

QWidget* MainWindow::buildHeader() {
    auto* h = row(0);
    auto cell = [h](QLayout* content, int width) {
        QWidget* c = box("cell", content, 16, 6);
        c->setFixedWidth(width);
        h->addWidget(c);
    };
    auto column = [](const QString& caption) {
        auto* v = new QVBoxLayout;
        v->setSpacing(2);
        v->addStretch();
        v->addWidget(label(caption.toUpper(), "cap"));
        return v;
    };

    auto* folder = column(T("Source folder"));
    auto* fr = row(8);
    m_folder = label(QString(), "proj");
    m_folder->setMinimumWidth(10);
    m_folder->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    fr->addWidget(m_folder, 1);
    auto* open = new QPushButton(T("Open…"));
    open->setObjectName(QStringLiteral("vb"));
    open->setProperty("role", "folder");
    open->setFocusPolicy(Qt::NoFocus);
    open->setToolTip(T("Choose the folder with recordings"));
    connect(open, &QPushButton::clicked, this, &MainWindow::chooseFolder);
    fr->addWidget(open);
    folder->addLayout(fr);
    folder->addStretch();
    cell(folder, 340);

    auto* pos = column(T("Player — position"));
    auto* pr = row(12);
    m_tc = label(QStringLiteral("00:00:00:00"), "tc");
    m_tc->setMinimumWidth(QFontMetrics(Theme::font(34)).horizontalAdvance(QStringLiteral("00:00:00:00")) + 4);
    m_badge = label(QStringLiteral("—"), "badge");
    pr->addWidget(m_tc);
    pr->addWidget(m_badge);
    pr->addStretch();
    pos->addLayout(pr);
    pos->addStretch();
    cell(pos, 340);

    auto* tod = column(T("Time of day"));
    m_tod = label(QStringLiteral("--:--:--:--"), "tcSmall");
    m_todDate = label(QString(), "dim");
    tod->addWidget(m_tod);
    tod->addWidget(m_todDate);
    tod->addStretch();
    cell(tod, 190);

    auto* buf = column(T("Live buffer"));
    m_buffer = label(QStringLiteral("—"), "big");
    m_bufferBar = new QProgressBar;
    m_bufferBar->setRange(0, 1000);
    m_bufferBar->setTextVisible(false);
    buf->addWidget(m_buffer);
    buf->addSpacing(3);
    buf->addWidget(m_bufferBar);
    buf->addStretch();
    cell(buf, 220);

    auto* rem = column(T("Playlist — remaining"));
    m_remain = label(QStringLiteral("00:00:00"), "tcSmall");
    m_clipName = label(QString(), "dim");
    m_clipName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    rem->addWidget(m_remain);
    rem->addWidget(m_clipName);
    rem->addStretch();
    cell(rem, 260);

    h->addStretch(1);
    auto* menuBtn = new QPushButton(QStringLiteral("☰"));
    menuBtn->setObjectName(QStringLiteral("vb"));
    menuBtn->setFocusPolicy(Qt::NoFocus);
    auto* menu = new QMenu(menuBtn);
    menu->addAction(T("Choose folder…"), this, &MainWindow::chooseFolder);
    menu->addAction(T("Add files…"), this, &MainWindow::chooseFiles);
    menu->addSeparator();
    menu->addAction(T("Load playlist…"), this, [this] { loadPlaylist(); });
    menu->addAction(T("Save playlist…"), this, [this] { savePlaylist(); });
    menu->addSeparator();
    QMenu* langMenu = menu->addMenu(T("Language") + (Lang::current() == QLatin1String("en") ? QString() : QStringLiteral(" / Language")));
    for (const Lang::Info& li : Lang::available()) {
        const QString code = QLatin1String(li.code);
        QAction* a = langMenu->addAction(QString::fromUtf8(li.name), this, [this, code] { emit languageRequested(code); });
        a->setCheckable(true);
        a->setChecked(code == Lang::current());
    }
    menu->addAction(T("Settings…"), this, [this] { showSettings(); });
    menu->addAction(T("Remote control (OSC, MIDI)…"), this, [this] { showSettings(Dialogs::Section::Remote); });
    menu->addAction(T("Keyboard shortcuts…"), this, [this] { showSettings(Dialogs::Section::Keys); });
    menu->addSeparator();
    menu->addAction(T("About"), this, &MainWindow::showAbout);
    menuBtn->setMenu(menu);
    auto* hm = row(0);
    hm->addWidget(menuBtn);
    h->addWidget(box("cell", hm, 14));

    QWidget* header = box("header", h, 0);
    header->setFixedHeight(76);
    return header;
}

QWidget* MainWindow::buildSide() {
    auto* v = new QVBoxLayout;
    v->setSpacing(0);
    auto* head = row(8);
    auto* heading = label(T("Recordings"));
    heading->setStyleSheet(QStringLiteral("font-weight:700;"));
    head->addWidget(heading, 1);
    auto* addButton = new QPushButton(T("Add files…"));
    addButton->setObjectName(QStringLiteral("vb"));
    addButton->setProperty("role", QStringLiteral("addfiles"));
    addButton->setProperty("baseTip", T("Add single video files from disk to the list (or drop them on the window)"));
    addButton->setFocusPolicy(Qt::NoFocus);
    connect(addButton, &QPushButton::clicked, this, &MainWindow::chooseFiles);
    m_addFiles = addButton;
    head->addWidget(addButton);
    QWidget* headBar = box("phbar", head, 12);
    headBar->setFixedHeight(32);
    v->addWidget(headBar);
    m_files = new FileList(&m_core->thumbnails);
    connect(m_files, &FileList::removeRequested, this, [this](const QString& path) { m_core->removeFile(path); });
    connect(&m_core->thumbnails, &Thumbnailer::ready, this, [this] { m_filesDirty = true; });
    connect(m_files, &FileList::openRequested, this,
            [this](const QString& path, bool growing) { openFile(path, growing, m_core->settings.autoPlayFiles); });
    v->addWidget(m_files, 1);
    auto* foot = row();
    foot->addWidget(autoPlayBox("autoPlayFiles", &Settings::autoPlayFiles,
                                T("A double-clicked recording starts playing at once; switched off, it only opens and waits for PLAY.")));
    foot->addStretch();
    v->addWidget(box("bar", foot, 12, 5));
    QWidget* w = box("side", v, 0);
    w->setFixedWidth(340);
    return w;
}

QWidget* MainWindow::deckTitle(int index, const QString& name) {
    Deck& d = m_decks[size_t(index)];
    auto* h = row(8);
    auto* n = label(name);
    n->setFont(Theme::font(12, QFont::Bold, 0.6));
    n->setStyleSheet(QStringLiteral("font-weight:700; color:%1;").arg((index ? Theme::green : Theme::orange).name()));
    h->addWidget(n);
    d.title = label(QString(), "dim");
    d.title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    h->addWidget(d.title, 1);
    d.phones = new PhonesButton;
    d.phones->setObjectName(QStringLiteral("phones%1").arg(index));
    d.phones->setProperty("baseTip", T("Listen to this player"));
    d.phones->setToolTip(T("Listen to this player"));
    connect(d.phones, &QAbstractButton::clicked, this, [this, index](bool on) { m_core->setMonitor(on ? index : -1); });
    h->addWidget(d.phones);
    d.ndi = new QPushButton(QStringLiteral("NDI"));
    d.ndi->setObjectName(QStringLiteral("vb"));
    d.ndi->setProperty("role", QStringLiteral("ndi%1").arg(index));
    d.ndi->setCheckable(true);
    d.ndi->setFocusPolicy(Qt::NoFocus);
    connect(d.ndi, &QPushButton::clicked, this, [this, index](bool on) { m_core->setNdi(index, on); });
    h->addWidget(d.ndi);
    QWidget* w = box("phbar", h, 12);
    w->setFixedHeight(32);
    return w;
}

QWidget* MainWindow::speedRow(int index, bool presets) {
    Deck& d = m_decks[size_t(index)];
    auto* h = row(6);
    h->addWidget(label(T("Speed").toUpper(), "cap"));
    d.speed = new SpeedSlider;
    d.speed->setObjectName(QStringLiteral("speed%1").arg(index));
    d.speed->setToolTip(T("Drag to 0% to stop; double-click for 100%"));
    connect(d.speed, &SpeedSlider::speedChosen, this, [this, index](double s) { setDeckSpeed(index, s); });
    h->addWidget(d.speed, 1);
    d.speedText = label(QStringLiteral("100%"), "big");
    d.speedText->setFixedWidth(52);
    d.speedText->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    h->addWidget(d.speedText);
    const QList<int> values = presets ? QList<int>{0, 25, 33, 50, 100, 150, 200} : QList<int>{25, 50, 100};
    for (int value : values) {
        KeyButton* b = button(QStringLiteral("speed%1_%2").arg(index).arg(value), QStringLiteral("%1%").arg(value), KeyButton::None,
                              [this, index, value] { setDeckSpeed(index, value / 100.0); }, {}, true);
        b->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        h->addWidget(b);
    }
    return box("bar", h, 10, 4);
}

QWidget* MainWindow::buildPlayer() {
    Deck& d = m_decks[AppCore::kPlayer];
    auto* v = new QVBoxLayout;
    v->setSpacing(0);
    v->addWidget(deckTitle(AppCore::kPlayer, T("PLAYER")));
    d.view = new VideoView;
    connect(d.view, &VideoView::pixelSizeChanged, this, [this](const QSize& s) { m_core->player.setPreviewSize(s); });
    connect(d.view, &VideoView::clicked, this, [this] { m_core->player.toggle(); });
    v->addWidget(d.view, 1);
    d.line = new Timeline;
    d.line->setObjectName(QStringLiteral("timeline0"));
    d.line->setToolTip(T("Click or drag to seek · mouse wheel zooms · right double-click shows everything"));
    connect(d.line, &Timeline::seek, this, [this](qint64 us) { m_core->player.seek(us); });
    v->addWidget(d.line);

    auto* times = row(0);
    m_playerTimes = label(QString(), "dim");
    m_playerTimes->setAlignment(Qt::AlignCenter);
    times->addWidget(m_playerTimes, 1);
    QWidget* tw = box("bar", times, 10);
    tw->setFixedHeight(22);
    v->addWidget(tw);

    auto* t = row();
    Player& p = m_core->player;
    t->addWidget(button(QStringLiteral("home"), T("START"), KeyButton::ToStart, [&p] { p.seek(0); }));
    t->addWidget(button(QStringLiteral("back5"), QStringLiteral("−5 s"), KeyButton::Prev, [&p] { p.jump(-5); }));
    t->addWidget(button(QStringLiteral("back1"), QStringLiteral("−1 s"), KeyButton::Prev, [&p] { p.jump(-1); }));
    t->addWidget(button(QStringLiteral("stepback"), QStringLiteral("−1 F"), KeyButton::StepBack, [&p] { p.step(-1); }));
    d.play = button(QStringLiteral("play"), T("PLAY"), KeyButton::Play, [&p] { p.toggle(); });
    d.play->setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::Fixed);
    d.play->setMinimumWidth(110);
    t->addWidget(d.play);
    t->addWidget(button(QStringLiteral("stepfwd"), QStringLiteral("+1 F"), KeyButton::StepForward, [&p] { p.step(1); }));
    t->addWidget(button(QStringLiteral("fwd1"), QStringLiteral("+1 s"), KeyButton::Next, [&p] { p.jump(1); }));
    t->addWidget(button(QStringLiteral("fwd5"), QStringLiteral("+5 s"), KeyButton::Next, [&p] { p.jump(5); }));
    t->addWidget(button(QStringLiteral("end"), T("END"), KeyButton::ToEnd, [this] { command(QStringLiteral("end")); }));
    m_live = button(QStringLiteral("live"), T("LIVE"), KeyButton::Dot, [&p] { p.goLive(); });
    m_live->setColor(Theme::red);
    m_live->setMinimumWidth(80);
    t->addWidget(m_live);
    v->addWidget(box("bar", t, 10, 5));
    v->addWidget(speedRow(AppCore::kPlayer, true));

    auto* ab = row();
    ab->addWidget(button(QStringLiteral("seta"), T("SET A"), KeyButton::None, [this] { setA(); }, {}, true));
    ab->addWidget(button(QStringLiteral("setb"), T("SET B"), KeyButton::None, [this] { setB(); }, {}, true));
    ab->addWidget(button(QStringLiteral("clearab"), T("CLEAR"), KeyButton::None, [this] { clearPoints(); }, {}, true));
    ab->addWidget(button(QStringLiteral("playab"), T("PLAY A–B"), KeyButton::None, [this] { playPoints(); }, {}, true));
    m_loopAB = button(QStringLiteral("loop"), T("REPEAT"), KeyButton::None, [this] { toggleLoop(); }, {}, true);
    ab->addWidget(m_loopAB);
    KeyButton* add = button(QStringLiteral("addab"), T("ADD TO PLAYLIST"), KeyButton::None, [this] { addPoints(); }, {}, true);
    add->setColor(Theme::green);
    ab->addWidget(add);
    ab->addSpacing(8);
    ab->addWidget(button(QStringLiteral("recprev"), QStringLiteral("‹ REC"), KeyButton::None, [this] { recorderMarker(QStringLiteral("prev")); },
                         T("Previous recorder marker"), true));
    ab->addWidget(button(QStringLiteral("recnext"), QStringLiteral("REC ›"), KeyButton::None, [this] { recorderMarker(QStringLiteral("next")); },
                         T("Next recorder marker"), true));
    ab->addWidget(button(QStringLiteral("recadd"), QStringLiteral("+ REC"), KeyButton::None, [this] { recorderMarker(QStringLiteral("add")); },
                         T("Add the recorder marker to the playlist"), true));
    m_pointsText = label(QString(), "dim");
    m_pointsText->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_pointsText->setMinimumWidth(170);
    ab->addSpacing(6);
    ab->addWidget(m_pointsText);
    v->addWidget(box("bar", ab, 10, 5));

    auto* m = row();
    m->addWidget(label(T("Mark last").toUpper(), "cap"));
    m->addSpacing(4);
    m_from = button(QStringLiteral("from"), T("FROM PLAYHEAD"), KeyButton::None, [this] {
        m_core->settings.markFromLive = !m_core->settings.markFromLive;
        m_core->settings.save();
    }, T("What “the last N seconds” ends at: the playhead or the live end of the recording"), true);
    m_from->setMinimumHeight(30);
    m->addWidget(m_from);
    m->addSpacing(6);
    for (double s : kLast) {
        KeyButton* b = button(QStringLiteral("last%1").arg(int(s)), QStringLiteral("%1 s").arg(int(s)), KeyButton::None,
                              [this, s] { markLast(s); }, {}, true);
        b->setCompact(30);
        m->addWidget(b);
    }
    m->addSpacing(8);
    for (int i = 0; i < 4; ++i) {
        KeyButton* b = button(QStringLiteral("custom%1").arg(i + 1), QStringLiteral("C%1").arg(i + 1), KeyButton::None,
                              [this, i] { markLast(m_core->settings.custom[size_t(i)]); }, T("Right-click to change the length"), true);
        b->setCompact(30);
        b->setColor(Theme::orange.darker(115));
        connect(b, &KeyButton::rightClicked, this, [this, i] { editCustom(i); });
        m_custom.append(b);
        m->addWidget(b);
    }
    m_from->setCompact(30);
    v->addWidget(box("bar", m, 10, 7));

    auto* w = new QWidget;
    v->setContentsMargins(0, 0, 0, 0);
    w->setLayout(v);
    return w;
}

QWidget* MainWindow::buildPlaylist() {
    Deck& d = m_decks[AppCore::kPlaylist];
    auto* v = new QVBoxLayout;
    v->setSpacing(0);
    v->addWidget(deckTitle(AppCore::kPlaylist, T("PLAYLIST PLAYER")));
    d.view = new VideoView;
    d.view->setFixedHeight(247);
    connect(d.view, &VideoView::pixelSizeChanged, this, [this](const QSize& s) { m_core->playlistPlayer.setPreviewSize(s); });
    v->addWidget(d.view);
    d.line = new Timeline;
    d.line->setObjectName(QStringLiteral("timeline1"));
    connect(d.line, &Timeline::seek, this, [this](qint64 us) { m_core->playlistPlayer.seek(us); });
    v->addWidget(d.line);
    auto* times = row(0);
    m_listTimes = label(QString(), "dim");
    m_listTimes->setAlignment(Qt::AlignCenter);
    times->addWidget(m_listTimes, 1);
    QWidget* tw = box("bar", times, 10);
    tw->setFixedHeight(22);
    v->addWidget(tw);

    PlaylistRunner& r = m_core->runner;
    auto* t = row();
    t->addWidget(button(QStringLiteral("plprev"), T("PREV"), KeyButton::Prev, [&r] { r.previous(); }));
    d.play = button(QStringLiteral("plplay"), T("PLAY"), KeyButton::Play, [this] { m_core->runner.toggle(selectedClip()); });
    d.play->setColor(Theme::green);
    t->addWidget(d.play);
    t->addWidget(button(QStringLiteral("plstop"), T("STOP"), KeyButton::Square, [&r] { r.stop(); }));
    t->addWidget(button(QStringLiteral("plnext"), T("NEXT"), KeyButton::Next, [&r] { r.next(); }));
    m_autoNext = button(QStringLiteral("plauto"), T("AUTO\nNEXT"), KeyButton::None, [this] {
        m_core->settings.autoNext = !m_core->runner.autoNext();
        m_core->runner.setAutoNext(m_core->settings.autoNext);
        m_core->settings.save();
    }, T("Continue with the next marker without a break"));
    m_loopList = button(QStringLiteral("plloop"), T("LOOP\nLIST"), KeyButton::None, [this] {
        m_core->settings.loopList = !m_core->runner.loopList();
        m_core->runner.setLoopList(m_core->settings.loopList);
        m_core->settings.save();
    }, T("After the last marker start again from the first"));
    t->addWidget(m_autoNext);
    t->addWidget(m_loopList);
    v->addWidget(box("bar", t, 8, 5));
    v->addWidget(speedRow(AppCore::kPlaylist, false));

    auto* tree = new ClipTree;
    m_clips = tree;
    m_clips->setObjectName(QStringLiteral("clips"));
    m_clips->setHeaderLabels({QStringLiteral("#"), T("Marker"), T("Time"), T("Length"), T("Speed")});
    m_clips->header()->setStretchLastSection(false);
    m_clips->header()->setSectionResizeMode(QHeaderView::Fixed);
    m_clips->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_clips->setColumnWidth(0, 40);
    m_clips->setColumnWidth(2, 78);
    m_clips->setColumnWidth(3, 66);
    m_clips->setColumnWidth(4, 62);
    tree->moved = [this](quint64 id, int to) {
        m_core->playlist.move(m_core->playlist.indexOf(id), to);
        selectClip(id);
    };
    connect(m_clips, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
        m_core->runner.cue(item->data(0, Qt::UserRole).toULongLong(), m_core->settings.autoPlayList);
    });
    m_clips->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_clips, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        QTreeWidgetItem* item = m_clips->itemAt(at);
        if (!item) return;
        m_clips->setCurrentItem(item);
        const quint64 id = item->data(0, Qt::UserRole).toULongLong();
        const int i = m_core->playlist.indexOf(id);
        QMenu menu(this);
        menu.addAction(T("Cue in the playlist player"), this, [this, id] { m_core->runner.cue(id, false); });
        menu.addAction(T("Play now"), this, [this, id] { m_core->runner.cue(id, true); });
        menu.addAction(T("Show in player"), this, [this, id] { toPlayer(id); });
        menu.addSeparator();
        menu.addAction(T("Edit…"), this, [this, id] { editClip(id); });
        QMenu* speed = menu.addMenu(T("Speed"));
        for (int s : {25, 33, 50, 75, 100, 150, 200})
            speed->addAction(QStringLiteral("%1%").arg(s), this, [this, id, s] {
                if (const Clip* c = m_core->playlist.find(id)) {
                    Clip copy = *c;
                    copy.speed = s / 100.0;
                    m_core->playlist.update(copy);
                }
            });
        menu.addAction(T("Move up"), this, [this, id, i] { m_core->playlist.move(i, i - 1); selectClip(id); })->setEnabled(i > 0);
        menu.addAction(T("Move down"), this, [this, id, i] { m_core->playlist.move(i, i + 1); selectClip(id); })
            ->setEnabled(i + 1 < m_core->playlist.clips().size());
        menu.addSeparator();
        menu.addAction(T("Remove"), this, [this, id] { m_core->playlist.remove(id); });
        menu.exec(m_clips->viewport()->mapToGlobal(at));
    });
    v->addWidget(m_clips, 1);

    auto* total = row(0);
    m_listTotal = label(QString(), "dim");
    total->addWidget(m_listTotal);
    total->addStretch();
    total->addWidget(autoPlayBox("autoPlayList", &Settings::autoPlayList,
                                 T("A double-clicked marker starts playing at once; switched off, it is only cued and waits for PLAY.")));
    v->addWidget(box("bar", total, 10, 3));
    auto* b1 = row();
    b1->addWidget(button(QStringLiteral("plupdate"), T("SET FROM A–B"), KeyButton::None, [this] { updateClipFromPoints(); },
                         T("Replace the in and out points of the selected marker with A and B of the player"), true));
    b1->addWidget(button(QStringLiteral("pledit"), T("EDIT…"), KeyButton::None, [this] { editClip(selectedClip()); }, {}, true));
    b1->addWidget(button(QStringLiteral("plshow"), T("TO PLAYER"), KeyButton::None, [this] { toPlayer(selectedClip()); }, T("Show in player"), true));
    b1->addWidget(button(QStringLiteral("plremove"), T("REMOVE"), KeyButton::None, [this] { removeClip(); }, {}, true));
    v->addWidget(box("bar", b1, 8, 3));
    auto* b2 = row();
    b2->addWidget(button(QStringLiteral("plload"), T("LOAD…"), KeyButton::None, [this] { loadPlaylist(); }, {}, true));
    b2->addWidget(button(QStringLiteral("plsave"), T("SAVE…"), KeyButton::None, [this] { savePlaylist(); }, {}, true));
    b2->addWidget(button(QStringLiteral("plclear"), T("CLEAR LIST"), KeyButton::None, [this] { clearPlaylist(true); }, {}, true));
    v->addWidget(box("bar", b2, 8, 3));

    auto* w = new QWidget;
    w->setObjectName(QStringLiteral("right"));
    w->setAttribute(Qt::WA_StyledBackground);
    v->setContentsMargins(1, 0, 0, 0);
    w->setLayout(v);
    w->setFixedWidth(440);
    return w;
}

QCheckBox* MainWindow::autoPlayBox(const char* name, bool Settings::*option, const QString& tip) {
    auto* b = new QCheckBox(T("Auto play after double click"));
    b->setObjectName(QLatin1String(name));
    b->setProperty("baseTip", tip);
    b->setToolTip(tip);
    b->setFocusPolicy(Qt::NoFocus);     // spacja i strzalki dalej steruja odtwarzaczami
    b->setChecked(m_core->settings.*option);
    connect(b, &QCheckBox::toggled, this, [this, option](bool on) {
        m_core->settings.*option = on;
        m_core->settings.save();
    });
    return b;
}

QWidget* MainWindow::buildStatus() {
    auto* h = row(16);
    m_message = label(QString());
    m_message->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    m_counts = label(QString());
    h->addWidget(m_message, 1);
    h->addWidget(m_counts);
    QWidget* w = box("status", h, 12);
    w->setFixedHeight(22);
    return w;
}

// ---------------------------------------------------------------- odswiezanie
void MainWindow::notify(const QString& text) {
    m_message->setText(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")) + QStringLiteral("  ") + text);
}

void MainWindow::refreshDeck(int index, const PlayerStatus& s) {
    Deck& d = m_decks[size_t(index)];
    Player& player = m_core->at(index);
    d.view->setImage(player.frame());

    ClipInfo info;
    const bool known = !s.path.isEmpty() && m_core->library.clip(s.path, info);
    const QString file = s.path.isEmpty() ? QString() : QFileInfo(s.path).fileName();
    QString title = known && !info.channel.isEmpty() ? info.channel + QStringLiteral(" · ") + file : file;
    const Clip* clip = index == AppCore::kPlaylist ? m_core->playlist.find(s.cueId) : nullptr;
    if (clip) title = QStringLiteral("#%1  %2 · %3").arg(m_core->playlist.indexOf(clip->id) + 1).arg(clip->name, clip->channel.isEmpty() ? file : clip->channel);
    d.title->setText(title);

    VideoView::Overlay o;
    o.tag = index ? QStringLiteral("PLAYLIST") : QStringLiteral("PLAYER");
    o.title = index ? (clip ? title : QString()) : title;
    const bool playing = s.state == PlayerStatus::Playing && s.speed > 0;
    const QString percent = QStringLiteral("%1%").arg(int(std::lround(s.speed * 100)));
    if (s.state == PlayerStatus::Empty) {
        o.message = index ? T("Add markers, then press PLAY") : T("Double-click a recording to open it");
    } else if (s.state == PlayerStatus::Loading) {
        const double have = s.durationUs / 1e6;
        if (s.open && have < s.bufferNeed) {
            o.message = T("WAITING FOR BUFFER");
            o.detail = T("%1 of %2 s").arg(have, 0, 'f', 1).arg(s.bufferNeed, 0, 'f', 1);
            o.progress = have / s.bufferNeed;
        } else {
            o.message = T("Loading…");
            o.detail = file;
        }
    } else if (s.state == PlayerStatus::Waiting || (s.open && s.durationUs / 1e6 < s.bufferNeed)) {
        const double have = s.state == PlayerStatus::Waiting ? s.bufferHave : s.durationUs / 1e6;
        o.message = T("WAITING FOR BUFFER");
        o.detail = T("%1 of %2 s").arg(have, 0, 'f', 1).arg(s.bufferNeed, 0, 'f', 1);
        if (!s.flowing) o.detail += QStringLiteral(" · ") + T("no new data — recording paused or stopped");
        o.progress = have / s.bufferNeed;
    }
    if (s.missing) {
        o.message = T("The file is no longer there");
        o.detail = file;
        o.progress = -1;
    }
    switch (s.state) {
    case PlayerStatus::Playing:
        if (s.speed <= 0) { o.badge = T("STOP 0%"); o.badgeColor = Theme::idle; }
        else if (s.atLive && qAbs(s.speed - 1) < 0.001 && s.outUs < 0) { o.badge = QStringLiteral("LIVE"); o.badgeColor = Theme::red; }
        else { o.badge = QStringLiteral("▶ ") + percent; o.badgeColor = Theme::green; }
        break;
    case PlayerStatus::Waiting: o.badge = T("BUFFER"); o.badgeColor = Theme::amber; break;
    case PlayerStatus::Paused: o.badge = T("PAUSE"); break;
    case PlayerStatus::Ended: o.badge = T("END"); break;
    default: break;
    }
    if (index == AppCore::kPlaylist && playing) o.frame = Theme::red;
    d.view->setOverlay(o);

    Timeline::Data t;
    t.posUs = s.posUs;
    t.fps = s.fps > 1 ? s.fps : (known && info.fps > 1 ? info.fps : 25);
    if (s.state != PlayerStatus::Empty) {
        if (index == AppCore::kPlayer) {
            t.endUs = s.durationUs;
            t.availableUs = s.durationUs;
            t.bufferUs = s.open ? qint64(s.bufferNeed * 1e6) : 0;
            if (known)
                for (const Sidecar::Marker& m : info.markers) t.flags.append({qint64(m.atMs * 1000), m.name});
            const auto points = m_core->points.value(s.path);
            t.aUs = points.a;
            t.bUs = points.b;
            for (const Clip& c : m_core->playlist.clips())
                if (c.file.compare(s.path, Qt::CaseInsensitive) == 0) t.marks.append({c.inUs, c.outUs, c.id == m_core->runner.current()});
        } else {
            t.startUs = s.inUs;
            t.endUs = s.outUs >= 0 ? s.outUs : s.durationUs;
            t.availableUs = qMin(s.durationUs, t.endUs);
        }
    }
    d.line->setData(t);

    d.speed->showSpeed(s.speed);
    d.speedText->setText(QStringLiteral("%1%").arg(d.speed->isSliderDown() ? d.speed->value() : int(std::lround(s.speed * 100))));
    const bool running = (s.state == PlayerStatus::Playing && s.speed > 0) || s.state == PlayerStatus::Waiting ||
                         (s.state == PlayerStatus::Loading && s.wantsPlay);
    d.play->setGlyph(running ? KeyButton::Pause : KeyButton::Play);
    d.play->setLabel(running ? T("PAUSE") : T("PLAY"));
    d.play->setLit(index == AppCore::kPlaylist && running);
    d.ndi->setChecked(s.ndi);
    const QString ndiTip = (s.ndi ? T("NDI output “%1” — %2×%3, %4 fps").arg(m_core->settings.ndiName[index]).arg(s.outWidth).arg(s.outHeight)
                                        .arg(s.outFps, 0, 'f', qAbs(s.outFps - std::round(s.outFps)) < 0.01 ? 0 : 2)
                                  : T("Send this player to NDI")) +
                           shortcutLine(index ? "ndiPlaylist" : "ndiPlayer");
    if (d.ndi->toolTip() != ndiTip) d.ndi->setToolTip(ndiTip);
    d.phones->setChecked(m_core->settings.monitor == index);
}

void MainWindow::refresh() {
    ++m_ticks;
    for (int i = 0; i < 2; ++i) {
        m_status[size_t(i)] = m_core->at(i).status();
        refreshDeck(i, m_status[size_t(i)]);
    }
    const PlayerStatus& s = m_status[0];
    const bool empty = s.state == PlayerStatus::Empty;
    ClipInfo info;
    const bool known = !s.path.isEmpty() && m_core->library.clip(s.path, info);
    const double fps = s.fps > 1 ? s.fps : 25;
    m_tc->setText(Timeline::timecode(s.posUs, fps));
    const QDateTime wall = known && !empty ? info.wallTime(s.posUs) : QDateTime();
    m_tod->setText(wall.isValid() ? wall.toString(QStringLiteral("HH:mm:ss")) + QStringLiteral(":%1").arg(int(wall.time().msec() * fps / 1000), 2, 10, QLatin1Char('0'))
                                  : QStringLiteral("--:--:--:--"));
    m_todDate->setText(wall.isValid() ? wall.toString(QStringLiteral("yyyy-MM-dd")) + (info.startExact ? QString() : QStringLiteral("  ≈")) : QString());

    QString badge = QStringLiteral("—");
    const char* state = "";
    if (s.state == PlayerStatus::Waiting) { badge = T("BUFFER"); state = "wait"; }
    else if (s.state == PlayerStatus::Loading) { badge = T("BUFFER"); state = "wait"; }
    else if (s.state == PlayerStatus::Playing && s.atLive && qAbs(s.speed - 1) < 0.001 && s.outUs < 0) { badge = QStringLiteral("LIVE"); state = "live"; }
    else if (s.state == PlayerStatus::Playing && s.speed > 0) { badge = QStringLiteral("▶ %1%").arg(int(std::lround(s.speed * 100))); state = "play"; }
    else if (s.state == PlayerStatus::Playing) badge = QStringLiteral("0%");
    else if (s.state == PlayerStatus::Paused) badge = T("PAUSE");
    else if (s.state == PlayerStatus::Ended) badge = T("END");
    m_badge->setText(badge);
    setState(m_badge, state);

    if (!empty && s.open) {
        m_buffer->setText(s.state == PlayerStatus::Waiting || s.bufferHave < s.bufferNeed
                              ? T("%1 of %2 s").arg(s.bufferHave, 0, 'f', 1).arg(s.bufferNeed, 0, 'f', 1)
                              : T("%1 s behind the end").arg(s.bufferHave, 0, 'f', 1));
        m_bufferBar->setValue(int(qBound(0.0, s.bufferHave / qMax(0.1, s.bufferNeed), 1.0) * 1000));
    } else {
        m_buffer->setText(empty ? QStringLiteral("—") : T("file finished"));
        m_bufferBar->setValue(0);
    }
    const bool waiting = s.state == PlayerStatus::Waiting;
    if (m_bufferBar->property("state").toBool() != waiting) {
        m_bufferBar->setProperty("state", waiting ? QVariant(QByteArray("wait")) : QVariant(QByteArray("")));
        m_bufferBar->style()->unpolish(m_bufferBar);
        m_bufferBar->style()->polish(m_bufferBar);
    }
    m_live->setEnabled(!empty);
    m_live->setLit(badge == QLatin1String("LIVE"));

    m_playerTimes->setText(empty ? QString()
        : T("Position %1 · playable %2").arg(Timeline::timecode(s.posUs, fps), Timeline::timecode(s.durationUs, fps)) +
          (s.outUs >= 0 ? QStringLiteral(" · ") + T("playing A–B") : QString()) +
          (s.open ? QStringLiteral(" · ") + (s.flowing ? T("file is growing") : T("no new data")) : QString()));
    const auto points = m_core->points.value(s.path);
    QString ab;
    if (points.a >= 0) ab = QStringLiteral("A %1").arg(Timeline::timecode(points.a, fps));
    if (points.b >= 0) ab += QStringLiteral("   B %1").arg(Timeline::timecode(points.b, fps));
    if (points.a >= 0 && points.b > points.a) ab += QStringLiteral("   Δ %1 s").arg((points.b - points.a) / 1e6, 0, 'f', 2);
    m_pointsText->setText(ab);
    m_loopAB->setLit(m_core->repeatAB);
    m_from->setLabel(m_core->settings.markFromLive ? T("FROM LIVE") : T("FROM PLAYHEAD"));
    m_from->setLit(m_core->settings.markFromLive);
    m_autoNext->setLit(m_core->runner.autoNext());
    m_loopList->setLit(m_core->runner.loopList());

    // playlista: pozycja w klipie i czas do konca
    const PlayerStatus& p = m_status[1];
    const Clip* clip = m_core->playlist.find(p.cueId);
    double remain = 0;
    if (clip && p.state != PlayerStatus::Empty) {
        const double speed = p.speed > 0 ? p.speed : 1.0;
        remain = double(qMax<qint64>(0, clip->outUs - p.posUs)) / speed;
        if (p.state == PlayerStatus::Ended) remain = 0;
        if (m_core->runner.autoNext())
            for (int i = m_core->playlist.indexOf(clip->id) + 1; i < m_core->playlist.clips().size(); ++i) {
                const Clip& c = m_core->playlist.clips().at(i);
                const double next = m_core->runner.speedFor(c);
                if (next > 0) remain += double(c.lengthUs()) / next;
            }
        const qint64 left = p.state == PlayerStatus::Ended ? 0 : qMax<qint64>(0, clip->outUs - p.posUs);
        m_listTimes->setText(T("In marker %1 · left %2").arg(Timeline::timecode(p.posUs - clip->inUs, p.fps), Timeline::timecode(left, p.fps)));
        m_clipName->setText(QStringLiteral("#%1 %2").arg(m_core->playlist.indexOf(clip->id) + 1).arg(clip->name));
    } else {
        m_listTimes->clear();
        m_clipName->clear();
    }
    const int rs = int(std::ceil(remain / 1e6 - 0.001));
    m_remain->setText(QStringLiteral("%1:%2:%3").arg(rs / 3600, 2, 10, QLatin1Char('0')).arg(rs / 60 % 60, 2, 10, QLatin1Char('0'))
                          .arg(rs % 60, 2, 10, QLatin1Char('0')));
}

void MainWindow::refreshFiles() {
    const QString folder = m_core->library.folder();
    const QString shown = folder.isEmpty() ? T("No folder selected") : QDir::toNativeSeparators(folder);
    m_folder->setText(QFontMetrics(Theme::font(14, QFont::DemiBold)).elidedText(shown, Qt::ElideMiddle, qMax(100, m_folder->width() - 4)));
    m_folder->setToolTip(shown);
    const std::vector<ClipInfo> clips = m_core->library.clips();
    const PlayerStatus& s = m_status[0];
    m_files->setClips(clips, m_core->settings.bufferSeconds, s.path, m_status[1].path,
                      s.state == PlayerStatus::Waiting ? s.path : QString(), s.bufferHave);
    int growing = 0;
    for (const ClipInfo& c : clips) growing += c.status == ClipInfo::Growing || c.status == ClipInfo::Stalled;
    QString counts = T("Recordings: %1 · growing: %2").arg(clips.size()).arg(growing);
    for (int i = 0; i < 2; ++i)
        if (m_status[size_t(i)].ndi) counts += QStringLiteral("   ● NDI %1").arg(m_core->settings.ndiName[i]);
    m_counts->setText(counts);
    m_filesDirty = false;
}

void MainWindow::refreshClips() {
    const quint64 selected = selectedClip();
    m_fillingClips = true;
    m_clips->clear();
    qint64 total = 0;
    int n = 0;
    for (const Clip& c : m_core->playlist.clips()) {
        auto* it = new QTreeWidgetItem(m_clips);
        it->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsDragEnabled);
        it->setData(0, Qt::UserRole, c.id);
        const bool current = c.id == m_core->runner.current();
        it->setText(0, (current ? QStringLiteral("▶ ") : QString()) + QString::number(++n));
        it->setText(1, c.channel.isEmpty() ? c.name : c.name + QStringLiteral(" · ") + c.channel);
        it->setText(2, c.start.isValid() ? c.start.toLocalTime().toString(QStringLiteral("HH:mm:ss")) : QStringLiteral("—"));
        it->setText(3, QStringLiteral("%1 s").arg(c.lengthUs() / 1e6, 0, 'f', 1));
        it->setText(4, QStringLiteral("%1%").arg(int(std::lround(c.speed * 100))));
        it->setToolTip(1, QDir::toNativeSeparators(c.file) + QStringLiteral("\n%1 → %2").arg(Timeline::timecode(c.inUs, 25), Timeline::timecode(c.outUs, 25)));
        if (current)
            for (int col = 0; col < 5; ++col) {
                it->setForeground(col, Theme::green.lighter(140));
                it->setFont(col, Theme::font(11, QFont::Bold));
            }
        if (c.id == selected) m_clips->setCurrentItem(it);
        total += c.speed > 0 ? qint64(c.lengthUs() / c.speed) : c.lengthUs();
    }
    m_listTotal->setText(T("Markers: %1 · total %2").arg(n).arg(Timeline::timecode(total, 25).left(8)));
    m_fillingClips = false;
}

void MainWindow::setDeckSpeed(int index, double speed) {
    if (index == AppCore::kPlaylist) m_core->runner.setSpeed(speed);
    else m_core->player.setSpeed(speed);
}

void MainWindow::updateCustomButtons() {
    for (int i = 0; i < m_custom.size(); ++i)
        m_custom[i]->setLabel(QStringLiteral("C%1 · %2 s").arg(i + 1).arg(seconds(m_core->settings.custom[size_t(i)])));
}

// ---------------------------------------------------------------- dzialania
void MainWindow::chooseFolder() {
    const QString dir = QFileDialog::getExistingDirectory(this, T("Choose the folder with recordings"), m_core->settings.folder);
    if (!dir.isEmpty()) m_core->setFolder(dir);
}

void MainWindow::chooseFiles() {
    addFiles(QFileDialog::getOpenFileNames(this, T("Add video files"), m_core->settings.folder,
                                           T("Video files (*.mp4 *.mov *.mkv *.ts *.m4v)")));
}

void MainWindow::addFiles(const QStringList& files) {
    if (files.isEmpty()) return;
    const int added = m_core->addFiles(files);
    notify(added ? T("Files added to the list: %1").arg(added) : T("No new video files to add"));
}

void MainWindow::dragEnterEvent(QDragEnterEvent* e) {
    for (const QUrl& url : e->mimeData()->urls())
        if (url.isLocalFile() && Library::isMedia(url.toLocalFile())) {
            e->acceptProposedAction();
            return;
        }
}

void MainWindow::dropEvent(QDropEvent* e) {
    QStringList files;
    for (const QUrl& url : e->mimeData()->urls())
        if (url.isLocalFile()) files << url.toLocalFile();
    addFiles(files);
    e->acceptProposedAction();
}

void MainWindow::openFile(const QString& path, bool atLive, std::optional<bool> play) {
    Cue c;
    c.path = path;
    c.atLive = atLive;
    ClipInfo info;
    if (m_core->library.clip(path, info) && info.status == ClipInfo::Unreadable) {
        notify(FileList::note(info, m_core->settings.bufferSeconds) + QStringLiteral(" — ") + info.name);
        return;
    }
    m_core->repeatAB = false;
    m_core->player.cue(c, play.value_or(atLive));      // rosnacy plik: na zywo; zamkniety: od pierwszej klatki
}

void MainWindow::setA() {
    const PlayerStatus s = m_core->player.status();
    if (s.state == PlayerStatus::Empty || s.state == PlayerStatus::Loading) return;
    AppCore::Points& p = m_core->points[s.path];
    p.a = s.posUs;
    if (p.b >= 0 && p.b <= p.a) p.b = -1;
}

void MainWindow::setB() {
    const PlayerStatus s = m_core->player.status();
    if (s.state == PlayerStatus::Empty || s.state == PlayerStatus::Loading) return;
    AppCore::Points& p = m_core->points[s.path];
    // biezaca klatka nalezy do odcinka
    p.b = qMin(s.durationUs, s.posUs + qint64(1e6 / (s.fps > 1 ? s.fps : 25)));
    if (p.a >= p.b) p.a = -1;
}

void MainWindow::clearPoints() {
    const PlayerStatus s = m_core->player.status();
    m_core->points.remove(s.path);
    m_core->repeatAB = false;
    m_core->player.setLoop(false);
}

void MainWindow::playPoints() {
    const PlayerStatus s = m_core->player.status();
    const auto p = m_core->points.value(s.path);
    if (p.a < 0 && p.b < 0) { notify(T("Set points A and B first")); return; }
    const qint64 a = qMax<qint64>(0, p.a), b = p.b >= 0 ? p.b : s.durationUs;
    m_core->player.playRange(a, b, m_core->repeatAB);
}

void MainWindow::toggleLoop() {
    const bool on = !m_core->repeatAB;
    m_core->repeatAB = on;
    m_loopAB->setLit(on);
    const PlayerStatus s = m_core->player.status();
    const auto p = m_core->points.value(s.path);
    if (on && (s.outUs < 0 || s.state == PlayerStatus::Ended) && p.a >= 0 && p.b > p.a) playPoints();
    else m_core->player.setLoop(on);
}

quint64 MainWindow::addClipTo(const QString& path, qint64 inUs, qint64 outUs, const QString& name) {
    if (outUs - inUs < 10000) return 0;
    Clip c;
    c.file = path;
    c.name = name;
    c.inUs = inUs;
    c.outUs = outUs;
    ClipInfo info;
    if (m_core->library.clip(path, info)) {
        c.channel = info.channel;
        c.start = info.wallTime(inUs);
    }
    return m_core->playlist.add(c);
}

quint64 MainWindow::addClip(qint64 inUs, qint64 outUs) {
    const quint64 id = addClipTo(m_core->player.status().path, inUs, outUs, QString());
    if (!id) return 0;
    selectClip(id);
    const Clip* added = m_core->playlist.find(id);
    notify(T("Marker %1 added to the playlist: %2 s").arg(added->name).arg(added->lengthUs() / 1e6, 0, 'f', 2));
    return id;
}

quint64 MainWindow::addSpan(qint64 inUs, qint64 outUs, const QString& name) {
    const QString path = m_core->player.status().path;
    quint64 first = 0;
    if (inUs < 0)
        for (const ClipInfo& c : m_core->library.clips()) {
            if (c.durationUs <= 0 || m_core->library.nextPart(c.path).compare(path, Qt::CaseInsensitive) != 0) continue;
            first = addClipTo(c.path, qMax<qint64>(0, c.durationUs + inUs), c.durationUs, name);
            break;
        }
    const quint64 id = addClipTo(path, qMax<qint64>(0, inUs), outUs, name);
    if (!id && !first) return 0;
    selectClip(first ? first : id);
    const Clip* added = m_core->playlist.find(first ? first : id);
    qint64 length = added->lengthUs();
    if (first && id) length += m_core->playlist.find(id)->lengthUs();
    notify(T("Marker %1 added to the playlist: %2 s").arg(added->name).arg(length / 1e6, 0, 'f', 2));
    return first ? first : id;
}

// Markery postawione w ISO Recorderze (plik opisu): skok miedzy nimi i dodanie do playlisty (8 s przed, 2 s po).
bool MainWindow::recorderMarker(const QString& what) {
    const PlayerStatus s = m_core->player.status();
    ClipInfo info;
    if (s.state == PlayerStatus::Empty || s.state == PlayerStatus::Loading || !m_core->library.clip(s.path, info)) {
        notify(T("Open a recording first"));
        return false;
    }
    const Sidecar::Marker* found = nullptr;
    for (const Sidecar::Marker& m : info.markers) {
        const qint64 us = qint64(m.atMs * 1000);
        if (what == QLatin1String("next")) {
            if (us > s.posUs + 50000 && (!found || m.atMs < found->atMs)) found = &m;
        } else if (what == QLatin1String("prev")) {
            if (us < s.posUs - 500000 && (!found || m.atMs > found->atMs)) found = &m;
        } else if (us <= s.posUs + 500000 && (!found || m.atMs > found->atMs)) {
            found = &m;
        }
    }
    if (!found) {
        notify(T("No recorder marker there"));
        return false;
    }
    const qint64 at = qint64(found->atMs * 1000);
    if (what != QLatin1String("add")) {
        m_core->player.seek(at);
        notify(found->name);
        return true;
    }
    return addSpan(at - 8000000, qMin(s.durationUs, at + 2000000), found->name) != 0;
}

void MainWindow::addPoints() {
    const PlayerStatus s = m_core->player.status();
    const auto p = m_core->points.value(s.path);
    if (s.state == PlayerStatus::Empty || p.a < 0 || p.b <= p.a) { notify(T("Set points A and B first")); return; }
    addClip(p.a, p.b);
}

void MainWindow::markLast(double length) {
    const PlayerStatus s = m_core->player.status();
    if (s.state == PlayerStatus::Empty || s.state == PlayerStatus::Loading || s.durationUs <= 0) {
        notify(T("Open a recording first"));
        return;
    }
    const qint64 frame = qint64(1e6 / (s.fps > 1 ? s.fps : 25));
    const qint64 end = m_core->settings.markFromLive ? s.durationUs : qMin(s.durationUs, s.posUs + frame);
    const qint64 wanted = end - qint64(length * 1e6);
    const qint64 in = qMax<qint64>(0, wanted);
    ClipInfo info;
    const bool earlier = wanted < 0 && m_core->library.clip(s.path, info) && info.part > 1;     // poczatek w poprzedniej czesci
    if (addSpan(wanted, end)) m_core->points[s.path] = {in, end};
    if (!earlier && end - in < qint64(length * 1e6) - frame)
        notify(T("Only %1 s were available — the marker is shorter").arg((end - in) / 1e6, 0, 'f', 1));
}

void MainWindow::editCustom(int index) {
    bool ok = false;
    const double v = QInputDialog::getDouble(this, T("Custom marker C%1").arg(index + 1), T("Length in seconds"),
                                             m_core->settings.custom[size_t(index)], 0.5, 3600, 1, &ok);
    if (!ok) return;
    m_core->settings.custom[size_t(index)] = v;
    m_core->settings.save();
    updateCustomButtons();
}

quint64 MainWindow::selectedClip() const {
    QTreeWidgetItem* it = m_clips ? m_clips->currentItem() : nullptr;
    return it ? it->data(0, Qt::UserRole).toULongLong() : 0;
}

void MainWindow::selectClip(quint64 id) {
    for (int i = 0; i < m_clips->topLevelItemCount(); ++i)
        if (m_clips->topLevelItem(i)->data(0, Qt::UserRole).toULongLong() == id) {
            m_clips->setCurrentItem(m_clips->topLevelItem(i));
            m_clips->scrollToItem(m_clips->topLevelItem(i));
        }
}

void MainWindow::editClip(quint64 id) {
    const Clip* c = m_core->playlist.find(id);
    if (!c) return;
    Clip copy = *c;
    const qint64 oldIn = copy.inUs;
    if (!Dialogs::clip(this, copy, m_status[0].fps)) return;
    if (copy.start.isValid()) copy.start = copy.start.addMSecs((copy.inUs - oldIn) / 1000);
    m_core->playlist.update(copy);
}

void MainWindow::removeClip() {
    const quint64 id = selectedClip();
    const int i = m_core->playlist.indexOf(id);
    if (i < 0) return;
    m_core->playlist.remove(id);
    const auto& clips = m_core->playlist.clips();
    if (!clips.isEmpty()) selectClip(clips.at(qMin(i, int(clips.size()) - 1)).id);
}

void MainWindow::updateClipFromPoints() {
    const Clip* c = m_core->playlist.find(selectedClip());
    const PlayerStatus s = m_core->player.status();
    const auto p = m_core->points.value(s.path);
    if (!c) return;
    if (s.state == PlayerStatus::Empty || p.a < 0 || p.b <= p.a) { notify(T("Set points A and B first")); return; }
    Clip copy = *c;
    copy.file = s.path;
    copy.inUs = p.a;
    copy.outUs = p.b;
    ClipInfo info;
    if (m_core->library.clip(s.path, info)) {
        copy.channel = info.channel;
        copy.start = info.wallTime(p.a);
    }
    m_core->playlist.update(copy);
}

void MainWindow::savePlaylist(const QString& path) {
    QString to = path;
    if (to.isEmpty())
        to = QFileDialog::getSaveFileName(this, T("Save playlist"), QDir(m_core->settings.folder).filePath(QStringLiteral("playlist.isoplaylist.json")),
                                          T("Playlists (*.isoplaylist.json *.json)"));
    if (to.isEmpty()) return;
    notify(m_core->playlist.save(to) ? T("Playlist saved — %1").arg(QDir::toNativeSeparators(to))
                                     : T("Cannot save the playlist — %1").arg(QDir::toNativeSeparators(to)));
}

void MainWindow::loadPlaylist(const QString& path) {
    QString from = path;
    if (from.isEmpty())
        from = QFileDialog::getOpenFileName(this, T("Load playlist"), m_core->settings.folder, T("Playlists (*.isoplaylist.json *.json)"));
    if (from.isEmpty()) return;
    if (path.isEmpty() && !m_core->playlist.clips().isEmpty() &&
        QMessageBox::question(this, QStringLiteral("ISO GrowingPlayer"), T("Replace the current playlist?")) != QMessageBox::Yes)
        return;
    m_core->playlistPlayer.unload();
    const bool loaded = m_core->playlist.load(from);
    if (loaded) m_core->runner.resetSpeed();
    notify(loaded ? T("Playlist loaded — %1").arg(QDir::toNativeSeparators(from))
                  : T("Cannot load the playlist — %1").arg(QDir::toNativeSeparators(from)));
}

void MainWindow::clearPlaylist(bool ask) {
    if (m_core->playlist.clips().isEmpty()) return;
    if (ask && QMessageBox::question(this, QStringLiteral("ISO GrowingPlayer"), T("Remove all markers from the playlist?")) != QMessageBox::Yes)
        return;
    m_core->playlistPlayer.unload();
    m_core->playlist.clear();
}

void MainWindow::toPlayer(quint64 id) {
    const Clip* c = m_core->playlist.find(id);
    if (!c) return;
    Cue cue;
    cue.path = c->file;
    cue.inUs = c->inUs;
    m_core->points[c->file] = {c->inUs, c->outUs};
    m_core->repeatAB = false;
    m_core->player.cue(cue, false);
}

void MainWindow::showSettings(Dialogs::Section section) {
    Settings s = m_core->settings;
    const QString shot = property("shot").toString();
    ShortcutMap keys = m_keys;
    if (!Dialogs::settings(this, s, keys, m_remote, section, shot)) return;
    m_keys = keys;
    {
        QSettings store(QStringLiteral("StudioKrause"), Settings::storeName());
        m_keys.save(store);
    }
    const bool rescan = s.subfolders != m_core->settings.subfolders;
    const bool remoteChanged = !(s.remote == m_core->settings.remote);
    m_core->settings = s;
    s.save();
    if (remoteChanged && m_remote) m_remote->apply(s.remote);      // bez zmian: polaczeni klienci zostaja
    m_core->applySettings();
    if (rescan) m_core->library.setFolder(s.folder, s.subfolders);
    updateCustomButtons();
    updateTooltips();
}

int MainWindow::selectedClipNumber() const { return m_core->playlist.indexOf(selectedClip()) + 1; }

// Otwarcie pliku wedlug miejsca na liscie (od 1): "auto" jak dwuklik, "live" przy koncu, "start" od poczatku.
bool MainWindow::openRow(int number, const QString& how) {
    const std::vector<ClipInfo> clips = m_core->library.clips();
    if (number < 1 || number > int(clips.size())) return false;
    const ClipInfo& c = clips[size_t(number - 1)];
    const bool growing = c.status == ClipInfo::Growing || c.status == ClipInfo::Stalled;
    openFile(c.path, how == QLatin1String("live") || (how != QLatin1String("start") && growing));
    return true;
}

void MainWindow::showAbout() {
    QMessageBox::about(this, QStringLiteral("ISO GrowingPlayer"),
                       QStringLiteral("ISO GrowingPlayer %1\n%2\n\n%3: Studio Krause + Claude\n\nQt %4 · GStreamer · FFmpeg · dav1d\n%6\n\n%5")
                           .arg(QLatin1String(APP_VERSION), T("Replay player for recordings that are still growing."), T("Author"),
                                QLatin1String(qVersion()), T("NDI® is a registered trademark of Vizrt NDI AB."),
                                T("Qt, GStreamer and FFmpeg are used under the LGPL. Licences and sources: THIRD-PARTY-NOTICES.md in the program folder.")));
}

// ---------------------------------------------------------------- klawiatura
namespace {
// Dzialanie ze skrotem: polecenie okna (jak w skryptach i zdalnym sterowaniu) i domyslne klawisze.
struct KeyAction {
    const char* id;
    int group;               // 0 odtwarzacz, 1 playlista, 2 pozostale
    const char* text;        // klucz tlumaczenia
    int arg;                 // liczba wstawiana w %1 (-1 = brak)
    const char* command;     // polecenie z argumentami rozdzielonymi spacjami
    const char* keys;        // domyslne, rozdzielone srednikiem (zapis przenosny Qt)
    bool repeat;             // powtarzanie przytrzymanego klawisza
};
const KeyAction kKeyActions[] = {
    {"toggle", 0, "play / pause", -1, "toggle", "Space", false},
    {"play", 0, "play", -1, "play", "", false},
    {"pause", 0, "pause", -1, "pause", "", false},
    {"frameBack", 0, "one frame back", -1, "step -1", "Left", true},
    {"frameForward", 0, "one frame forward", -1, "step 1", "Right", true},
    {"back1", 0, "%1 s back", 1, "jump -1", "Shift+Left", true},
    {"forward1", 0, "%1 s forward", 1, "jump 1", "Shift+Right", true},
    {"back5", 0, "%1 s back", 5, "jump -5", "Ctrl+Left", true},
    {"forward5", 0, "%1 s forward", 5, "jump 5", "Ctrl+Right", true},
    {"start", 0, "start of the file", -1, "seek 0", "Home", false},
    {"end", 0, "end of the file", -1, "end", "End", false},
    {"live", 0, "go to the live end", -1, "live", "L", false},
    {"speed0", 0, "speed %1%", 0, "speed 0", "0", false},
    {"speed25", 0, "speed %1%", 25, "speed 25", "8", false},
    {"speed33", 0, "speed %1%", 33, "speed 33", "", false},
    {"speed50", 0, "speed %1%", 50, "speed 50", "9", false},
    {"speed100", 0, "speed %1%", 100, "speed 100", "Backspace", false},
    {"speed150", 0, "speed %1%", 150, "speed 150", "", false},
    {"speed200", 0, "speed %1%", 200, "speed 200", "", false},
    {"speedDown", 0, "speed −5%", -1, "speedstep -5", "-", true},
    {"speedUp", 0, "speed +5%", -1, "speedstep 5", "+;=", true},
    {"setA", 0, "set point A", -1, "a", "I", false},
    {"setB", 0, "set point B", -1, "b", "O", false},
    {"clearAB", 0, "clear A–B", -1, "clearab", "X", false},
    {"playAB", 0, "play A–B", -1, "playab", "P", false},
    {"repeatAB", 0, "repeat A–B", -1, "loop", "R", false},
    {"addAB", 0, "add A–B to the playlist", -1, "addab", "M;Ins", false},
    {"mark1", 0, "mark the last %1 s", 1, "last 1", "1", false},
    {"mark2", 0, "mark the last %1 s", 2, "last 2", "2", false},
    {"mark3", 0, "mark the last %1 s", 3, "last 3", "3", false},
    {"mark5", 0, "mark the last %1 s", 5, "last 5", "4", false},
    {"mark10", 0, "mark the last %1 s", 10, "last 10", "5", false},
    {"mark15", 0, "mark the last %1 s", 15, "last 15", "6", false},
    {"mark30", 0, "mark the last %1 s", 30, "last 30", "7", false},
    {"custom1", 0, "mark custom length C%1", 1, "custom 1", "F1", false},
    {"custom2", 0, "mark custom length C%1", 2, "custom 2", "F2", false},
    {"custom3", 0, "mark custom length C%1", 3, "custom 3", "F3", false},
    {"custom4", 0, "mark custom length C%1", 4, "custom 4", "F4", false},
    {"markFrom", 0, "mark from playhead / live end", -1, "fromtoggle", "", false},
    {"recPrev", 0, "previous recorder marker", -1, "recmarker prev", "[", false},
    {"recNext", 0, "next recorder marker", -1, "recmarker next", "]", false},
    {"recAdd", 0, "add the recorder marker to the playlist", -1, "recmarker add", "K", false},
    {"addFiles", 2, "add files to the list", -1, "choosefiles", "Ctrl+O", false},
    {"nextFile", 0, "next file", -1, "filestep 1", "", false},
    {"previousFile", 0, "previous file", -1, "filestep -1", "", false},
    {"plToggle", 1, "play / pause", -1, "pl toggle", "Return;Enter", false},
    {"plStop", 1, "stop", -1, "pl stop", ".", false},
    {"plPrevious", 1, "previous marker", -1, "pl prev", "PgUp", false},
    {"plNext", 1, "next marker", -1, "pl next", "PgDown", false},
    {"plRemove", 1, "remove the selected marker", -1, "pl selected remove", "Del", false},
    {"plSelectPrevious", 1, "select the previous marker", -1, "pl selectstep -1", "", true},
    {"plSelectNext", 1, "select the next marker", -1, "pl selectstep 1", "", true},
    {"plCue", 1, "cue the selected marker", -1, "pl selected cue", "", false},
    {"plPlayClip", 1, "play the selected marker", -1, "pl selected play", "", false},
    {"plAuto", 1, "automatic next marker", -1, "pl autotoggle", "", false},
    {"plLoop", 1, "loop the list", -1, "pl looptoggle", "", false},
    {"plSpeed25", 1, "speed %1%", 25, "pl speed 25", "Ctrl+8", false},
    {"plSpeed50", 1, "speed %1%", 50, "pl speed 50", "Ctrl+9", false},
    {"plSpeed100", 1, "speed %1%", 100, "pl speed 100", "Ctrl+Backspace", false},
    {"ndiPlayer", 2, "NDI output of the player", -1, "nditoggle 0", "", false},
    {"ndiPlaylist", 2, "NDI output of the playlist", -1, "nditoggle 1", "", false},
    {"monitorPlayer", 2, "listen to the player", -1, "monitortoggle 0", "", false},
    {"monitorPlaylist", 2, "listen to the playlist", -1, "monitortoggle 1", "", false},
};
}  // namespace

QList<ShortcutMap::Action> MainWindow::shortcutActions() {
    QList<ShortcutMap::Action> list;
    for (const KeyAction& a : kKeyActions) {
        QString name = T(a.text);
        if (a.arg >= 0) name = name.arg(a.arg);
        if (a.group == 0) name = T("Player") + QStringLiteral(" — ") + name;
        else if (a.group == 1) name = T("Playlist") + QStringLiteral(" — ") + name;
        QList<QKeySequence> keys;
        for (const QString& k : QString::fromLatin1(a.keys).split(QLatin1Char(';'), Qt::SkipEmptyParts))
            keys << QKeySequence::fromString(k, QKeySequence::PortableText);
        list.append({QLatin1String(a.id), name, keys});
    }
    return list;
}

void MainWindow::loadShortcuts() {
    m_keys = ShortcutMap(shortcutActions());
    QSettings s(QStringLiteral("StudioKrause"), Settings::storeName());
    m_keys.load(s);
    updateTooltips();
}

QString MainWindow::shortcutLine(const char* action) const {
    const QList<QKeySequence> keys = m_keys.keys(QLatin1String(action));
    return keys.isEmpty() ? QString() : QLatin1Char('\n') + T("Shortcut: %1").arg(ShortcutMap::describe(keys));
}

void MainWindow::updateTooltips() {
    // przycisk (nazwa obiektu) -> dzialanie ze skrotem
    static const char* const map[][2] = {
        {"home", "start"}, {"back5", "back5"}, {"back1", "back1"}, {"stepback", "frameBack"}, {"play", "toggle"}, {"stepfwd", "frameForward"},
        {"fwd1", "forward1"}, {"fwd5", "forward5"}, {"end", "end"}, {"live", "live"}, {"seta", "setA"}, {"setb", "setB"}, {"clearab", "clearAB"},
        {"playab", "playAB"}, {"loop", "repeatAB"}, {"addab", "addAB"}, {"recprev", "recPrev"}, {"recnext", "recNext"}, {"recadd", "recAdd"}, {"from", "markFrom"}, {"last1", "mark1"}, {"last2", "mark2"},
        {"last3", "mark3"}, {"last5", "mark5"}, {"last10", "mark10"}, {"last15", "mark15"}, {"last30", "mark30"}, {"custom1", "custom1"},
        {"custom2", "custom2"}, {"custom3", "custom3"}, {"custom4", "custom4"}, {"speed0_0", "speed0"}, {"speed0_25", "speed25"},
        {"speed0_33", "speed33"}, {"speed0_50", "speed50"}, {"speed0_100", "speed100"}, {"speed0_150", "speed150"}, {"speed0_200", "speed200"},
        {"plprev", "plPrevious"}, {"plplay", "plToggle"}, {"plstop", "plStop"}, {"plnext", "plNext"}, {"plauto", "plAuto"}, {"plloop", "plLoop"},
        {"plremove", "plRemove"}, {"speed1_25", "plSpeed25"}, {"speed1_50", "plSpeed50"}, {"speed1_100", "plSpeed100"},
        {"phones0", "monitorPlayer"}, {"phones1", "monitorPlaylist"}};
    for (QAbstractButton* b : findChildren<QAbstractButton*>()) {
        const char* id = nullptr;
        for (const auto& m : map)
            if (b->objectName() == QLatin1String(m[0])) id = m[1];
        const QString base = b->property("baseTip").toString();
        QStringList lines;
        // nazwa dzialania, gdy przycisk nie ma wlasnego opisu (przy C1-C4 potrzebne sa obie informacje)
        if (id && (base.isEmpty() || b->objectName().startsWith(QLatin1String("custom"))))
            for (const KeyAction& a : kKeyActions)
                if (qstrcmp(a.id, id) == 0) {
                    QString name = T(a.text);
                    if (a.arg >= 0) name = name.arg(a.arg);
                    lines << name.left(1).toUpper() + name.mid(1);
                }
        if (!base.isEmpty()) lines << base;
        if (!lines.isEmpty()) b->setToolTip(lines.join(QLatin1Char('\n')) + (id ? shortcutLine(id) : QString()));
    }
    if (m_addFiles) m_addFiles->setToolTip(m_addFiles->property("baseTip").toString() + shortcutLine("addFiles"));
    // suwak predkosci playera ma skroty o krok w dol i w gore
    if (SpeedSlider* slider = m_decks[AppCore::kPlayer].speed) {
        QString tip = T("Drag to 0% to stop; double-click for 100%");
        for (const char* id : {"speedDown", "speedUp"}) {
            const QList<QKeySequence> keys = m_keys.keys(QLatin1String(id));
            if (!keys.isEmpty())
                tip += QLatin1Char('\n') + (qstrcmp(id, "speedDown") == 0 ? QStringLiteral("−5%: ") : QStringLiteral("+5%: ")) + ShortcutMap::describe(keys);
        }
        slider->setToolTip(tip);
    }
}

bool MainWindow::handleKey(QKeyEvent* e) {
    const QString id = m_keys.match(e);
    if (id.isEmpty()) return false;
    for (const KeyAction& a : kKeyActions)
        if (id == QLatin1String(a.id)) {
            if (e->isAutoRepeat() && !a.repeat) return true;
            QStringList parts = QString::fromLatin1(a.command).split(QLatin1Char(' '));
            const QString name = parts.takeFirst();
            command(name, parts);
            return true;
        }
    return false;
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::KeyPress) {
        // tylko klawisze trafiajace do tego okna; pola tekstowe i okna dialogowe dostaja je normalnie
        auto* w = qobject_cast<QWidget*>(watched);
        if (w && w->window() == this && !QApplication::activePopupWidget() && !QApplication::activeModalWidget() &&
            !qobject_cast<QLineEdit*>(w) && !qobject_cast<QAbstractSpinBox*>(w))
            if (handleKey(static_cast<QKeyEvent*>(event))) return true;
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::showEvent(QShowEvent* e) {
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(HWND(winId()), 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
    QMainWindow::showEvent(e);
}

void MainWindow::closeEvent(QCloseEvent* e) {
    m_core->playlist.flush();
    m_core->settings.save();
    e->accept();
}

// ---------------------------------------------------------------- polecenia i raport (testy)
bool MainWindow::command(const QString& name, const QStringList& args) {
    auto num = [&](int i, double def = 0) { return i < args.size() ? args.at(i).toDouble() : def; };
    auto text = [&](int from) { return args.mid(from).join(QLatin1Char(' ')); };
    Player& p = m_core->player;
    PlaylistRunner& r = m_core->runner;
    if (name == QLatin1String("open")) {
        const std::vector<ClipInfo> clips = m_core->library.clips();
        const QString what = args.value(0);
        bool isIndex = false;
        const int index = what.toInt(&isIndex);
        QString path;
        if (isIndex && index >= 0 && index < int(clips.size())) path = clips[size_t(index)].path;
        else
            for (const ClipInfo& c : clips)
                if (!isIndex && c.name.contains(what, Qt::CaseInsensitive)) { path = c.path; break; }
        if (path.isEmpty() && QFileInfo::exists(what)) path = QDir::cleanPath(QFileInfo(what).absoluteFilePath());
        if (path.isEmpty()) return false;
        openFile(path, args.value(1) == QLatin1String("live"));
    } else if (name == QLatin1String("openrow")) {
        return openRow(int(num(0)), args.value(1));
    } else if (name == QLatin1String("openname")) {
        for (const ClipInfo& c : m_core->library.clips())
            if (c.name.contains(text(0), Qt::CaseInsensitive)) {
                openFile(c.path, c.status == ClipInfo::Growing || c.status == ClipInfo::Stalled);
                return true;
            }
        return false;
    } else if (name == QLatin1String("filestep")) {
        // poprzedni / nastepny plik na liscie wzgledem otwartego
        const std::vector<ClipInfo> clips = m_core->library.clips();
        if (clips.empty()) return false;
        const QString path = p.status().path;
        int row = -1;
        for (int i = 0; i < int(clips.size()); ++i)
            if (clips[size_t(i)].path.compare(path, Qt::CaseInsensitive) == 0) row = i;
        const int to = row < 0 ? 0 : qBound(0, row + int(num(0, 1)), int(clips.size()) - 1);
        if (to != row) return openRow(to + 1, QStringLiteral("auto"));
    } else if (name == QLatin1String("play")) p.play();
    else if (name == QLatin1String("pause")) p.pause();
    else if (name == QLatin1String("toggle")) p.toggle();
    else if (name == QLatin1String("step")) p.step(int(num(0, 1)));
    else if (name == QLatin1String("jump")) p.jump(num(0));
    else if (name == QLatin1String("seek")) p.seek(qint64(num(0) * 1e6));
    else if (name == QLatin1String("end")) p.seek(qMax<qint64>(0, p.status().durationUs - 1));
    else if (name == QLatin1String("live")) p.goLive();
    else if (name == QLatin1String("speed")) p.setSpeed(num(0, 100) / 100.0);
    else if (name == QLatin1String("a")) setA();
    else if (name == QLatin1String("b")) setB();
    else if (name == QLatin1String("clearab")) clearPoints();
    else if (name == QLatin1String("playab")) playPoints();
    else if (name == QLatin1String("loop")) toggleLoop();
    else if (name == QLatin1String("addab")) addPoints();
    else if (name == QLatin1String("last")) markLast(num(0, 5));
    else if (name == QLatin1String("recmarker")) return recorderMarker(args.value(0));
    else if (name == QLatin1String("custom")) markLast(m_core->settings.custom[size_t(qBound(1, int(num(0, 1)), 4) - 1)]);
    else if (name == QLatin1String("from")) m_core->settings.markFromLive = args.value(0) == QLatin1String("live");
    else if (name == QLatin1String("buffer")) { m_core->settings.bufferSeconds = num(0, 2); m_core->applySettings(); }
    else if (name == QLatin1String("ndi")) m_core->setNdi(qBound(0, int(num(0)), 1), num(1, 1) != 0);
    else if (name == QLatin1String("monitor")) m_core->setMonitor(qBound(-1, int(num(0, -1)), 1));
    else if (name == QLatin1String("pl")) {
        const QString sub = args.value(0);
        const auto& clips = m_core->playlist.clips();
        auto id = [&](int i) { return i >= 1 && i <= clips.size() ? clips.at(i - 1).id : 0; };
        if (sub == QLatin1String("play")) r.play(selectedClip());
        else if (sub == QLatin1String("toggle")) r.toggle(selectedClip());
        else if (sub == QLatin1String("autotoggle")) return command(QStringLiteral("pl"), {QStringLiteral("auto"), r.autoNext() ? QStringLiteral("0") : QStringLiteral("1")});
        else if (sub == QLatin1String("looptoggle")) return command(QStringLiteral("pl"), {QStringLiteral("loop"), r.loopList() ? QStringLiteral("0") : QStringLiteral("1")});
        else if (sub == QLatin1String("selectstep")) {
            if (clips.isEmpty()) return true;
            const int now = m_core->playlist.indexOf(selectedClip());
            const int to = now < 0 ? 0 : qBound(0, now + int(num(1, 1)), int(clips.size()) - 1);
            selectClip(clips.at(to).id);
        } else if (sub == QLatin1String("selectedspeed")) {
            if (const Clip* c = m_core->playlist.find(selectedClip())) {
                Clip copy = *c;
                copy.speed = qBound(0.0, num(1, 100) / 100.0, Player::kMaxSpeed);
                m_core->playlist.update(copy);
            }
        } else if (sub == QLatin1String("selected")) {
            const QString what = args.value(1);
            if (!selectedClip()) return true;
            if (what == QLatin1String("cue")) r.cue(selectedClip(), false);
            else if (what == QLatin1String("play")) r.cue(selectedClip(), true);
            else if (what == QLatin1String("toplayer")) toPlayer(selectedClip());
            else if (what == QLatin1String("remove")) removeClip();
            else if (what == QLatin1String("update")) updateClipFromPoints();
            else return false;
        }
        else if (sub == QLatin1String("pause")) r.pause();
        else if (sub == QLatin1String("stop")) r.stop();
        else if (sub == QLatin1String("next")) r.next();
        else if (sub == QLatin1String("prev")) r.previous();
        else if (sub == QLatin1String("select")) selectClip(id(int(num(1))));
        else if (sub == QLatin1String("cue")) r.cue(id(int(num(1))), args.value(2) == QLatin1String("play"));
        else if (sub == QLatin1String("speed")) r.setSpeed(num(1, 100) / 100.0);
        else if (sub == QLatin1String("clipspeed")) {
            if (const Clip* c = m_core->playlist.find(id(int(num(1))))) {
                Clip copy = *c;
                copy.speed = num(2, 100) / 100.0;
                m_core->playlist.update(copy);
            }
        } else if (sub == QLatin1String("remove")) { selectClip(id(int(num(1)))); removeClip(); }
        else if (sub == QLatin1String("move")) m_core->playlist.move(int(num(1)) - 1, int(num(2)) - 1);
        else if (sub == QLatin1String("update")) { selectClip(id(int(num(1)))); updateClipFromPoints(); }
        else if (sub == QLatin1String("toplayer")) toPlayer(id(int(num(1))));
        else if (sub == QLatin1String("clear")) clearPlaylist(false);
        else if (sub == QLatin1String("save")) savePlaylist(text(1));
        else if (sub == QLatin1String("load")) loadPlaylist(text(1));
        else if (sub == QLatin1String("auto")) {
            m_core->settings.autoNext = num(1, 1) != 0;
            r.setAutoNext(m_core->settings.autoNext);
            m_core->settings.save();
        } else if (sub == QLatin1String("loop")) {
            m_core->settings.loopList = num(1, 1) != 0;
            r.setLoopList(m_core->settings.loopList);
            m_core->settings.save();
        }
        else return false;
    } else if (name == QLatin1String("click")) {
        // klikniecie przycisku po nazwie obiektu - sprawdza polaczenie przycisku z dzialaniem
        QAbstractButton* b = findChild<QAbstractButton*>(args.value(0));
        if (!b)
            for (QAbstractButton* candidate : findChildren<QAbstractButton*>())
                if (candidate->property("role").toString() == args.value(0)) b = candidate;
        if (!b) return false;
        b->click();
    } else if (name == QLatin1String("dblclick")) {
        // prawdziwy dwuklik w wiersz listy plikow ("files": numer od 1 albo fragment nazwy) lub playlisty ("clips": numer)
        const bool files = args.value(0) == QLatin1String("files");
        QAbstractItemView* view = files ? static_cast<QAbstractItemView*>(m_files) : static_cast<QAbstractItemView*>(m_clips);
        bool isNumber = false;
        int at = args.value(1).toInt(&isNumber) - 1;
        if (!isNumber) {
            const std::vector<ClipInfo> clips = m_core->library.clips();
            at = -1;
            for (int i = 0; files && at < 0 && i < int(clips.size()); ++i)
                if (clips[size_t(i)].name.contains(text(1), Qt::CaseInsensitive)) at = i;
        }
        const QModelIndex index = view->model()->index(at, 0);
        if (!index.isValid()) return false;
        view->scrollTo(index);
        const QPointF point = view->visualRect(index).center();
        const QPointF global = view->viewport()->mapToGlobal(point);
        for (QEvent::Type type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease, QEvent::MouseButtonDblClick, QEvent::MouseButtonRelease}) {
            QMouseEvent ev(type, point, global, Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(view->viewport(), &ev);
        }
    } else if (name == QLatin1String("mouse")) {
        // klikniecie mysza w widget: nazwa, polozenie poziome 0..1
        QWidget* w = findChild<QWidget*>(args.value(0));
        if (!w) return false;
        const QPointF at(w->width() * num(1, 0.5), w->height() * 0.4);
        for (QEvent::Type type : {QEvent::MouseButtonPress, QEvent::MouseButtonRelease}) {
            QMouseEvent ev(type, at, w->mapToGlobal(at), Qt::LeftButton, type == QEvent::MouseButtonPress ? Qt::LeftButton : Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(w, &ev);
        }
    } else if (name == QLatin1String("key")) {
        const QKeySequence seq(args.value(0));
        if (seq.isEmpty()) return false;
        const QKeyCombination k = seq[0];
        QKeyEvent ev(QEvent::KeyPress, k.key(), k.keyboardModifiers());
        QApplication::sendEvent(this, &ev);
    } else if (name == QLatin1String("lang")) {
        emit languageRequested(args.value(0));
    } else if (name == QLatin1String("volume")) {
        m_core->settings.volume = qBound(0.0, num(0) / 100.0, 1.0);
        m_core->applySettings();
    } else if (name == QLatin1String("custom-set")) {
        m_core->settings.custom[size_t(qBound(1, int(num(0, 1)), 4) - 1)] = qBound(0.5, num(1, 5), 3600.0);
        updateCustomButtons();
    } else if (name == QLatin1String("speedstep")) p.setSpeed(m_status[0].speed + num(0) / 100.0);
    else if (name == QLatin1String("keepspeed")) {
        m_core->settings.keepSpeed = num(0, 1) != 0;
        m_core->applySettings();
        m_core->settings.save();
    }
    else if (name == QLatin1String("fromtoggle")) {
        m_core->settings.markFromLive = !m_core->settings.markFromLive;
        m_core->settings.save();
    } else if (name == QLatin1String("nditoggle")) {
        const int deck = qBound(0, int(num(0)), 1);
        m_core->setNdi(deck, !m_core->settings.ndi[deck]);
    } else if (name == QLatin1String("monitortoggle")) {
        const int deck = qBound(0, int(num(0)), 1);
        m_core->setMonitor(m_core->settings.monitor == deck ? -1 : deck);
    } else if (name == QLatin1String("bind")) {
        // przypisanie skrotu (test): identyfikator i klawisz; pusty = bez skrotu
        const bool known = !m_keys.keys(args.value(0)).isEmpty() || [&] {
            for (const ShortcutMap::Action& a : m_keys.actions())
                if (a.id == args.value(0)) return true;
            return false;
        }();
        if (!known) return false;
        m_keys.assign(args.value(0), QKeySequence::fromString(args.value(1), QKeySequence::PortableText));
        updateTooltips();
        QSettings store(QStringLiteral("StudioKrause"), Settings::storeName());
        m_keys.save(store);
    } else if (name == QLatin1String("settings") || name == QLatin1String("keys") || name == QLatin1String("remote")) {
        setProperty("shot", text(0));
        showSettings(name == QLatin1String("settings") ? Dialogs::Section::Top
                     : name == QLatin1String("keys") ? Dialogs::Section::Keys : Dialogs::Section::Remote);
        setProperty("shot", QVariant());
    } else if (name == QLatin1String("choosefiles")) {
        chooseFiles();
    } else if (name == QLatin1String("addfile")) {
        addFiles({text(0)});
    } else if (name == QLatin1String("dropfile")) {
        // upuszczenie pliku na okno, jak z Eksploratora
        QMimeData data;
        data.setUrls({QUrl::fromLocalFile(text(0))});
        QDragEnterEvent enter(QPoint(100, 100), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(this, &enter);
        if (!enter.isAccepted()) return false;
        QDropEvent drop(QPointF(100, 100), Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(this, &drop);
    } else if (name == QLatin1String("removefile")) {
        for (const ClipInfo& c : m_core->library.clips())
            if (c.added && c.name.contains(text(0), Qt::CaseInsensitive)) {
                m_core->removeFile(c.path);
                return true;
            }
        return false;
    } else if (name == QLatin1String("tip")) {
        // objasnienie przycisku (nazwa obiektu albo rola) zawiera podany tekst
        QWidget* w = findChild<QWidget*>(args.value(0));
        for (QAbstractButton* candidate : findChildren<QAbstractButton*>())
            if (!w && candidate->property("role").toString() == args.value(0)) w = candidate;
        if (!w) return false;
        std::printf("TIP %s %s\n", qPrintable(args.value(0)), qPrintable(QString(w->toolTip()).replace(QLatin1Char('\n'), QLatin1String(" | "))));
        return w->toolTip().contains(text(1));
    } else if (name == QLatin1String("filetip")) {
        refreshFiles();
        const QString tip = m_files->tip(args.value(0), args.value(1));
        std::printf("FILETIP %s %s %s\n", qPrintable(args.value(0)), qPrintable(args.value(1)), qPrintable(tip));
        return !tip.isEmpty() && tip.contains(text(2));
    } else if (name == QLatin1String("thumb")) {
        // miniatura pliku z listy (fragment nazwy) do pliku PNG
        for (const ClipInfo& c : m_core->library.clips()) {
            if (!c.name.contains(args.value(0), Qt::CaseInsensitive)) continue;
            const QImage img = m_core->thumbnails.image(c.path, c.durationUs, c.size, false);
            return !img.isNull() && img.save(text(1));
        }
        return false;
    } else if (name == QLatin1String("maximize")) {
        showMaximized();
    } else if (name == QLatin1String("shot")) {
        refresh();
        refreshFiles();
        return grab().save(text(0));
    } else {
        return false;
    }
    return true;
}

QString MainWindow::report() {
    static const char* const states[] = {"empty", "loading", "paused", "playing", "waiting", "ended"};
    QString out;
    for (int i = 0; i < 2; ++i) {
        const PlayerStatus s = m_core->at(i).status();
        const Clip* c = m_core->playlist.find(s.cueId);
        out += QStringLiteral("%1 state=%2 pos=%3 dur=%4 in=%5 out=%6 speed=%7 buffer=%8 open=%9 flowing=%10 frame=%11 clip=%12 ndi=%13 outfmt=%14x%15@%16 file=%17\n")
                   .arg(i ? QStringLiteral("PL") : QStringLiteral("PLAYER"), QLatin1String(states[s.state]))
                   .arg(s.posUs / 1e6, 0, 'f', 3).arg(s.durationUs / 1e6, 0, 'f', 3).arg(s.inUs / 1e6, 0, 'f', 3)
                   .arg(s.outUs < 0 ? -1.0 : s.outUs / 1e6, 0, 'f', 3).arg(s.speed, 0, 'f', 2).arg(s.bufferHave, 0, 'f', 2)
                   .arg(int(s.open)).arg(int(s.flowing)).arg(s.frame)
                   .arg(c ? m_core->playlist.indexOf(c->id) + 1 : 0).arg(int(s.ndi)).arg(s.outWidth).arg(s.outHeight).arg(s.outFps, 0, 'f', 2)
                   .arg(QFileInfo(s.path).fileName());
    }
    static const char* const status[] = {"probing", "growing", "stalled", "finished", "unreadable"};
    for (const ClipInfo& c : m_core->library.clips())
        out += QStringLiteral("FILE %1 status=%2 dur=%3 start=%4 note=\"%5\" thumb=%6\n").arg(c.name, QLatin1String(status[c.status]))
                   .arg(c.durationUs < 0 ? -1.0 : c.durationUs / 1e6, 0, 'f', 3)
                   .arg(c.start.toString(QStringLiteral("HH:mm:ss.zzz")), FileList::note(c, m_core->settings.bufferSeconds))
                   .arg(m_core->thumbnails.image(c.path, c.durationUs, c.size, c.status == ClipInfo::Growing || c.status == ClipInfo::Stalled).width());
    int n = 0;
    for (const Clip& c : m_core->playlist.clips())
        out += QStringLiteral("CLIP %1 %2 in=%3 out=%4 speed=%5 time=%6 file=%7\n").arg(++n).arg(c.name).arg(c.inUs / 1e6, 0, 'f', 3)
                   .arg(c.outUs / 1e6, 0, 'f', 3).arg(c.speed, 0, 'f', 2)
                   .arg(c.start.toString(QStringLiteral("HH:mm:ss.zzz")), QFileInfo(c.file).fileName());
    const auto points = m_core->points.value(m_core->player.status().path);
    out += QStringLiteral("AB a=%1 b=%2\n").arg(points.a < 0 ? -1.0 : points.a / 1e6, 0, 'f', 3).arg(points.b < 0 ? -1.0 : points.b / 1e6, 0, 'f', 3);
    out += QStringLiteral("MESSAGE %1\n").arg(m_message->text());
    return out;
}
