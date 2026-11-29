#pragma once
#include <QHash>
#include <QImage>
#include <QObject>
#include <QString>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

// Miniatury listy plikow, robione w tle (jeden watek o nizszym priorytecie - nie przeszkadza odtwarzaniu ani
// indeksowaniu). Dla rosnacego pliku miniatura jest odswiezana, gdy "srodek" wyraznie sie przesunal.
class Thumbnailer : public QObject {
    Q_OBJECT
public:
    explicit Thumbnailer(QObject* parent = nullptr);
    ~Thumbnailer() override;

    // Biezaca miniatura; w razie potrzeby zamawia nowa. open = plik jeszcze sie nagrywa.
    QImage image(const QString& path, qint64 durationUs, qint64 size, bool open);
    static QSize size() { return {160, 90}; }

signals:
    void ready();

private:
    struct Entry {
        QImage image;
        qint64 atUs = -1;           // dlugosc pliku, dla ktorej powstala (albo byla probowana)
        qint64 atSize = -1;
        bool pending = false;
    };
    struct Job {
        QString path;
        qint64 durationUs, size;
    };
    void run();

    std::mutex m_mutex;
    std::condition_variable m_wake;
    QHash<QString, Entry> m_entries;
    std::deque<Job> m_jobs;
    std::atomic<bool> m_quit{false};
    std::thread m_thread;
};
