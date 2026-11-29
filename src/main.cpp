#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QIcon>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>

#include <gst/gst.h>
#include <windows.h>

#include "app/MainWindow.h"
#include "app/RemoteControl.h"
#include "app/Splash.h"
#include "app/Theme.h"
#include "core/AppCore.h"
#include "core/Lang.h"
#include "core/Verify.h"

extern "C" {
#include <libavutil/log.h>
}

// Argumenty (testy i zrzuty):
//   --folder sciezka      folder z nagraniami na to uruchomienie
//   --lang xx             jezyk interfejsu (en, pl, de, es, it, fr)
//   --buffer S            bufor na zywo
//   --mute                bez odsluchu na karcie dzwiekowej
//   --ndi                 wlacz oba wyjscia NDI
//   --osc-port N          wlacz sterowanie OSC na tym porcie
//   --remote-selftest     samokontrola zdalnego sterowania na plikach z --folder (kod wyjscia = liczba bledow)
//   --script plik         wykonaj polecenia z pliku (patrz MainWindow::command; dodatkowo "wait S", "report", "quit")
//   --screenshot plik     zrzut okna po --shot-delay ms (domyslnie 4000) i wyjscie
//   --quit-after S        wyjscie po S sekundach
//   --no-splash           bez ekranu powitalnego (nie pojawia sie tez w trybach testowych)
//   --shot-splash plik    zapisuje obraz ekranu powitalnego i konczy
//   --verify plik [--random N]                          porownanie dekodowania (bez okna)
//   --follow plik [--seconds S] [--interval ms] [--buffer S]   sledzenie rosnacego pliku (bez okna)
// Zmienna ISOGP_PROFILE=nazwa: osobny profil ustawien i playlisty (testy nie dotykaja prawdziwych ustawien).
//
// Paczka samodzielna: gdy obok EXE lezy katalog gstreamer-1.0\, GStreamer bierze wtyczki tylko stamtad
// (instalacja systemowa jest ignorowana), a rejestr wtyczek trafia do %LOCALAPPDATA%\IsoGrowingPlayer.
static void useBundledGStreamer() {
    namespace fs = std::filesystem;
    wchar_t exe[MAX_PATH * 4];
    if (!GetModuleFileNameW(nullptr, exe, DWORD(std::size(exe)))) return;
    const fs::path dir = fs::path(exe).parent_path();
    std::error_code ec;
    if (!fs::is_directory(dir / L"gstreamer-1.0", ec)) return;
    _wputenv_s(L"GST_PLUGIN_SYSTEM_PATH_1_0", (dir / L"gstreamer-1.0").c_str());
    _wputenv_s(L"GST_PLUGIN_PATH_1_0", L"");
    _wputenv_s(L"GST_PLUGIN_PATH", L"");
    _wputenv_s(L"GST_PLUGIN_SCANNER_1_0", (dir / L"gst-plugin-scanner.exe").c_str());
    _wputenv_s(L"GIO_MODULE_DIR", (dir / L"gio" / L"modules").c_str());
    wchar_t local[MAX_PATH * 4];
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", local, DWORD(std::size(local)))) {
        const fs::path data = fs::path(local) / L"IsoGrowingPlayer";
        fs::create_directories(data, ec);
        _wputenv_s(L"GST_REGISTRY_1_0", (data / L"gst-registry.bin").c_str());
    }
}

namespace {
// QSS nie potrafi sam narysowac strzalki listy rozwijanej.
QString arrowImage() {
    QPixmap pm(18, 12);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0x9a, 0x9a, 0x9a));
    p.drawPolygon(QPolygonF{QPointF(1, 1), QPointF(17, 1), QPointF(9, 11)});
    p.end();
    QDir().mkpath(Settings::dataDir());
    const QString path = QDir(Settings::dataDir()).filePath(QStringLiteral("combo_arrow.png"));
    pm.save(path);
    return path;
}

