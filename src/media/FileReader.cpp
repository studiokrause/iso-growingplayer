#include "FileReader.h"

#include <QDir>

#include <windows.h>

bool FileReader::open(const QString& path) {
    close();
    QString native = QDir::toNativeSeparators(path);
    if (native.size() >= 248 && !native.startsWith(QLatin1String("\\\\"))) native.prepend(QLatin1String("\\\\?\\"));
    const HANDLE h = CreateFileW(reinterpret_cast<LPCWSTR>(native.utf16()), GENERIC_READ,
                                 FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                 FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    m_handle = h;
    return true;
}

void FileReader::close() {
    if (m_handle) CloseHandle(HANDLE(m_handle));
    m_handle = nullptr;
}

qint64 FileReader::size() const {
    LARGE_INTEGER s{};
    if (!m_handle || !GetFileSizeEx(HANDLE(m_handle), &s)) return 0;
    return s.QuadPart;
}

qint64 FileReader::modifiedMs() const {
    FILETIME ft{};
    if (!m_handle || !GetFileTime(HANDLE(m_handle), nullptr, nullptr, &ft)) return 0;
    const qint64 t = (qint64(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;      // 100 ns od 1601
    return t / 10000 - 11644473600000LL;
}

qint64 FileReader::read(qint64 pos, void* out, qint64 n) const {
    if (!m_handle || pos < 0 || n <= 0) return 0;
    qint64 done = 0;
    while (done < n) {
        OVERLAPPED ov{};
        const quint64 at = quint64(pos + done);
        ov.Offset = DWORD(at & 0xffffffffu);
        ov.OffsetHigh = DWORD(at >> 32);
        DWORD got = 0;
        const DWORD want = DWORD(qMin<qint64>(n - done, 16 * 1024 * 1024));
        if (!ReadFile(HANDLE(m_handle), static_cast<char*>(out) + done, want, &got, &ov) || got == 0) break;
        done += got;
    }
    return done;
}
