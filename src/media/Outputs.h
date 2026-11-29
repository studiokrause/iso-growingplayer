#pragma once
#include <QString>
#include <mutex>

#include <gst/gst.h>

// Wyjscie NDI jednego odtwarzacza: appsrc (obraz UYVY i dzwiek float) -> ndisinkcombiner -> ndisink.
// ndisinkcombiner nie przyjmuje zmiany formatu obrazu w locie (odbiorniki dostawalyby stary rozmiar i klatkaz), dlatego
// przy nowym formacie zrodlo NDI jest tworzone od nowa pod ta sama nazwa - odbiorniki lacza sie ponownie.
// Wszystkie metody wola ten sam watek (watek odtwarzacza).
class NdiOutput {
public:
    NdiOutput() = default;
    ~NdiOutput() { stop(); }
    NdiOutput(const NdiOutput&) = delete;
    NdiOutput& operator=(const NdiOutput&) = delete;

    static bool available();                 // wtyczka NDI i srodowisko NDI
    bool start(const QString& name, QString& error);
    void stop();
    bool running() const { return m_pipeline; }
    // Zwraca opis bledu, gdy wyjscie przestalo dzialac (jednorazowo).
    QString takeError();
    // Jedna klatka i odpowiadajacy jej dzwiek. frame trzyma dane UYVY (nie jest przejmowany).
    void push(GstBuffer* frame, int width, int height, int fpsNum, int fpsDen, const float* audio, int samples);
    int receivers() const;

private:
    GstElement* m_pipeline = nullptr;
    GstElement* m_video = nullptr;
    GstElement* m_audio = nullptr;
    int m_width = 0, m_height = 0, m_num = 0, m_den = 0;
    GstClockTime m_time = 0;                 // os czasu wyjscia
    bool m_started = false;
    QString m_name, m_error;
};

// Odsluch na karcie dzwiekowej (WASAPI). Moze byc zasilany z watku odtwarzacza.
class AudioMonitor {
public:
    AudioMonitor() = default;
    ~AudioMonitor() { stop(); }
    AudioMonitor(const AudioMonitor&) = delete;
    AudioMonitor& operator=(const AudioMonitor&) = delete;

    // Lista urzadzen: (identyfikator, nazwa).
    static QList<QPair<QString, QString>> devices();
    void setDevice(const QString& id);
    void setVolume(double v);
    // source = numer odtwarzacza (0 / 1), ktorego dzwiek ma grac; -1 = cisza.
    void setSource(int source);
    int source() const;
    void push(int source, const float* audio, int samples);
    void stop();
    QString takeError();

private:
    bool startLocked();
    void stopLocked();

    mutable std::mutex m_mutex;
    GstElement* m_pipeline = nullptr;
    GstElement* m_src = nullptr;
    GstElement* m_vol = nullptr;
    QString m_device, m_error;
    double m_volume = 0.8;
    int m_source = -1;
    bool m_failed = false;
};
