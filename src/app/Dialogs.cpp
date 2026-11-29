#include "Dialogs.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include "RemoteControl.h"
#include "core/Lang.h"
#include "media/Outputs.h"

namespace {
int run(QDialog& d, const QString& screenshot) {
    if (!screenshot.isEmpty())
        QTimer::singleShot(600, &d, [&d, screenshot] {
            d.grab().save(screenshot);
            d.reject();
        });
    return d.exec();
}

QDoubleSpinBox* seconds(double value, double min, double max) {
    auto* s = new QDoubleSpinBox;
    s->setRange(min, max);
    s->setDecimals(2);
    s->setValue(value);
    s->setSuffix(QStringLiteral(" s"));
    return s;
}
// Zdalne sterowanie (OSC i MIDI) z lista przypisan MIDI i trybem nauki - sekcja okna Ustawien.
class RemoteEditor : public QWidget {
public:
    RemoteEditor(const RemoteSettings& r, RemoteControl* control) {
        auto* v = new QVBoxLayout(this);
        v->setContentsMargins(0, 0, 0, 0);
        auto note = [v](const QString& text) {
            auto* l = new QLabel(text);
            l->setObjectName(QStringLiteral("note"));
            l->setWordWrap(true);
            v->addWidget(l);
        };
        note(T("Control the player from OSC software, a Stream Deck (Bitfocus Companion) or a MIDI controller. All paths and the "
               "default MIDI notes are described in docs/Remote-Control.md. Applied when you press OK."));
        auto* f = new QFormLayout;
        f->setHorizontalSpacing(14);
        v->addLayout(f);
        auto port = [](int value) {
            auto* box = new QSpinBox;
            box->setRange(1, 65535);
            box->setValue(value);
            return box;
        };
        m_osc = new QCheckBox(T("Listen for OSC commands (UDP)"));
        m_osc->setChecked(r.osc);
        f->addRow(QStringLiteral("OSC"), m_osc);
        m_oscPort = port(r.oscPort);
        f->addRow(T("OSC port"), m_oscPort);
        m_reply = new QCheckBox(T("Send the status back to the sender"));
        m_reply->setChecked(r.reply);
        f->addRow(T("Feedback"), m_reply);
        auto* fbRow = new QHBoxLayout;
        m_fbHost = new QLineEdit(r.fbHost);
        m_fbHost->setPlaceholderText(QStringLiteral("192.168.0.20"));
        m_fbPort = port(r.fbPort);
        fbRow->addWidget(m_fbHost, 1);
        fbRow->addWidget(m_fbPort);
        f->addRow(T("Also send status to"), fbRow);

        m_midi = new QCheckBox(T("Use MIDI"));
        m_midi->setChecked(r.midi);
        f->addRow(QStringLiteral("MIDI"), m_midi);
        auto devices = [](const QStringList& names, const QString& current) {
            auto* box = new QComboBox;
            box->addItem(T("None"), QString());
            for (const QString& n : names) box->addItem(n, n);
            // zapamietane, a odlaczone urzadzenie zostaje na liscie - nie gubimy wyboru
            if (!current.isEmpty() && box->findData(current) < 0) box->addItem(current, current);
            box->setCurrentIndex(qMax(0, box->findData(current)));
            return box;
        };
        m_midiIn = devices(RemoteControl::midiInputs(), r.midiIn);
        f->addRow(T("MIDI input"), m_midiIn);
        m_midiOut = devices(RemoteControl::midiOutputs(), r.midiOut);
        f->addRow(T("MIDI output (button lights)"), m_midiOut);
        m_channel = new QSpinBox;
        m_channel->setRange(0, 16);
        m_channel->setSpecialValueText(T("Any"));
        m_channel->setValue(r.midiChannel);
        f->addRow(T("MIDI channel"), m_channel);

        note(T("MIDI mapping: select a command, press Learn and then press a button (or move a fader) on the controller."));
        m_bindings = RemoteControl::parseBindings(r.midiMap);
        auto* table = new QTableWidget(RemoteControl::midiCommandCount(), 2);
        table->setHorizontalHeaderLabels({T("Command"), T("MIDI message")});
        table->verticalHeader()->setVisible(false);
        table->horizontalHeader()->setStretchLastSection(true);
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        table->setColumnWidth(1, 190);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setFixedHeight(260);
        auto fill = [this, table] {
            for (int i = 0; i < m_bindings.size(); ++i) {
                table->setItem(i, 0, new QTableWidgetItem(RemoteControl::midiCommandName(i)));
                table->setItem(i, 1, new QTableWidgetItem(RemoteControl::describeBinding(m_bindings[i])));
            }
        };
        fill();
        table->selectRow(0);
        v->addWidget(table);
        auto* status = new QLabel;
        status->setObjectName(QStringLiteral("note"));
        v->addWidget(status);
        auto* tools = new QHBoxLayout;
        auto* learn = new QPushButton(T("Learn"));
        auto* clear = new QPushButton(T("Clear"));
        auto* reset = new QPushButton(T("Reset to defaults"));
        for (QPushButton* b : {learn, clear, reset}) {
            b->setAutoDefault(false);
            tools->addWidget(b);
        }
        tools->addStretch();
        v->addLayout(tools);
        auto start = [this, control, table, status] {
            if (table->currentRow() < 0) return;
            if (m_midiIn->currentData().toString().isEmpty()) {
                status->setText(T("Choose the MIDI input first."));
                return;
            }
            status->setText(T("Press a button or move a fader on the controller…"));
            control->beginLearn(m_midiIn->currentData().toString());
        };
        QObject::connect(learn, &QPushButton::clicked, this, start);
        QObject::connect(table, &QTableWidget::cellDoubleClicked, this, start);
        QObject::connect(clear, &QPushButton::clicked, this, [this, table, fill] {
            const int row = table->currentRow();
            if (row < 0) return;
            m_bindings[row] = {};
            fill();
            table->selectRow(row);
        });
        QObject::connect(reset, &QPushButton::clicked, this, [this, fill] {
            m_bindings = RemoteControl::defaultBindings();
            fill();
        });
        QObject::connect(control, &RemoteControl::midiLearned, this, [this, table, status, fill](int type, int number, int ch) {
            const int row = table->currentRow();
            if (row < 0) return;
            if (RemoteControl::midiCommandAnalog(row) && type != 2) {
                status->setText(T("A fader needs a CC message."));
                return;
            }
            for (RemoteControl::MidiBinding& b : m_bindings)        // ta sama wiadomosc nie moze sterowac dwoma poleceniami
                if (b.type == type && b.number == number && (b.channel == 0 || b.channel == ch)) b = {};
            m_bindings[row] = {type, number, ch};
            fill();
            table->selectRow(row);
            status->setText(RemoteControl::midiCommandName(row) + QStringLiteral(": ") + RemoteControl::describeBinding(m_bindings[row]));
        });
    }

