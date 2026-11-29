#pragma once
#include <QDateTime>
#include <QHostAddress>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QVariantList>

#include "core/AppCore.h"

class MainWindow;
class QUdpSocket;

// Zdalne sterowanie: OSC (UDP) i MIDI (wejscie i wyjscie), z informacja zwrotna o stanie. Polecenia z OSC i z MIDI
// trafiaja do jednego wykonawcy (runCommand), a ten korzysta z tych samych dzialan co przyciski okna.
// Sciezki OSC zaczynaja sie od /isogp; pelna lista w docs/Remote-Control.md.
class RemoteControl : public QObject {
    Q_OBJECT
public:
    explicit RemoteControl(AppCore* core, QObject* parent = nullptr);
    ~RemoteControl() override;

    void setWindow(MainWindow* w);
    void apply(const RemoteSettings& s);
    QString statusText() const;                 // "OSC :8100, MIDI in/out"
    bool oscListening() const { return m_socket; }

    // --- MIDI learn: kazde polecenie ma przypisanie (nuta albo CC, kanal MIDI); przyciski domyslnie maja nute
    // o numerze polecenia, suwaki sa domyslnie bez przypisania.
    struct MidiBinding { int type = 0; int number = 0; int channel = 0; };      // type: 0 brak, 1 nuta, 2 CC; channel 0 = dowolny
    static int midiCommandCount();
    static QString midiCommandName(int index);                                  // nazwa dla czlowieka (tlumaczona)
    static QString midiCommandPath(int index);                                  // odpowiadajaca sciezka OSC
    static bool midiCommandAnalog(int index);                                   // suwak: dziala tylko z CC
    static QList<MidiBinding> defaultBindings();
    static QList<MidiBinding> parseBindings(const QString& text);               // puste / uszkodzone = domyslne
    static QString serializeBindings(const QList<MidiBinding>& list);           // pusty tekst, gdy wszystko domyslne
    static QString describeBinding(const MidiBinding& b);
    // Nasluch nastepnej wiadomosci z wejscia o podanej nazwie; wynik w sygnale midiLearned (nic nie wykonuje).
    void beginLearn(const QString& inputName);
    void cancelLearn();
    bool learning() const { return m_learning; }

    static QStringList midiInputs();
    static QStringList midiOutputs();

    // Wykonanie polecenia, jak z OSC; false = nieznana sciezka albo zly argument.
    bool runCommand(const QString& path, const QVariantList& args = {});
    // Wejscie MIDI (z watku MIDI przez kolejke albo z testu): status, dane 1, dane 2
    void handleMidi(int status, int d1, int d2);
    // Samokontrola kodowania OSC, mapy MIDI i polecen na otwartym pliku; zwraca liczbe bledow
    int selfTest(QString* report);
    // Biezacy stan (to, co jest wysylane jako informacja zwrotna)
    QMap<QString, QVariant> snapshot() const;

signals:
    void notice(const QString& text);
    void midiLearned(int type, int number, int channel);       // type 1 = nuta, 2 = CC; channel 1-16
    void learnEnded();

private:
    void openOsc();
    void closeOsc();
    void openMidi();
    void closeMidi();
    void onDatagrams();
    void tick();
    void sendTo(const QHostAddress& host, quint16 port, const QString& path, const QVariant& value);
    void sendAll(const QMap<QString, QVariant>& values);
    void sendMidiFeedback(const QMap<QString, QVariant>& values, bool all);
    void runMidi(int index, int value);

    AppCore* const m_core;
    QPointer<MainWindow> m_window;
    RemoteSettings m_cfg;
    QStringList m_errors;
    QUdpSocket* m_socket = nullptr;
    QTimer m_timer;
    QMap<QString, QVariant> m_last;                 // ostatnio wyslany stan
    struct Client { QHostAddress host; quint16 port = 0; QDateTime seen; };
    QList<Client> m_clients;                        // nadawcy polecen (odpowiedz na adres nadawcy)
    QHostAddress m_fbHost;
    // MIDI
    quintptr m_midiIn = 0, m_midiOut = 0;
    QMap<int, int> m_midiLast;                      // polecenie -> ostatnio wyslana wartosc
    bool m_forceMidi = true;
    QList<MidiBinding> m_bind;
    bool m_learning = false;
    quintptr m_learnIn = 0;                         // wejscie otwarte tylko na czas nasluchu (gdy inne niz robocze)
};
