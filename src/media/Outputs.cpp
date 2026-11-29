#include "Outputs.h"

#include <QList>
#include <QPair>
#include <cstring>

#include <gst/app/gstappsrc.h>

namespace {
constexpr int kRate = 48000;

QString busError(GstElement* pipeline) {
    QString out;
    GstBus* bus = gst_element_get_bus(pipeline);
    while (GstMessage* m = gst_bus_pop_filtered(bus, GST_MESSAGE_ERROR)) {
        GError* err = nullptr;
        gst_message_parse_error(m, &err, nullptr);
        if (err) out = QString::fromUtf8(err->message);
        g_clear_error(&err);
        gst_message_unref(m);
    }
    gst_object_unref(bus);
    return out;
}

GstBuffer* audioBuffer(const float* data, int samples) {
    const gsize n = gsize(samples) * 2 * sizeof(float);
    GstBuffer* b = gst_buffer_new_allocate(nullptr, n, nullptr);
    gst_buffer_fill(b, 0, data, n);
    return b;
}
}  // namespace

// ---------------------------------------------------------------- NDI
bool NdiOutput::available() {
    for (const char* name : {"ndisink", "ndisinkcombiner"}) {
        GstElementFactory* f = gst_element_factory_find(name);
        if (!f) return false;
        gst_object_unref(f);
    }
    return true;
}

bool NdiOutput::start(const QString& name, QString& error) {
    stop();
    if (!available()) {
        error = QStringLiteral("NDI");
        return false;
    }
    GError* err = nullptr;
    m_pipeline = gst_parse_launch(
        "appsrc name=v is-live=true format=time block=false max-buffers=6 leaky-type=downstream ! c.video "
        "ndisinkcombiner name=c ! ndisink name=s sync=false async=false "
        "appsrc name=a is-live=true format=time block=false max-buffers=20 leaky-type=downstream "
        "caps=audio/x-raw,format=F32LE,rate=48000,channels=2,layout=interleaved ! queue ! c.audio",
        &err);
    if (!m_pipeline || err) {
        error = err ? QString::fromUtf8(err->message) : QStringLiteral("pipeline");
        g_clear_error(&err);
        stop();
        return false;
    }
    GstElement* sink = gst_bin_get_by_name(GST_BIN(m_pipeline), "s");
    g_object_set(sink, "ndi-name", name.toUtf8().constData(), nullptr);
    gst_object_unref(sink);
    m_name = name;
    m_video = gst_bin_get_by_name(GST_BIN(m_pipeline), "v");
    m_audio = gst_bin_get_by_name(GST_BIN(m_pipeline), "a");
    m_width = m_height = m_num = m_den = 0;
    m_time = 0;
    m_started = false;
    m_error.clear();
    return true;
}

void NdiOutput::stop() {
    if (m_pipeline) gst_element_set_state(m_pipeline, GST_STATE_NULL);
    if (m_video) gst_object_unref(m_video);
    if (m_audio) gst_object_unref(m_audio);
    if (m_pipeline) gst_object_unref(m_pipeline);
    m_pipeline = m_video = m_audio = nullptr;
    m_started = false;
}

QString NdiOutput::takeError() {
    if (m_pipeline && m_started) {
        const QString e = busError(m_pipeline);
        if (!e.isEmpty()) m_error = e;
    }
    const QString e = m_error;
    m_error.clear();
    return e;
}

