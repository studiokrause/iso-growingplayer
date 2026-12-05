#pragma once
#include <QAbstractButton>
#include <QImage>
#include <QList>
#include <QSlider>
#include <QWidget>

// Duzy przycisk z rysowanym symbolem (jak w panelu sterowania ISO Recordera).
class KeyButton : public QAbstractButton {
    Q_OBJECT
public:
    enum Glyph { None, Play, Pause, Square, Prev, Next, StepBack, StepForward, ToStart, ToEnd, Dot };
    explicit KeyButton(const QString& text, Glyph glyph = None, QWidget* parent = nullptr);
    void setGlyph(Glyph g) { if (m_glyph != g) { m_glyph = g; update(); } }
    void setColor(const QColor& c) { m_color = c; update(); }     // kolor podswietlenia i tekstu
    void setLit(bool on) { if (m_lit != on) { m_lit = on; update(); } }
    void setLabel(const QString& text);
    void setCompact(int height = 26);
    QSize sizeHint() const override { return {m_width, m_height}; }
    QSize minimumSizeHint() const override { return sizeHint(); }
    int idealWidth() const;

signals:
    void rightClicked();

protected:
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    QFont textFont() const;
    Glyph m_glyph;
    int m_width = 40, m_height = 40;
    bool m_compact = false, m_lit = false;
    QColor m_color;
};

// Obraz odtwarzacza z opisem i komunikatem o buforowaniu.
class VideoView : public QWidget {
    Q_OBJECT
public:
    struct Overlay {
        QString tag;                  // lewy gorny rog
        QString title;                // dol, na srodku
        QString badge;                // prawy gorny rog
        QColor badgeColor;
        QString message;              // na srodku obrazu
        QString detail;
        double progress = -1;         // 0..1 = pasek bufora
        QColor frame;                 // ramka (niepoprawny = brak)
        bool operator==(const Overlay&) const = default;
    };
    explicit VideoView(QWidget* parent = nullptr);
    void setImage(const QImage& image);
    void setOverlay(const Overlay& overlay);

signals:
    void pixelSizeChanged(QSize size);
    void clicked();

protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void mousePressEvent(QMouseEvent*) override;

private:
    QImage m_image;
    Overlay m_overlay;
};

// Os czasu: dostepny material, bufor przy koncu rosnacego pliku, punkty A/B, markery playlisty i pozycja.
class Timeline : public QWidget {
    Q_OBJECT
public:
    struct Mark {
        qint64 inUs, outUs;
        bool current;
        bool operator==(const Mark&) const = default;
    };
    struct Data {
        qint64 startUs = 0;             // poczatek osi (klip playlisty: punkt wejscia)
        qint64 endUs = 0;
        qint64 posUs = 0;
        qint64 availableUs = 0;
        qint64 aUs = -1, bUs = -1;
        qint64 bufferUs = 0;            // > 0: plik rosnie
        double fps = 25;
        QList<Mark> marks;
        QList<QPair<qint64, QString>> flags;    // markery nagrania (ISO Recorder): polozenie i nazwa
        bool operator==(const Data&) const = default;
    };
    explicit Timeline(QWidget* parent = nullptr);
    void setData(const Data& data);
    void resetZoom();
    static QString timecode(qint64 us, double fps);

signals:
    void seek(qint64 posUs);

protected:
    bool event(QEvent* e) override;        // podpowiedz z nazwa markera
    void paintEvent(QPaintEvent*) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;

private:
    void window(qint64& from, qint64& to) const;
    qint64 timeAt(double x) const;
    double xAt(qint64 us) const;
    Data m_d;
    qint64 m_zoomLength = 0;       // 0 = caly material
    qint64 m_zoomStart = 0;
};

// Suwak predkosci 0..200 %: przyciaga do 100 %, dwuklik wraca do 100 %.
class SpeedSlider : public QSlider {
    Q_OBJECT
public:
    explicit SpeedSlider(QWidget* parent = nullptr);
    void showSpeed(double speed);           // bez sygnalu

signals:
    void speedChosen(double speed);

protected:
    void mousePressEvent(QMouseEvent*) override;
    void mouseDoubleClickEvent(QMouseEvent*) override;
};

// Przycisk odsluchu (sluchawki).
class PhonesButton : public QAbstractButton {
    Q_OBJECT
public:
    explicit PhonesButton(QWidget* parent = nullptr);
    QSize sizeHint() const override { return {28, 22}; }

protected:
    void paintEvent(QPaintEvent*) override;
};
