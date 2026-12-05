#pragma once
#include <QMainWindow>
#include <QStringList>
#include <QTimer>
#include <optional>

#include <array>

#include "Dialogs.h"
#include "Shortcuts.h"
#include "Widgets.h"
#include "core/AppCore.h"

class FileList;
class RemoteControl;
class QCheckBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(AppCore* core, QWidget* parent = nullptr);

    // Polecenie tekstowe (te same dzialania co przyciski i klawisze) - uzywane przez skrypty testowe.
    bool command(const QString& name, const QStringList& args = {});
    QString report();            // stan obu odtwarzaczy, lista plikow i playlista
    void notify(const QString& text);
    void setRemote(RemoteControl* remote) { m_remote = remote; }
    int selectedClipNumber() const;                  // 0 = zaden marker nie jest wybrany
    static QList<ShortcutMap::Action> shortcutActions();      // dzialania ze skrotami i ich domyslne klawisze

signals:
    void languageRequested(const QString& code);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent*) override;     // pliki upuszczone na okno trafiaja na liste
    void dropEvent(QDropEvent*) override;
    void showEvent(QShowEvent*) override;
    void closeEvent(QCloseEvent*) override;

private:
    struct Deck {                // wspolne elementy obu odtwarzaczy
        VideoView* view = nullptr;
        Timeline* line = nullptr;
        SpeedSlider* speed = nullptr;
        QLabel* speedText = nullptr;
        QPushButton* ndi = nullptr;
        PhonesButton* phones = nullptr;
        QLabel* title = nullptr;
        KeyButton* play = nullptr;
    };
    QWidget* buildHeader();
    QWidget* buildSide();
    QWidget* buildPlayer();
    QWidget* buildPlaylist();
    QWidget* buildStatus();
    QWidget* deckTitle(int index, const QString& name);
    QWidget* speedRow(int index, bool presets);
    KeyButton* button(const QString& objectName, const QString& text, KeyButton::Glyph glyph, std::function<void()> action,
                      const QString& tip = {}, bool compact = false);

    void refresh();                          // 25 razy na sekunde: obraz i zegary
    void refreshDeck(int index, const PlayerStatus& s);
    void refreshFiles();
    void refreshClips();
    void updateCustomButtons();
    void updateTooltips();                           // opis przycisku i jego aktualny skrot
    QString shortcutLine(const char* action) const;
    void setDeckSpeed(int index, double speed);      // playlista pamieta wybrana predkosc

    void chooseFolder();
    void chooseFiles();
    void addFiles(const QStringList& files);
    void openFile(const QString& path, bool atLive, std::optional<bool> play = {});   // bez "play": gra tylko od konca na zywo
    QCheckBox* autoPlayBox(const char* name, bool Settings::*option, const QString& tip);
    void setA();
    void setB();
    void clearPoints();
    void playPoints();
    void toggleLoop();
    void addPoints();
    void markLast(double seconds);
    quint64 addClip(qint64 inUs, qint64 outUs);
    quint64 addClipTo(const QString& path, qint64 inUs, qint64 outUs, const QString& name);
    // Marker od inUs do outUs na osi biezacego pliku; inUs < 0 = poczatek lezy w poprzedniej czesci nagrania -
    // wtedy powstaja dwie kolejne pozycje playlisty (grane bez przerwy).
    quint64 addSpan(qint64 inUs, qint64 outUs, const QString& name = {});
    bool recorderMarker(const QString& what);        // "prev", "next", "add"
    void editCustom(int index);
    quint64 selectedClip() const;
    void selectClip(quint64 id);
    void editClip(quint64 id);
    void removeClip();
    void updateClipFromPoints();
    void savePlaylist(const QString& path = {});
    void loadPlaylist(const QString& path = {});
    void clearPlaylist(bool ask);
    void toPlayer(quint64 id);
    void showSettings(Dialogs::Section section = Dialogs::Section::Top);
    void loadShortcuts();
    bool openRow(int number, const QString& how);
    void showAbout();
    bool handleKey(class QKeyEvent* e);

    AppCore* const m_core;
    RemoteControl* m_remote = nullptr;
    ShortcutMap m_keys;
    std::array<Deck, 2> m_decks;
    std::array<PlayerStatus, 2> m_status;
    FileList* m_files = nullptr;
    QPushButton* m_addFiles = nullptr;
    QLabel* m_folder = nullptr;
    QLabel *m_tc = nullptr, *m_badge = nullptr, *m_tod = nullptr, *m_todDate = nullptr, *m_buffer = nullptr, *m_remain = nullptr,
           *m_clipName = nullptr;
    QProgressBar* m_bufferBar = nullptr;
    QLabel *m_playerTimes = nullptr, *m_pointsText = nullptr, *m_listTimes = nullptr, *m_listTotal = nullptr;
    KeyButton *m_live = nullptr, *m_loopAB = nullptr, *m_from = nullptr, *m_autoNext = nullptr, *m_loopList = nullptr;
    QList<KeyButton*> m_custom;
    QTreeWidget* m_clips = nullptr;
    QLabel *m_message = nullptr, *m_counts = nullptr;
    QTimer m_timer;
    QTimer m_filesTimer;
    bool m_filesDirty = true;
    bool m_fillingClips = false;
    int m_ticks = 0;
    QString m_testDir;
};