    void save(RemoteSettings& out) const {
        out.osc = m_osc->isChecked();
        out.oscPort = m_oscPort->value();
        out.reply = m_reply->isChecked();
        out.fbHost = m_fbHost->text().trimmed();
        out.fbPort = m_fbPort->value();
        out.midi = m_midi->isChecked();
        out.midiIn = m_midiIn->currentData().toString();
        out.midiOut = m_midiOut->currentData().toString();
        out.midiChannel = m_channel->value();
        out.midiMap = RemoteControl::serializeBindings(m_bindings);
    }

private:
    QCheckBox *m_osc = nullptr, *m_reply = nullptr, *m_midi = nullptr;
    QSpinBox *m_oscPort = nullptr, *m_fbPort = nullptr, *m_channel = nullptr;
    QLineEdit* m_fbHost = nullptr;
    QComboBox *m_midiIn = nullptr, *m_midiOut = nullptr;
    QList<RemoteControl::MidiBinding> m_bindings;
};
}  // namespace

bool Dialogs::settings(QWidget* parent, Settings& s, ShortcutMap& keys, RemoteControl* control, Section section, const QString& screenshot) {
    QDialog d(parent);
    d.setWindowTitle(T("Settings"));
    d.setMinimumWidth(660);
    // tresc przewija sie, przyciski OK / Cancel zostaja na dole
    auto* outer = new QVBoxLayout(&d);
    outer->setContentsMargins(0, 0, 0, 10);
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto* content = new QWidget;
    scroll->setWidget(content);
    outer->addWidget(scroll, 1);
    auto* v = new QVBoxLayout(content);
    v->setContentsMargins(18, 14, 18, 14);
    const QRect avail = parent && parent->screen() ? parent->screen()->availableGeometry() : QRect(0, 0, 1280, 800);
    d.resize(680, qMin(860, avail.height() - 90));
    auto* f = new QFormLayout;
    f->setHorizontalSpacing(14);
    v->addLayout(f);

    auto* subfolders = new QCheckBox(T("Include subfolders"));
    subfolders->setChecked(s.subfolders);
    f->addRow(T("Source folder"), subfolders);

    auto* buffer = seconds(s.bufferSeconds, 0.5, 30);
    buffer->setDecimals(1);
    buffer->setSingleStep(0.5);
    f->addRow(T("Live buffer"), buffer);
    auto* note = new QLabel(T("Playback of a growing file stays this far behind its end; after reaching it the player waits until the buffer is full again."));
    note->setObjectName(QStringLiteral("note"));
    note->setWordWrap(true);
    f->addRow(QString(), note);

    auto* follow = new QCheckBox(T("Continue with the next part of a split recording"));
    follow->setChecked(s.followParts);
    f->addRow(T("Player"), follow);

    auto* keepSpeed = new QCheckBox(T("Keep the last set speed when moving to the next playlist marker"));
    keepSpeed->setChecked(s.keepSpeed);
    f->addRow(T("Playlist"), keepSpeed);
    auto* keepNote = new QLabel(T("After you change the speed of the playlist player, the following markers play at that speed instead of the speed saved in them."));
    keepNote->setObjectName(QStringLiteral("note"));
    keepNote->setWordWrap(true);
    f->addRow(QString(), keepNote);

    auto* customRow = new QHBoxLayout;
    std::array<QDoubleSpinBox*, 4> custom{};
    for (int i = 0; i < 4; ++i) {
        custom[size_t(i)] = seconds(s.custom[size_t(i)], 0.5, 3600);
        custom[size_t(i)]->setDecimals(1);
        custom[size_t(i)]->setPrefix(QStringLiteral("C%1: ").arg(i + 1));
        customRow->addWidget(custom[size_t(i)]);
    }
    f->addRow(T("Custom markers"), customRow);

    auto* name0 = new QLineEdit(s.ndiName[0]);
    auto* name1 = new QLineEdit(s.ndiName[1]);
    f->addRow(T("NDI name — player"), name0);
    f->addRow(T("NDI name — playlist"), name1);

    auto* size = new QComboBox;
    size->addItem(T("Same as the file"), QSize(0, 0));
    for (const QSize& z : {QSize(1280, 720), QSize(1920, 1080), QSize(3840, 2160)})
        size->addItem(QStringLiteral("%1 × %2").arg(z.width()).arg(z.height()), z);
    size->setCurrentIndex(qMax(0, size->findData(QSize(s.format.width, s.format.height))));
    auto* fps = new QComboBox;
    fps->addItem(T("Same as the file"), 0.0);
    for (double r : {23.976, 24.0, 25.0, 29.97, 30.0, 50.0, 59.94, 60.0}) fps->addItem(QStringLiteral("%1 fps").arg(r), r);
    fps->setCurrentIndex(qMax(0, fps->findData(s.format.fps)));
    auto* formatRow = new QHBoxLayout;
    formatRow->addWidget(size, 1);
    formatRow->addWidget(fps, 1);
    f->addRow(T("NDI output format"), formatRow);
    auto* formatNote = new QLabel(T("The NDI source restarts when the output format changes. Choose a fixed format if your recordings differ."));
    formatNote->setObjectName(QStringLiteral("note"));
    formatNote->setWordWrap(true);
    f->addRow(QString(), formatNote);

    auto* device = new QComboBox;
    device->addItem(T("Default device"), QString());
    for (const auto& dev : AudioMonitor::devices()) device->addItem(dev.second, dev.first);
    device->setCurrentIndex(qMax(0, device->findData(s.monitorDevice)));
    f->addRow(T("Monitoring device"), device);
    auto* volume = new QSlider(Qt::Horizontal);
    volume->setRange(0, 100);
    volume->setValue(int(s.volume * 100));
    f->addRow(T("Monitoring volume"), volume);
    auto* vari = new QCheckBox(T("Play sound at speeds other than 100% (50–200%, pitch changes)"));
    vari->setChecked(s.varispeedAudio);
    f->addRow(T("Sound"), vari);

    auto section_title = [v](const QString& text) {
        auto* l = new QLabel(text);
        l->setStyleSheet(QStringLiteral("font-weight:700; color:#f0f0f0; padding-top:14px;"));
        v->addWidget(l);
        return l;
    };
    QLabel* remoteHeading = nullptr;
    RemoteEditor* remote = nullptr;
    if (control) {
        remoteHeading = section_title(T("Remote control — OSC, MIDI, Stream Deck"));
        remote = new RemoteEditor(s.remote, control);
        v->addWidget(remote);
    }
    QLabel* heading = section_title(T("Keyboard shortcuts"));
    auto* help = new QLabel(T("Keys that work in the main window. One key combination runs one action. Applied when you press OK."));
    help->setObjectName(QStringLiteral("note"));
    help->setWordWrap(true);
    v->addWidget(help);
    auto* editor = new ShortcutEditor(keys);
    v->addWidget(editor);
    v->addStretch();

    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->setContentsMargins(18, 0, 18, 0);
    QObject::connect(box, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    outer->addWidget(box);
    if (QLabel* target = section == Section::Keys ? heading : section == Section::Remote ? remoteHeading : nullptr)
        QTimer::singleShot(0, &d, [scroll, target, content] { scroll->verticalScrollBar()->setValue(target->mapTo(content, QPoint(0, 0)).y()); });
    const int result = run(d, screenshot);
    if (control) control->cancelLearn();
    if (result != QDialog::Accepted) return false;
    if (remote) remote->save(s.remote);
    s.keepSpeed = keepSpeed->isChecked();
    keys = editor->map();
    s.subfolders = subfolders->isChecked();
    s.bufferSeconds = buffer->value();
    s.followParts = follow->isChecked();
    for (int i = 0; i < 4; ++i) s.custom[size_t(i)] = custom[size_t(i)]->value();
    if (!name0->text().trimmed().isEmpty()) s.ndiName[0] = name0->text().trimmed();
    if (!name1->text().trimmed().isEmpty()) s.ndiName[1] = name1->text().trimmed();
    if (s.ndiName[1] == s.ndiName[0]) s.ndiName[1] += QStringLiteral(" 2");
    s.format = {size->currentData().toSize().width(), size->currentData().toSize().height(), fps->currentData().toDouble()};
    s.monitorDevice = device->currentData().toString();
    s.volume = volume->value() / 100.0;
    s.varispeedAudio = vari->isChecked();
    return true;
}

bool Dialogs::clip(QWidget* parent, Clip& c, double fps) {
    QDialog d(parent);
    d.setWindowTitle(T("Marker"));
    d.setMinimumWidth(360);
    auto* v = new QVBoxLayout(&d);
    auto* f = new QFormLayout;
    v->addLayout(f);
    auto* name = new QLineEdit(c.name);
    f->addRow(T("Name"), name);
    auto* in = seconds(c.inUs / 1e6, 0, 1e6);
    auto* out = seconds(c.outUs / 1e6, 0, 1e6);
    const double frame = fps > 1 ? 1.0 / fps : 0.04;
    in->setSingleStep(frame);
    out->setSingleStep(frame);
    f->addRow(T("In point"), in);
    f->addRow(T("Out point"), out);
    auto* speed = new QSpinBox;
    speed->setRange(0, 200);
    speed->setSuffix(QStringLiteral(" %"));
    speed->setValue(int(c.speed * 100 + 0.5));
    f->addRow(T("Speed"), speed);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(box, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(box, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    v->addWidget(box);
    if (d.exec() != QDialog::Accepted) return false;
    const qint64 a = qint64(in->value() * 1e6), b = qint64(out->value() * 1e6);
    if (b <= a) return false;
    c.name = name->text().trimmed().isEmpty() ? c.name : name->text().trimmed();
    c.inUs = a;
    c.outUs = b;
    c.speed = speed->value() / 100.0;
    return true;
}
