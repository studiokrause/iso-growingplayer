#pragma once
#include <QString>
#include <cstdint>

// Plik otwierany WYLACZNIE do odczytu i z pelnym wspoldzieleniem (odczyt, zapis, usuwanie / zmiana nazwy) - program
// nagrywajacy moze dalej pisac, zamknac plik i zmienic mu nazwe. QFile nie daje FILE_SHARE_DELETE, stad wlasna klasa.
class FileReader {
public:
    FileReader() = default;
    ~FileReader() { close(); }
    FileReader(const FileReader&) = delete;
    FileReader& operator=(const FileReader&) = delete;

    bool open(const QString& path);
    void close();
    bool isOpen() const { return m_handle != nullptr; }
    // Rozmiar z uchwytu - wpis w katalogu NTFS dla pliku w trakcie zapisu bywa nieaktualny.
    qint64 size() const;
    // Czas ostatniego zapisu (ms od 1970, UTC); 0 = nieznany.
    qint64 modifiedMs() const;
    // Czyta do n bajtow od pozycji pos; zwraca liczbe przeczytanych (0 = koniec albo blad).
    qint64 read(qint64 pos, void* out, qint64 n) const;
    bool readExact(qint64 pos, void* out, qint64 n) const { return read(pos, out, n) == n; }

private:
    void* m_handle = nullptr;
};