void NdiOutput::push(GstBuffer* frame, int width, int height, int fpsNum, int fpsDen, const float* audio, int samples) {
    if (!m_pipeline || !frame || fpsNum <= 0 || fpsDen <= 0) return;
    if (m_started && (width != m_width || height != m_height || fpsNum != m_num || fpsDen != m_den)) {
        QString error;
        if (!start(m_name, error)) {
            m_error = error;
            return;
        }
    }
    if (width != m_width || height != m_height || fpsNum != m_num || fpsDen != m_den) {
        GstCaps* caps = gst_caps_new_simple("video/x-raw", "format", G_TYPE_STRING, "UYVY", "width", G_TYPE_INT, width, "height",
                                            G_TYPE_INT, height, "framerate", GST_TYPE_FRACTION, fpsNum, fpsDen,
                                            "pixel-aspect-ratio", GST_TYPE_FRACTION, 1, 1, "colorimetry", G_TYPE_STRING,
                                            height >= 720 ? "bt709" : "bt601", nullptr);
        gst_app_src_set_caps(GST_APP_SRC(m_video), caps);
        gst_caps_unref(caps);
        m_width = width;
        m_height = height;
        m_num = fpsNum;
        m_den = fpsDen;
    }
    if (!m_started) {
        if (gst_element_set_state(m_pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
            m_error = busError(m_pipeline);
            if (m_error.isEmpty()) m_error = QStringLiteral("NDI");
            stop();
            return;
        }
        m_started = true;
    }
    const GstClockTime duration = gst_util_uint64_scale(GST_SECOND, guint64(fpsDen), guint64(fpsNum));
    // os czasu trzyma sie zegara pipeline'u - po przerwie (dlugie dekodowanie) przeskakujemy do biezacej chwili
    GstClockTime running = 0;
    if (GstClock* clock = gst_element_get_clock(m_pipeline)) {
        const GstClockTime now = gst_clock_get_time(clock), base = gst_element_get_base_time(m_pipeline);
        if (now > base) running = now - base;
        gst_object_unref(clock);
    }
    if (running > m_time + 4 * duration || m_time > running + 8 * duration) m_time = running;
    GstBuffer* v = gst_buffer_copy(frame);      // wspoldzielone dane obrazu, wlasne znaczniki
    GST_BUFFER_PTS(v) = m_time;
    GST_BUFFER_DURATION(v) = duration;
    GstBuffer* a = audioBuffer(audio, samples);
    GST_BUFFER_PTS(a) = m_time;
    GST_BUFFER_DURATION(a) = duration;
    m_time += duration;
    gst_app_src_push_buffer(GST_APP_SRC(m_audio), a);
    gst_app_src_push_buffer(GST_APP_SRC(m_video), v);
}

// ---------------------------------------------------------------- odsluch
QList<QPair<QString, QString>> AudioMonitor::devices() {
    QList<QPair<QString, QString>> out;
    GstDeviceProvider* p = gst_device_provider_factory_get_by_name("wasapi2deviceprovider");
    if (!p) return out;
    GList* list = gst_device_provider_get_devices(p);
    for (GList* i = list; i; i = i->next) {
        GstDevice* d = GST_DEVICE(i->data);
        gchar* klass = gst_device_get_device_class(d);
        if (klass && std::strstr(klass, "Sink")) {
            GstStructure* s = gst_device_get_properties(d);
            const gchar* id = s ? gst_structure_get_string(s, "device.id") : nullptr;
            gchar* name = gst_device_get_display_name(d);
            if (id && name) out.append({QString::fromUtf8(id), QString::fromUtf8(name)});
            g_free(name);
            if (s) gst_structure_free(s);
        }
        g_free(klass);
    }
    g_list_free_full(list, gst_object_unref);
    gst_object_unref(p);
    return out;
}

bool AudioMonitor::startLocked() {
    if (m_pipeline) return true;
    if (m_failed) return false;
    GError* err = nullptr;
    m_pipeline = gst_parse_launch(
        "appsrc name=in is-live=true format=time do-timestamp=true block=false max-buffers=12 leaky-type=downstream "
        "caps=audio/x-raw,format=F32LE,rate=48000,channels=2,layout=interleaved ! audioconvert ! audioresample "
        "! volume name=vol ! wasapi2sink name=out sync=false",
        &err);
    if (!m_pipeline || err) {
        m_error = err ? QString::fromUtf8(err->message) : QStringLiteral("pipeline");
        g_clear_error(&err);
        stopLocked();
        m_failed = true;
        return false;
    }
    m_src = gst_bin_get_by_name(GST_BIN(m_pipeline), "in");
    m_vol = gst_bin_get_by_name(GST_BIN(m_pipeline), "vol");
    if (!m_device.isEmpty()) {
        GstElement* out = gst_bin_get_by_name(GST_BIN(m_pipeline), "out");
        g_object_set(out, "device", m_device.toUtf8().constData(), nullptr);
        gst_object_unref(out);
    }
    g_object_set(m_vol, "volume", m_volume, nullptr);
    if (gst_element_set_state(m_pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
        m_error = busError(m_pipeline);
        if (m_error.isEmpty()) m_error = QStringLiteral("WASAPI");
        stopLocked();
        m_failed = true;
        return false;
    }
    return true;
}

void AudioMonitor::stopLocked() {
    if (m_pipeline) gst_element_set_state(m_pipeline, GST_STATE_NULL);
    if (m_src) gst_object_unref(m_src);
    if (m_vol) gst_object_unref(m_vol);
    if (m_pipeline) gst_object_unref(m_pipeline);
    m_pipeline = m_src = m_vol = nullptr;
}

void AudioMonitor::stop() {
    std::lock_guard<std::mutex> lock(m_mutex);
    stopLocked();
}

void AudioMonitor::setDevice(const QString& id) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id == m_device && !m_failed) return;
    m_device = id;
    m_failed = false;
    stopLocked();
}

void AudioMonitor::setVolume(double v) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_volume = qBound(0.0, v, 1.0);
    if (m_vol) g_object_set(m_vol, "volume", m_volume, nullptr);
}

void AudioMonitor::setSource(int source) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (source == m_source) return;
    m_source = source;
    m_failed = false;
    if (source < 0) stopLocked();
}

int AudioMonitor::source() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_source;
}

void AudioMonitor::push(int source, const float* audio, int samples) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (source != m_source || !startLocked()) return;
    const QString e = busError(m_pipeline);
    if (!e.isEmpty()) {
        m_error = e;
        m_failed = true;
        stopLocked();
        return;
    }
    gst_app_src_push_buffer(GST_APP_SRC(m_src), audioBuffer(audio, samples));
}

QString AudioMonitor::takeError() {
    std::lock_guard<std::mutex> lock(m_mutex);
    const QString e = m_error;
    m_error.clear();
    return e;
}