// Skrypt testowy: jedno polecenie w wierszu, wykonywane po kolei w petli zdarzen.
class Script : public QObject {
public:
    Script(const QString& file, QPointer<MainWindow>& window) : m_window(window) {
        QFile f(file);
        if (f.open(QIODevice::ReadOnly)) m_lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'));
        else ++m_errors;
        QTimer::singleShot(600, this, &Script::next);
    }

private:
    void next() {
        while (m_at < m_lines.size()) {
            const QString line = m_lines.at(m_at++).trimmed();
            if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) continue;
            QStringList parts = line.split(QLatin1Char(' '), Qt::SkipEmptyParts);
            const QString name = parts.takeFirst();
            if (name == QLatin1String("wait")) {
                QTimer::singleShot(int(parts.value(0).toDouble() * 1000), this, &Script::next);
                return;
            }
            if (name == QLatin1String("quit")) break;
            if (name == QLatin1String("until")) {
                // until SEKUNDY POCZATEK tekst - czeka, az w raporcie bedzie wiersz zaczynajacy sie od POCZATEK i zawierajacy tekst
                const double limit = parts.value(0).toDouble();
                m_untilPrefix = parts.value(1) + QLatin1Char(' ');
                m_untilText = parts.mid(2).join(QLatin1Char(' '));
                m_untilLine = int(m_at);
                m_until.start();
                m_untilLimit = qint64(limit * 1000);
                poll();
                return;
            }
            if (name == QLatin1String("report")) {
                std::printf("--- report %s\n%s", qPrintable(parts.join(QLatin1Char(' '))), m_window->report().toUtf8().constData());
            } else if (name == QLatin1String("echo")) {
                std::printf("%s\n", qPrintable(parts.join(QLatin1Char(' '))));
            } else if (!m_window->command(name, parts)) {
                std::printf("SCRIPT ERROR line %d: %s\n", int(m_at), qPrintable(line));
                ++m_errors;
            }
            std::fflush(stdout);
            QTimer::singleShot(30, this, &Script::next);     // petla zdarzen przerysowuje okno miedzy poleceniami
            return;
        }
        std::printf("script done errors=%d\n", m_errors);
        std::fflush(stdout);
        QCoreApplication::exit(m_errors);
    }
    void poll() {
        for (const QString& line : m_window->report().split(QLatin1Char('\n')))
            if (line.startsWith(m_untilPrefix) && line.contains(m_untilText)) {
                std::printf("until ok line=%d after=%.2f\n", m_untilLine, m_until.elapsed() / 1000.0);
                next();
                return;
            }
        if (m_until.elapsed() > m_untilLimit) {
            std::printf("SCRIPT ERROR line %d: timeout waiting for %s%s\n%s", m_untilLine, qPrintable(m_untilPrefix),
                        qPrintable(m_untilText), m_window->report().toUtf8().constData());
            ++m_errors;
            next();
            return;
        }
        QTimer::singleShot(50, this, &Script::poll);
    }
    QElapsedTimer m_until;
    qint64 m_untilLimit = 0;
    int m_untilLine = 0;
    QString m_untilPrefix, m_untilText;
    QPointer<MainWindow>& m_window;
    QStringList m_lines;
    qsizetype m_at = 0;
    int m_errors = 0;
};
}  // namespace

