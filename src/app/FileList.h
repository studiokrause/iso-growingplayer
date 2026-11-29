#pragma once
#include <QListWidget>
#include <vector>

#include "core/Library.h"
#include "core/Thumbnailer.h"

// Lista nagran: czas rozpoczecia, dlugosc mozliwa do odtworzenia (aktualizowana na zywo) i stan bufora.
class FileList : public QListWidget {
    Q_OBJECT
public:
    explicit FileList(Thumbnailer* thumbnails, QWidget* parent = nullptr);
    // buffer = wymagany bufor (s); loaded / listed = pliki w odtwarzaczach; waiting = odtwarzacz czeka na ten plik.
    void setClips(const std::vector<ClipInfo>& clips, double buffer, const QString& inPlayer, const QString& inPlaylist,
                  const QString& waiting, double waitingHave);
    QString selectedPath() const;
    // Opis trzeciego wiersza (stan bufora / pliku) - tez dla testow.
    static QString note(const ClipInfo& c, double buffer);
    // Objasnienie elementu wiersza pliku o nazwie zawierajacej name (p, pl, badge, bar, duration, thumb, title) - testy.
    QString tip(const QString& name, const QString& part) const;

signals:
    void openRequested(const QString& path, bool atLive);
    void removeRequested(const QString& path);      // plik dodany pojedynczo: usun z listy

protected:
    void contextMenuEvent(QContextMenuEvent*) override;

private:
    Thumbnailer* const m_thumbnails;
};
