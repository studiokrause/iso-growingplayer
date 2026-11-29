#include "Thumbnailer.h"

#include <windows.h>

#include "media/Thumbnail.h"

Thumbnailer::Thumbnailer(QObject* parent) : QObject(parent) {
    m_thread = std::thread([this] { run(); });
}

Thumbnailer::~Thumbnailer() {
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_quit = true;
    }
    m_wake.notify_all();
    m_thread.join();
}

QImage Thumbnailer::image(const QString& path, qint64 durationUs, qint64 fileSize, bool open) {
    std::lock_guard<std::mutex> lock(m_mutex);
    Entry& e = m_entries[path.toLower()];
    if (!e.pending && durationUs >= 1000000) {
        bool needed = e.atUs < 0;
        if (!needed && e.image.isNull()) needed = fileSize != e.atSize && durationUs - e.atUs >= 3000000;   // poprzednia proba sie nie udala
        else if (!needed && open) needed = durationUs - e.atUs >= qMax<qint64>(10000000, e.atUs / 2);          // srodek sie przesunal
        else if (!needed) needed = qAbs(durationUs - e.atUs) >= 2000000;                                          // plik zamkniety: ostateczna
        if (needed) {
            e.pending = true;
            m_jobs.push_back({path, durationUs, fileSize});
            m_wake.notify_one();
        }
    }
    return e.image;
}

void Thumbnailer::run() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    while (true) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(m_mutex);
            m_wake.wait(lock, [this] { return m_quit || !m_jobs.empty(); });
            if (m_quit) return;
            job = m_jobs.front();
            m_jobs.pop_front();
        }
        const QImage image = Thumbnail::grab(job.path, size(), m_quit);
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            Entry& e = m_entries[job.path.toLower()];
            if (!image.isNull()) e.image = image;
            e.atUs = job.durationUs;
            e.atSize = job.size;
            e.pending = false;
        }
        if (!image.isNull() && !m_quit) emit ready();
    }
}