int main(int argc, char* argv[]) {
    av_log_set_level(AV_LOG_FATAL);
    bool tool = false;
    for (int i = 1; i < argc; ++i) tool = tool || !std::strcmp(argv[i], "--verify") || !std::strcmp(argv[i], "--follow");
    std::unique_ptr<QCoreApplication> core;
    if (tool) core = std::make_unique<QCoreApplication>(argc, argv);
    else {
        useBundledGStreamer();
        gst_init(&argc, &argv);
        core = std::make_unique<QApplication>(argc, argv);
    }
    const QStringList args = QCoreApplication::arguments();
    auto value = [&](const char* name, const QString& def = {}) {
        const int i = int(args.indexOf(QLatin1String(name)));
        return i >= 0 && i + 1 < args.size() ? args.at(i + 1) : def;
    };
    auto has = [&](const char* name) { return args.contains(QLatin1String(name)); };
    if (has("--verify")) return Verify::verify(value("--verify"), value("--random", QStringLiteral("40")).toInt());
    if (has("--follow"))
        return Verify::follow(value("--follow"), value("--seconds", QStringLiteral("20")).toInt(), value("--interval", QStringLiteral("500")).toInt(),
                              value("--buffer", QStringLiteral("2")).toDouble());

    QApplication& app = *static_cast<QApplication*>(core.get());
    QApplication::setApplicationName(QStringLiteral("IsoGrowingPlayer"));
    QApplication::setApplicationVersion(QStringLiteral(APP_VERSION));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icon.png")));
    app.installTranslator(Lang::buttonTranslator());

    const bool automation = has("--script") || has("--screenshot") || has("--remote-selftest") || has("--quit-after");

    // Ekran powitalny: 2,5 s przy zwyklym uruchomieniu, w osobnym watku - znika na czas takze przy dlugim starcie.
    {
        const QImage image(QStringLiteral(":/splash.png"));
        if (has("--shot-splash")) return image.save(value("--shot-splash")) ? 0 : 1;
        if (!automation && !has("--no-splash")) {
            const qreal dpr = QGuiApplication::primaryScreen() ? QGuiApplication::primaryScreen()->devicePixelRatio() : 1.0;
            Splash::show(dpr > 1.01 ? image.scaled(image.size() * dpr, Qt::KeepAspectRatio, Qt::SmoothTransformation) : image, 2500);
        }
    }
    Settings settings = Settings::load();
    if (has("--lang")) settings.language = value("--lang");
    if (has("--folder")) settings.folder = QDir::cleanPath(QDir(value("--folder")).absolutePath());
    if (has("--buffer")) settings.bufferSeconds = qBound(0.5, value("--buffer").toDouble(), 30.0);
    if (has("--mute")) settings.monitor = -1;
    if (has("--ndi")) settings.ndi[0] = settings.ndi[1] = true;
    if (has("--osc-port")) {
        settings.remote.osc = true;
        settings.remote.oscPort = qBound(1, value("--osc-port").toInt(), 65535);
    }
    Lang::set(settings.language);
    app.setStyleSheet(Theme::styleSheet(arrowImage()));

    int code = 0;
    {
        AppCore appCore(settings);
        RemoteControl remote(&appCore);
        QObject::connect(&remote, &RemoteControl::notice, &appCore, &AppCore::message);
        QPointer<MainWindow> window;
        std::function<void(const QString&)> rebuild = [&](const QString& language) {
            Lang::set(language);
            appCore.settings.language = language;
            appCore.settings.save();
            // okno budowane od nowa; odtwarzacze i wyjscia NDI pracuja dalej w AppCore
            MainWindow* old = window.data();
            auto* w = new MainWindow(&appCore);
            window = w;
            w->setRemote(&remote);
            remote.setWindow(w);
            QObject::connect(w, &MainWindow::languageRequested, &app, rebuild, Qt::QueuedConnection);
            if (old) {
                w->setGeometry(old->geometry());
                if (old->isMaximized()) w->showMaximized(); else w->show();
                old->hide();
                old->deleteLater();
            } else if (automation) {
                w->resize(1600, 900);       // stale okno dla zrzutow i testow
                w->show();
            } else {
                w->showMaximized();
            }
        };
        rebuild(settings.language);
        remote.apply(appCore.settings.remote);
        if (has("--remote-selftest"))
            QTimer::singleShot(800, &app, [&] {
                QString report;
                const int errors = remote.selfTest(&report);
                std::printf("%sremote selftest errors=%d\n", report.toUtf8().constData(), errors);
                std::fflush(stdout);
                QCoreApplication::exit(errors);
            });

        std::unique_ptr<Script> script;
        if (has("--script")) script = std::make_unique<Script>(value("--script"), window);
        if (has("--screenshot"))
            QTimer::singleShot(value("--shot-delay", QStringLiteral("4000")).toInt(), &app, [&] {
                window->command(QStringLiteral("shot"), {value("--screenshot")});
                QCoreApplication::quit();
            });
        if (has("--quit-after"))
            QTimer::singleShot(int(value("--quit-after").toDouble() * 1000), &app, &QCoreApplication::quit);
        code = app.exec();
        appCore.playlist.flush();
        appCore.settings.save();
        delete window.data();
    }
    // Wyladowywanie bibliotek po zwyklym wyjsciu potrafi zawiesic proces (NDI) - po zamknieciu wszystkiego konczymy od razu.
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), UINT(code));
    return code;
}
