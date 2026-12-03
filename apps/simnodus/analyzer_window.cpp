// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
#include "analyzer_window.hpp"

#include "logic_widget.hpp"
#include "uart_terminal.hpp"

#include "app_settings.hpp"
#include "run_controller.hpp"
#include "theme.hpp"

#include "model/engineering.hpp"
#include "sim/measurements.hpp"
#include "sim/vcd.hpp"

#include <QHBoxLayout>
#include <QListWidget>
#include <QAction>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QSplitter>
#include <QTabWidget>
#include <QTextStream>
#include <QToolBar>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>

namespace simnodus::ui {
namespace {

const double timebase_steps[] = {1e-6, 2e-6, 5e-6, 1e-5, 2e-5, 5e-5, 1e-4, 2e-4, 5e-4, 1e-3, 2e-3, 5e-3,
    1e-2, 2e-2, 5e-2, 0.1, 0.2, 0.5, 1.0};
const double scale_steps[] = {1e-6, 2e-6, 5e-6, 1e-5, 2e-5, 5e-5, 1e-4, 2e-4, 5e-4, 1e-3, 2e-3, 5e-3, 1e-2, 2e-2,
    5e-2, 0.1, 0.2, 0.5, 1, 2, 5, 10, 20, 50, 100};

QString quantity(double value, const QString& unit)
{
    return QString::fromStdString(model::format_engineering(value, 4)) + unit;
}

} // namespace

void AnalyzerWindow::add_run_action(QAction* action)
{
    QAction* first = toolbar_->actions().value(0);
    toolbar_->insertAction(first, action);
    toolbar_->insertSeparator(first);
    toolbar_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
}

AnalyzerWindow::AnalyzerWindow(QWidget* parent) : QMainWindow(parent)
{
    setObjectName(QStringLiteral("analyzerWindow"));
    setWindowTitle(tr("Signal Analyzer - SimNodus"));
    // Closing the main window ends the application even if this one is open.
    setAttribute(Qt::WA_QuitOnClose, false);
    resize(960, 600);

    auto* toolbar = toolbar_ = addToolBar(tr("Analyzer"));
    toolbar->setObjectName(QStringLiteral("analyzerToolbar"));
    toolbar->setMovable(false);
    display_run_ = toolbar->addAction(tr("Stop display"));
    display_run_->setCheckable(true);
    display_run_->setToolTip(tr("Freeze the display without stopping the simulation"));
    auto* auto_action = toolbar->addAction(tr("Autoscale"), this, &AnalyzerWindow::autoscale);
    auto_action->setToolTip(tr("Fit every channel's scale to its signal"));
    cursors_ = toolbar->addAction(tr("Cursors"));
    cursors_->setCheckable(true);
    toolbar->addSeparator();
    toolbar->addAction(tr("Export CSV..."), this, &AnalyzerWindow::export_csv_dialog);
    toolbar->addAction(tr("Export PNG..."), this, &AnalyzerWindow::export_png_dialog);

    auto* splitter = new QSplitter(Qt::Horizontal);
    splitter->setObjectName(QStringLiteral("analyzerSplitter"));
    splitter->setChildrenCollapsible(false);
    splitter->addWidget(build_controls());

    tabs_ = new QTabWidget;
    tabs_->setObjectName(QStringLiteral("analyzerTabs"));
    tabs_->setDocumentMode(true);
    auto* scope_page = new QWidget;
    auto* scope_layout = new QVBoxLayout(scope_page);
    scope_layout->setContentsMargins(4, 4, 4, 4);
    scope_ = new ScopeWidget;
    scope_layout->addWidget(scope_, 1);
    measurements_ = new QLabel(tr("Add a probe on the schematic and run the simulation."));
    measurements_->setObjectName(QStringLiteral("measurementRow"));
    measurements_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    measurements_->setWordWrap(true);
    scope_layout->addWidget(measurements_);
    tabs_->addTab(scope_page, tr("Scope"));
    tabs_->addTab(build_logic_page(), tr("Logic"));
    terminal_ = new UartTerminal;
    terminal_->setObjectName(QStringLiteral("uartTerminal"));
    tabs_->addTab(terminal_, tr("UART"));
    splitter->addWidget(tabs_);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({240, 720});
    setCentralWidget(splitter);

    connect(display_run_, &QAction::toggled, this, [this](bool stopped) {
        scope_->set_display_running(!stopped);
        display_run_->setText(stopped ? tr("Run display") : tr("Stop display"));
        if (!stopped) {
            single_done_ = false;
        }
    });
    connect(cursors_, &QAction::toggled, scope_, &ScopeWidget::set_cursors_enabled);
    connect(scope_, &ScopeWidget::cursors_changed, this, [this] {
        measurements_due_ = true;
        update_measurements();
    });
    connect(scope_, &ScopeWidget::cursors_changed, this, [this] {
        if (logic_) {
            logic_->set_cursors(scope_->cursors_enabled(), scope_->cursor(0), scope_->cursor(1));
            update_transitions();
        }
    });
    connect(scope_, &ScopeWidget::window_changed, this, [this] {
        measurements_due_ = true;
        update_measurements();
    });
    // The scope's left margin: clicking a channel's 0 V marker selects it, dragging moves it (SN-189).
    // Connected here, not in build_controls(): the scope does not exist yet when the controls are built.
    connect(scope_, &ScopeWidget::trace_selected, this, [this](int index) {
        if (auto* item = channels_->topLevelItem(index)) {
            channels_->setCurrentItem(item);
        }
    });
    connect(scope_, &ScopeWidget::offset_changed, this, [this](int index, double offset) {
        if (index >= 0 && static_cast<std::size_t>(index) < offsets_.size()) {
            offsets_[static_cast<std::size_t>(index)] = offset;
            automatic_[static_cast<std::size_t>(index)] = false; // placed by hand: Autoscale no longer moves it
            show_scale(static_cast<std::size_t>(index));
        }
    });
    connect(timebase_, &QComboBox::currentIndexChanged, this, [this](int index) {
        scope_->set_seconds_per_division(timebase_->itemData(index).toDouble());
        refresh();
    });
    timer_.setInterval(33); // about 30 Hz (NF-03)
    connect(&timer_, &QTimer::timeout, this, &AnalyzerWindow::refresh);
}

QWidget* AnalyzerWindow::build_controls()
{
    auto* panel = new QWidget;
    controls_ = panel;
    panel->setObjectName(QStringLiteral("analyzerControls"));
    auto* layout = new QVBoxLayout(panel);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);

    layout->addWidget(theme::make_caption(tr("Channels")));
    channels_ = new QTreeWidget;
    channels_->setHeaderLabels({tr("Channel"), tr("Scale")});
    channels_->setRootIsDecorated(false);
    channels_->setFrameShape(QFrame::NoFrame);
    channels_->setObjectName(QStringLiteral("channelList"));
    layout->addWidget(channels_, 1);
    connect(channels_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item) {
        const int index = channels_->indexOfTopLevelItem(item);
        if (index >= 0 && static_cast<std::size_t>(index) < visible_.size()) {
            visible_[static_cast<std::size_t>(index)] = item->checkState(0) == Qt::Checked;
            QTimer::singleShot(0, this, &AnalyzerWindow::refresh); // refresh may rebuild this list
        }
    });
    connect(channels_, &QTreeWidget::currentItemChanged, this, [this] {
        measurements_due_ = true;
        scope_->set_selected_trace(channels_->indexOfTopLevelItem(channels_->currentItem()));
        update_measurements();
    });
    layout->addWidget(theme::make_caption(tr("Timebase")));
    auto* timebase_form = new QFormLayout;
    timebase_form->setContentsMargins(6, 0, 6, 0);
    timebase_ = new QComboBox;
    timebase_->setObjectName(QStringLiteral("timebase"));
    for (double step : timebase_steps) {
        timebase_->addItem(tr("%1/div").arg(format_seconds(step)), step);
    }
    timebase_->setCurrentIndex(15); // 100 ms/div suits interactive runs
    timebase_form->addRow(tr("Time"), timebase_);
    mode_ = new QComboBox;
    mode_->addItems({tr("Roll"), tr("Triggered")});
    mode_->setObjectName(QStringLiteral("scopeMode"));
    timebase_form->addRow(tr("Mode"), mode_);
    layout->addLayout(timebase_form);

    layout->addWidget(theme::make_caption(tr("Trigger")));
    auto* trigger_form = new QFormLayout;
    trigger_form->setContentsMargins(6, 0, 6, 6);
    trigger_source_ = new QComboBox;
    trigger_form->addRow(tr("Source"), trigger_source_);
    trigger_level_ = new QDoubleSpinBox;
    trigger_level_->setRange(-1e6, 1e6);
    trigger_level_->setDecimals(4);
    trigger_level_->setValue(1.0);
    trigger_form->addRow(tr("Level"), trigger_level_);
    trigger_slope_ = new QComboBox;
    trigger_slope_->addItems({tr("Rising"), tr("Falling")});
    trigger_form->addRow(tr("Slope"), trigger_slope_);
    trigger_sweep_ = new QComboBox;
    trigger_sweep_->addItems({tr("Auto"), tr("Normal"), tr("Single")});
    trigger_form->addRow(tr("Sweep"), trigger_sweep_);
    layout->addLayout(trigger_form);
    connect(trigger_sweep_, &QComboBox::currentIndexChanged, this, [this] { single_done_ = false; });

    history_ = new QLabel;
    history_->setWordWrap(true);
    history_->setContentsMargins(6, 0, 6, 6);
    QPalette muted = history_->palette();
    muted.setColor(QPalette::WindowText, theme::muted_text);
    history_->setPalette(muted);
    layout->addWidget(history_);
    return panel;
}

void AnalyzerWindow::set_controller(RunController* controller)
{
    controller_ = controller;
    terminal_->set_controller(controller);
    reload();
}

void AnalyzerWindow::rebuild_channel_list()
{
    last_frame_.clear();
    // A channel of the same name keeps its settings from the run before.
    std::map<QString, ChannelView> before;
    for (const auto& view : channel_views()) {
        before[view.name] = view;
    }
    const QString trigger_name = trigger_source_->currentText();
    const QSignalBlocker blocker(channels_);
    channels_->clear();
    trigger_source_->clear();
    const auto& channels = controller_ ? controller_->channels() : std::vector<Channel>{};
    channel_count_ = channels.size();
    channel_names_.clear();
    for (const auto& ch : channels) {
        channel_names_.push_back({ch.name, ch.unit});
    }
    autoscale_pending_ = true;
    scales_.assign(channels.size(), 1.0);
    offsets_.assign(channels.size(), 0.0);
    visible_.assign(channels.size(), true);
    automatic_.assign(channels.size(), true);
    for (std::size_t i = 0; i < channels.size(); ++i) {
        if (const auto kept = before.find(channels[i].name); kept != before.end()) {
            visible_[i] = kept->second.visible;
            automatic_[i] = kept->second.automatic;
            scales_[i] = kept->second.per_division;
            offsets_[i] = kept->second.offset;
        }
    }
    for (std::size_t i = 0; i < channels.size(); ++i) {
        const auto& ch = channels[i];
        auto* item = new QTreeWidgetItem(channels_, {ch.name, QString()});
        item->setCheckState(0, visible_[i] ? Qt::Checked : Qt::Unchecked);
        QPixmap swatch(12, 12);
        swatch.fill(ch.color);
        item->setIcon(0, QIcon(swatch));
        if (!ch.valid) {
            item->setToolTip(0, tr("The probed item no longer exists."));
            item->setForeground(0, QColor(0xb4, 0x23, 0x18));
        }
        auto* scale = new QComboBox;
        scale->addItem(tr("Auto"), 0.0);
        for (double s : scale_steps) {
            scale->addItem(quantity(s, ch.unit) + tr("/div"), s);
        }
        scale->setCurrentIndex(0);
        scale->setToolTip(tr("Volts or amperes per division; Auto fits the signal and follows it when it leaves "
                             "the screen. Drag the channel's 0 V marker on the left of the scope to move it up "
                             "or down, double-click it to center 0 V"));
        connect(scale, &QComboBox::activated, this, [this, i, scale](int) {
            if (i < scales_.size()) {
                const double chosen = scale->currentData().toDouble();
                // Deferred: refresh may delete this box.
                QTimer::singleShot(0, this, [this, i, chosen] {
                    set_channel_scale(static_cast<int>(i), chosen > 0 ? std::optional<double>(chosen) : std::nullopt);
                });
            }
        });
        channels_->setItemWidget(item, 1, scale);
        trigger_source_->addItem(ch.name);
        show_scale(i);
    }
    if (const int index = trigger_source_->findText(trigger_name); index >= 0) {
        trigger_source_->setCurrentIndex(index);
    }
    if (channels_->topLevelItemCount() > 0) {
        channels_->setCurrentItem(channels_->topLevelItem(0));
    }
    scope_->set_selected_trace(channels_->topLevelItemCount() > 0 ? 0 : -1);
    channels_->resizeColumnToContents(0);
}

void AnalyzerWindow::reload()
{
    last_frame_.clear();
    terminal_->reload();
    rebuild_channel_list();
    record_mode_ = false;
    record_ = {};
    last_window_.reset();
    last_trigger_.reset();
    trigger_seen_at_ = 0.0;
    measurements_due_ = true;
    single_done_ = false;
    scope_->set_navigation_enabled(false);
    if (!controller_) {
        scope_->set_traces({});
        return;
    }
    const auto status = controller_->status();
    // At the run's own maximum step.
    const double full = static_cast<double>(sim::RunRequest{}.ring_capacity)
        * std::max(controller_->snapshot().settings().max_step, 1e-9);
    QString history = tr("Retained history: the last 200 000 samples of each channel (about %1 at the current "
                         "time step).")
                          .arg(format_seconds(full));
    if (full < sim::SampleRing::envelope_span) {
        history += QLatin1Char(' ')
            + tr("Older parts are drawn from the lowest and highest value of every %1, back to %2; measurements use "
                 "only the full samples.")
                  .arg(format_seconds(sim::SampleRing::envelope_bucket), format_seconds(sim::SampleRing::envelope_span));
    }
    history_->setText(history);
    if (controller_->transient_mode() && status.state == sim::RunState::Finished) {
        // Complete record with zoom and pan (AN-06).
        record_mode_ = true;
        scope_->set_navigation_enabled(true);
        record_ = controller_->transient_result();
        if (!record_.time.empty()) {
            scope_->set_window(0.0, record_.time.back());
        }
        autoscale_pending_ = false;
        refresh();
        autoscale();
    }
}

double AnalyzerWindow::pixel_time(double span) const
{
    return span / std::max(100.0, scope_->plot_rect().width());
}

std::vector<ScopeTrace> AnalyzerWindow::collect(double from, double to, double bucket) const
{
    std::vector<ScopeTrace> traces;
    if (!controller_) {
        return traces;
    }
    const auto& channels = controller_->channels();
    const sim::TransientResult& record = record_;
    for (std::size_t i = 0; i < channels.size(); ++i) {
        const auto& ch = channels[i];
        ScopeTrace t;
        t.name = ch.name;
        t.unit = ch.unit;
        t.color = ch.color;
        t.per_division = i < scales_.size() ? scales_[i] : 1.0;
        t.offset = i < offsets_.size() ? offsets_[i] : 0.0;
        t.visible = i < visible_.size() ? visible_[i] : true;
        if (record_mode_) {
            const auto v = record.vectors.find(ch.vector);
            const auto r = record.vectors.find(ch.reference);
            if (v != record.vectors.end()) {
                // Only the part in the window (plus one sample each side), then thinned.
                const auto first = std::lower_bound(record.time.begin(), record.time.end(), from);
                const auto last = std::upper_bound(record.time.begin(), record.time.end(), to);
                std::size_t k0 = static_cast<std::size_t>(std::distance(record.time.begin(), first));
                std::size_t k1 = static_cast<std::size_t>(std::distance(record.time.begin(), last));
                k0 = k0 > 0 ? k0 - 1 : 0;
                k1 = std::min(k1 + 1, std::min(record.time.size(), v->second.size()));
                std::vector<sim::Sample> part;
                part.reserve(k1 > k0 ? k1 - k0 : 0);
                for (std::size_t k = k0; k < k1; ++k) {
                    const double ref = r != record.vectors.end() && k < r->second.size() ? r->second[k] : 0.0;
                    part.push_back({record.time[k], v->second[k] - ref});
                }
                t.samples = bucket > 0 ? sim::thin(part, from, to, bucket) : std::move(part);
            }
        } else {
            t.samples = controller_->samples(ch, from, bucket);
            while (!t.samples.empty() && t.samples.back().time > to + 1e-12 && t.samples.size() > 1) {
                t.samples.pop_back();
            }
        }
        traces.push_back(std::move(t));
    }
    return traces;
}

QWidget* AnalyzerWindow::build_logic_page()
{
    auto* page = new QWidget;
    auto* row = new QHBoxLayout(page);
    row->setContentsMargins(4, 4, 4, 4);
    auto* side = new QVBoxLayout;
    lane_list_ = new QListWidget;
    lane_list_->setObjectName(QStringLiteral("logicLanes"));
    lane_list_->setToolTip(tr("Signals shown as lanes; microcontroller pins appear by themselves when they change"));
    lane_list_->setMaximumWidth(180);
    side->addWidget(lane_list_, 1);
    auto* threshold_row = new QHBoxLayout;
    threshold_row->addWidget(new QLabel(tr("Probe threshold")));
    threshold_ = new QDoubleSpinBox;
    threshold_->setObjectName(QStringLiteral("logicThreshold"));
    threshold_->setRange(-100, 100);
    threshold_->setDecimals(2);
    threshold_->setSingleStep(0.1);
    threshold_->setValue(1.65);
    threshold_->setSuffix(QStringLiteral(" V"));
    threshold_->setToolTip(tr("Voltage channels read 1 above this level"));
    threshold_row->addWidget(threshold_);
    side->addLayout(threshold_row);
    auto* export_vcd_button = new QPushButton(tr("Export VCD..."));
    export_vcd_button->setObjectName(QStringLiteral("logicExportVcd"));
    export_vcd_button->setToolTip(tr("Write the checked lanes, over the whole retained history, to a VCD file for PulseView or GTKWave"));
    connect(export_vcd_button, &QPushButton::clicked, this, &AnalyzerWindow::export_vcd_dialog);
    side->addWidget(export_vcd_button);
    // Protocol decoders (SN-286).
    auto* add_decoder_button = new QPushButton(tr("Add decoder..."));
    add_decoder_button->setObjectName(QStringLiteral("logicAddDecoder"));
    add_decoder_button->setToolTip(
        tr("Read I2C, SPI, UART or 1-Wire from the signals and show the bytes as a lane of their own"));
    connect(add_decoder_button, &QPushButton::clicked, this, &AnalyzerWindow::add_decoder_dialog);
    side->addWidget(add_decoder_button);
    remove_decoders_ = new QPushButton(tr("Remove decoders"));
    remove_decoders_->setObjectName(QStringLiteral("logicRemoveDecoders"));
    remove_decoders_->setEnabled(false);
    connect(remove_decoders_, &QPushButton::clicked, this, &AnalyzerWindow::clear_decoders);
    side->addWidget(remove_decoders_);
    row->addLayout(side);
    auto* main = new QVBoxLayout;
    logic_ = new LogicWidget;
    logic_->setObjectName(QStringLiteral("logicView"));
    main->addWidget(logic_, 1);
    transitions_ = new QLabel;
    transitions_->setObjectName(QStringLiteral("logicTransitions"));
    transitions_->setWordWrap(true);
    transitions_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    main->addWidget(transitions_);
    row->addLayout(main, 1);
    connect(lane_list_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        lane_choice_[item->text()] = item->checkState() == Qt::Checked;
        QTimer::singleShot(0, this, &AnalyzerWindow::refresh); // refresh may rebuild this list
    });
    // The logic lanes share the scope's cursors: dragging one here moves it there too.
    connect(logic_, &LogicWidget::cursor_moved, this, [this](int index, double time) {
        scope_->set_cursor(index, time);
        update_transitions();
    });
    // The wheel and dragging on the lanes zoom and pan the shared time window.
    connect(logic_, &LogicWidget::window_requested, this, &AnalyzerWindow::set_time_window);
    return page;
}

QString AnalyzerWindow::Decoder::title() const
{
    switch (protocol) {
    case Protocol::I2c:
        return QStringLiteral("I2C");
    case Protocol::Spi:
        return QStringLiteral("SPI");
    case Protocol::OneWire:
        return QStringLiteral("1-Wire");
    default:
        return QStringLiteral("UART");
    }
}

QJsonObject AnalyzerWindow::Decoder::to_json() const
{
    QJsonObject object;
    QJsonArray lanes;
    for (const auto& lane : signal_lanes) {
        lanes.append(lane);
    }
    object[QStringLiteral("signals")] = lanes;
    switch (protocol) {
    case Protocol::I2c:
        object[QStringLiteral("protocol")] = QStringLiteral("i2c");
        break;
    case Protocol::Spi:
        object[QStringLiteral("protocol")] = QStringLiteral("spi");
        object[QStringLiteral("mode")] = spi.mode;
        object[QStringLiteral("bits")] = spi.bits;
        object[QStringLiteral("order")] = spi.msb_first ? QStringLiteral("msb") : QStringLiteral("lsb");
        break;
    case Protocol::Uart:
        object[QStringLiteral("protocol")] = QStringLiteral("uart");
        object[QStringLiteral("baud")] = uart.baud;
        object[QStringLiteral("bits")] = uart.data_bits;
        object[QStringLiteral("parity")] = uart.parity == 'E'   ? QStringLiteral("even")
                                           : uart.parity == 'O' ? QStringLiteral("odd")
                                                                : QStringLiteral("none");
        object[QStringLiteral("inverted")] = uart.inverted;
        break;
    case Protocol::OneWire:
        object[QStringLiteral("protocol")] = QStringLiteral("onewire");
        break;
    }
    return object;
}

std::optional<AnalyzerWindow::Decoder> AnalyzerWindow::Decoder::from_json(const QJsonObject& object, QString* error)
{
    auto fail = [error](const QString& reason) -> std::optional<Decoder> {
        if (error) {
            *error = reason;
        }
        return std::nullopt;
    };
    Decoder decoder;
    const QString protocol = object.value(QStringLiteral("protocol")).toString().toLower();
    if (protocol == QStringLiteral("i2c")) {
        decoder.protocol = Protocol::I2c;
    } else if (protocol == QStringLiteral("spi")) {
        decoder.protocol = Protocol::Spi;
    } else if (protocol == QStringLiteral("uart")) {
        decoder.protocol = Protocol::Uart;
    } else if (protocol == QStringLiteral("onewire") || protocol == QStringLiteral("1-wire")) {
        decoder.protocol = Protocol::OneWire;
    } else {
        return fail(QStringLiteral("A decoder's \"protocol\" is i2c, spi, uart or onewire."));
    }
    const QJsonValue lanes = object.value(QStringLiteral("signals"));
    if (!lanes.isArray()) {
        return fail(QStringLiteral("A decoder's \"signals\" is a list of lane names."));
    }
    for (const auto& lane : lanes.toArray()) {
        decoder.signal_lanes << lane.toString();
    }
    // I2C: SCL and SDA. SPI: clock and MOSI, then MISO and the select line if any. UART: the line. 1-Wire: DQ.
    const int least = decoder.protocol == Protocol::Uart || decoder.protocol == Protocol::OneWire ? 1 : 2;
    const int most = decoder.protocol == Protocol::Spi ? 4 : least;
    if (decoder.signal_lanes.size() < least || decoder.signal_lanes.size() > most
        || std::any_of(decoder.signal_lanes.begin(), decoder.signal_lanes.begin() + least,
            [](const QString& lane) { return lane.isEmpty(); })) {
        return fail(QStringLiteral("An i2c decoder takes two signals (SCL, SDA), spi two to four (clock, MOSI, MISO, "
                                   "select), uart and onewire one."));
    }
    const int bits = object.value(QStringLiteral("bits")).toInt(8);
    if (decoder.protocol == Protocol::Spi) {
        decoder.spi.mode = object.value(QStringLiteral("mode")).toInt(0);
        decoder.spi.bits = bits;
        decoder.spi.msb_first = object.value(QStringLiteral("order")).toString(QStringLiteral("msb")).toLower()
            != QStringLiteral("lsb");
        if (decoder.spi.mode < 0 || decoder.spi.mode > 3 || bits < 1 || bits > 32) {
            return fail(QStringLiteral("An spi decoder's \"mode\" is 0 to 3 and its \"bits\" 1 to 32."));
        }
    } else if (decoder.protocol == Protocol::Uart) {
        decoder.uart.baud = std::max(0.0, object.value(QStringLiteral("baud")).toDouble(0.0));
        decoder.uart.data_bits = bits;
        const QString parity = object.value(QStringLiteral("parity")).toString(QStringLiteral("none")).toLower();
        decoder.uart.parity = parity == QStringLiteral("even") ? 'E' : parity == QStringLiteral("odd") ? 'O' : 'N';
        decoder.uart.inverted = object.value(QStringLiteral("inverted")).toBool(false);
        if (bits < 5 || bits > 9 || (decoder.uart.parity == 'N' && parity != QStringLiteral("none"))) {
            return fail(QStringLiteral("A uart decoder's \"bits\" is 5 to 9 and its \"parity\" none, even or odd."));
        }
    }
    return decoder;
}

void AnalyzerWindow::set_decoders(std::vector<Decoder> decoders)
{
    decoders_ = std::move(decoders);
    decoded_.assign(decoders_.size(), {});
    remove_decoders_->setEnabled(!decoders_.empty());
    if (controller_ && isVisible()) {
        refresh_logic();
    }
}

void AnalyzerWindow::add_decoder(const Decoder& decoder)
{
    decoders_.push_back(decoder);
    decoded_.emplace_back();
    remove_decoders_->setEnabled(true);
    if (controller_ && isVisible()) {
        refresh_logic();
    }
}

void AnalyzerWindow::clear_decoders()
{
    decoders_.clear();
    decoded_.clear();
    remove_decoders_->setEnabled(false);
    if (controller_ && isVisible()) {
        refresh_logic();
    }
}

std::vector<sim::DecodedItem> AnalyzerWindow::decoded(int index) const
{
    return index >= 0 && static_cast<std::size_t>(index) < decoded_.size() ? decoded_[static_cast<std::size_t>(index)]
                                                                         : std::vector<sim::DecodedItem>{};
}

void AnalyzerWindow::add_decoder_dialog()
{
    QDialog dialog(this);
    dialog.setObjectName(QStringLiteral("decoderDialog"));
    dialog.setWindowTitle(tr("Add a protocol decoder"));
    auto* form = new QFormLayout(&dialog);
    auto* protocol = new QComboBox;
    protocol->setObjectName(QStringLiteral("decoderProtocol"));
    protocol->addItems({QStringLiteral("I2C"), QStringLiteral("SPI"), QStringLiteral("UART"), QStringLiteral("1-Wire")});
    form->addRow(tr("Protocol"), protocol);
    // Four signal rows; each protocol names and uses its own.
    const QStringList lanes = available_lanes();
    std::array<QLabel*, 4> labels{};
    std::array<QComboBox*, 4> signal_boxes{};
    for (std::size_t i = 0; i < 4; ++i) {
        labels[i] = new QLabel;
        signal_boxes[i] = new QComboBox;
        signal_boxes[i]->setObjectName(QStringLiteral("decoderSignal%1").arg(i));
        form->addRow(labels[i], signal_boxes[i]);
    }
    auto* mode = new QComboBox;
    mode->addItem(tr("Mode 0 (clock idles low, read on the rising edge)"), 0);
    mode->addItem(tr("Mode 1 (clock idles low, read on the falling edge)"), 1);
    mode->addItem(tr("Mode 2 (clock idles high, read on the falling edge)"), 2);
    mode->addItem(tr("Mode 3 (clock idles high, read on the rising edge)"), 3);
    auto* mode_label = new QLabel(tr("Clock"));
    form->addRow(mode_label, mode);
    auto* bits = new QComboBox;
    auto* bits_label = new QLabel(tr("Bits"));
    form->addRow(bits_label, bits);
    auto* order = new QComboBox;
    order->addItem(tr("Most significant bit first"), true);
    order->addItem(tr("Least significant bit first"), false);
    auto* order_label = new QLabel(tr("Order"));
    form->addRow(order_label, order);
    auto* baud = new QComboBox;
    baud->setObjectName(QStringLiteral("decoderBaud"));
    baud->setEditable(true);
    baud->addItem(tr("Automatic (from the shortest pulse)"), 0.0);
    for (const int rate : {1200, 2400, 4800, 9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600}) {
        baud->addItem(QString::number(rate), static_cast<double>(rate));
    }
    auto* baud_label = new QLabel(tr("Baud rate"));
    form->addRow(baud_label, baud);
    auto* parity = new QComboBox;
    parity->addItem(tr("No parity"), QChar('N'));
    parity->addItem(tr("Even parity"), QChar('E'));
    parity->addItem(tr("Odd parity"), QChar('O'));
    auto* parity_label = new QLabel(tr("Parity"));
    form->addRow(parity_label, parity);
    auto* inverted = new QComboBox;
    inverted->addItem(tr("Idle high (a microcontroller pin)"), false);
    inverted->addItem(tr("Idle low (inverted)"), true);
    auto* inverted_label = new QLabel(tr("Line"));
    form->addRow(inverted_label, inverted);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

    auto arrange = [&] {
        const int p = protocol->currentIndex();
        const std::array<QStringList, 4> names{QStringList{tr("SCL (clock)"), tr("SDA (data)")},
            QStringList{tr("SCK (clock)"), tr("MOSI"), tr("MISO"), tr("CS (select, active low)")},
            QStringList{tr("Line (TX or RX)")}, QStringList{tr("DQ (data)")}};
        const auto& mine = names[static_cast<std::size_t>(p)];
        for (int i = 0; i < 4; ++i) {
            const auto at = static_cast<std::size_t>(i);
            const bool used = i < mine.size();
            labels[at]->setVisible(used);
            signal_boxes[at]->setVisible(used);
            if (!used) {
                continue;
            }
            labels[at]->setText(mine[i]);
            const QString keep = signal_boxes[at]->currentText();
            signal_boxes[at]->clear();
            if (p == 1 && i >= 2) {
                signal_boxes[at]->addItem(tr("(none)"), QString()); // MISO and the select line are optional
            }
            for (const auto& lane : lanes) {
                signal_boxes[at]->addItem(lane, lane);
            }
            // The choice made the last time, else the lane kept, else one lane a row.
            const QString last = last_decoder_lanes_.value(QStringLiteral("%1/%2").arg(p).arg(i));
            int index = signal_boxes[at]->findData(last.isEmpty() ? keep : last);
            if (index < 0) {
                index = p == 1 && i >= 2 ? 0 : std::min(i, static_cast<int>(signal_boxes[at]->count()) - 1);
            }
            signal_boxes[at]->setCurrentIndex(std::max(index, 0));
        }
        for (QWidget* w : {static_cast<QWidget*>(mode), static_cast<QWidget*>(mode_label), static_cast<QWidget*>(order),
                 static_cast<QWidget*>(order_label)}) {
            w->setVisible(p == 1);
        }
        for (QWidget* w : {static_cast<QWidget*>(baud), static_cast<QWidget*>(baud_label), static_cast<QWidget*>(parity),
                 static_cast<QWidget*>(parity_label), static_cast<QWidget*>(inverted), static_cast<QWidget*>(inverted_label)}) {
            w->setVisible(p == 2);
        }
        bits->setVisible(p == 1 || p == 2);
        bits_label->setVisible(p == 1 || p == 2);
        bits->clear();
        for (const int n : p == 1 ? std::vector<int>{8, 16, 24, 32} : std::vector<int>{8, 7, 9, 6, 5}) {
            bits->addItem(QString::number(n), n);
        }
        dialog.adjustSize();
    };
    connect(protocol, &QComboBox::currentIndexChanged, &dialog, arrange);
    protocol->setCurrentIndex(last_decoder_protocol_);
    arrange();
    if (lanes.isEmpty()) {
        QMessageBox::information(this, tr("Add a protocol decoder"),
            tr("There are no signals yet. Run a circuit with a microcontroller or voltage probes first."));
        return;
    }
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    Decoder decoder;
    const int p = protocol->currentIndex();
    decoder.protocol = p == 0 ? Decoder::Protocol::I2c
                     : p == 1 ? Decoder::Protocol::Spi
                     : p == 2 ? Decoder::Protocol::Uart
                              : Decoder::Protocol::OneWire;
    const int count = p == 0 ? 2 : p == 1 ? 4 : 1;
    for (int i = 0; i < count; ++i) {
        const QString lane = signal_boxes[static_cast<std::size_t>(i)]->currentData().toString();
        decoder.signal_lanes << lane;
        last_decoder_lanes_[QStringLiteral("%1/%2").arg(p).arg(i)] = lane;
    }
    last_decoder_protocol_ = p;
    decoder.spi.mode = mode->currentData().toInt();
    decoder.spi.bits = bits->currentData().toInt();
    decoder.spi.msb_first = order->currentData().toBool();
    decoder.uart.data_bits = bits->currentData().toInt();
    bool number = false;
    const double typed = baud->currentText().toDouble(&number);
    decoder.uart.baud = number && typed > 0 ? typed : 0.0;
    decoder.uart.parity = static_cast<char>(parity->currentData().toChar().unicode());
    decoder.uart.inverted = inverted->currentData().toBool();
    add_decoder(decoder);
}

void AnalyzerWindow::refresh()
{
    if (!controller_ || !isVisible()) {
        return;
    }
    QElapsedTimer spent;
    spent.start();
    terminal_->refresh();
    refresh_scope(); // also moves the time window the logic lanes share
    if (tabs_->currentIndex() == 1) {
        refresh_logic(); // only while the Logic tab is shown
    }
    // A long window costs more per refresh: refresh less often instead of
    // keeping the computer busy (at least 30 % of the time stays idle).
    const int interval = std::clamp(static_cast<int>(spent.elapsed()) * 3, 33, 300);
    if (interval != timer_.interval()) {
        timer_.setInterval(interval);
    }
}

void AnalyzerWindow::refresh_logic()
{
    const auto lanes = controller_->logic_lanes();
    if (lanes.size() != logic_lanes_.size()
        || !std::equal(lanes.begin(), lanes.end(), logic_lanes_.begin(),
            [](const auto& a, const auto& b) { return a.title == b.title; })) {
        logic_lanes_ = lanes;
        const QSignalBlocker blocker(lane_list_);
        lane_list_->clear();
        for (const auto& lane : logic_lanes_) {
            auto* item = new QListWidgetItem(lane.title, lane_list_);
            item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
            const auto choice = lane_choice_.find(lane.title);
            item->setCheckState(choice != lane_choice_.end() && choice->second ? Qt::Checked : Qt::Unchecked);
        }
    }
    const double from = scope_->window_start();
    std::vector<LogicLaneView> views;
    for (int i = 0; i < static_cast<int>(logic_lanes_.size()); ++i) {
        const auto& lane = logic_lanes_[static_cast<std::size_t>(i)];
        auto* item = lane_list_->item(i);
        const bool chosen = lane_choice_.count(lane.title) > 0;
        if (!item || (item->checkState() != Qt::Checked && chosen)) {
            continue;
        }
        auto lane_data = controller_->lane_data(lane, from, threshold_->value());
        if (item->checkState() != Qt::Checked) {
            // Not chosen by the user yet: board pins appear once they change.
            if (lanes_fixed_ || lane.channel >= 0 || (lane_data.changes.empty() && !auto_shown_.count(lane.title))) {
                continue;
            }
            auto_shown_.insert(lane.title);
            const QSignalBlocker blocker(lane_list_);
            item->setCheckState(Qt::Checked);
        }
        views.push_back({lane.title, lane.color, lane_data.initial, std::move(lane_data.changes), false, {}});
    }
    // Decoders: each reads its signals from one window before the one on
    // display, so that a frame begun before it is still read whole.
    const double to = scope_->window_end();
    const double decode_from = std::max(0.0, from - (to - from));
    auto signal_of = [&](const QString& title) {
        sim::LogicSignal signal;
        const auto lane = std::find_if(logic_lanes_.begin(), logic_lanes_.end(),
            [&title](const auto& l) { return l.title == title; });
        if (!title.isEmpty() && lane != logic_lanes_.end()) {
            auto data = controller_->lane_data(*lane, decode_from, threshold_->value());
            signal.initial = data.initial;
            signal.changes = std::move(data.changes);
            signal.start = decode_from;
        }
        return signal;
    };
    for (std::size_t d = 0; d < decoders_.size(); ++d) {
        const auto& decoder = decoders_[d];
        auto lane_title = [&decoder](int i) { return i < decoder.signal_lanes.size() ? decoder.signal_lanes[i] : QString(); };
        std::vector<sim::DecodedItem> items;
        switch (decoder.protocol) {
        case Decoder::Protocol::I2c:
            items = sim::decode_i2c(signal_of(lane_title(0)), signal_of(lane_title(1)));
            break;
        case Decoder::Protocol::Spi: {
            auto options = decoder.spi;
            options.has_miso = !lane_title(2).isEmpty();
            options.use_select = !lane_title(3).isEmpty();
            items = sim::decode_spi(signal_of(lane_title(0)), signal_of(lane_title(1)), signal_of(lane_title(2)),
                signal_of(lane_title(3)), options);
            break;
        }
        case Decoder::Protocol::Uart:
            items = sim::decode_uart(signal_of(lane_title(0)), decoder.uart);
            break;
        case Decoder::Protocol::OneWire:
            items = sim::decode_onewire(signal_of(lane_title(0)));
            break;
        }
        std::erase_if(items, [from, to](const sim::DecodedItem& item) { return item.end < from || item.start > to; });
        // A decoder kept from another project, none of whose signals this run has, shows no lane.
        const bool known = std::any_of(decoder.signal_lanes.begin(), decoder.signal_lanes.end(), [this](const QString& title) {
            return std::any_of(logic_lanes_.begin(), logic_lanes_.end(), [&title](const auto& l) { return l.title == title; });
        });
        if (!known) {
            decoded_[d].clear();
            continue;
        }
        LogicLaneView view;
        view.title = decoder.title();
        view.color = QColor(86, 156, 214);
        view.decoded = true;
        for (const auto& item : items) {
            const bool mark = item.kind == sim::DecodedItem::Kind::Start || item.kind == sim::DecodedItem::Kind::Stop;
            const bool error = item.kind == sim::DecodedItem::Kind::Error || !item.acknowledged;
            view.items.push_back({item.start, item.end, QString::fromStdString(item.text), mark, error});
        }
        decoded_[d] = std::move(items);
        views.push_back(std::move(view));
    }
    logic_->set_lanes(std::move(views));
    logic_->set_window(scope_->window_start(), scope_->window_end());
    logic_->set_cursors(scope_->cursors_enabled(), scope_->cursor(0), scope_->cursor(1));
    update_transitions();
}

void AnalyzerWindow::update_transitions()
{
    // The logic lanes show only the cursors: positions, their distance (a
    // period) and its inverse (a frequency).
    if (!scope_->cursors_enabled()) {
        transitions_->setText(tr("Turn on Cursors in the toolbar and drag A and B to measure times."));
        return;
    }
    const double ta = scope_->cursor(0);
    const double tb = scope_->cursor(1);
    const double dt = std::abs(tb - ta);
    QString text = tr("A %1   B %2   Δt (period) %3").arg(format_seconds(ta), format_seconds(tb), format_seconds(dt));
    if (dt > 0) {
        text += tr("   1/Δt (frequency) %1").arg(quantity(1.0 / dt, QStringLiteral("Hz")));
    }
    transitions_->setText(text);
}

void AnalyzerWindow::refresh_scope()
{
    if (controller_->channels().size() != channel_count_) {
        rebuild_channel_list();
    }

    const bool still = frozen();
    scope_->set_navigation_enabled(record_mode_ || still);
    logic_->set_navigation_enabled(record_mode_ || still);
    if (record_mode_ || still) {
        // The data in the window does not change (a record) or need not follow
        // (a paused run, a stopped display): redraw only when the window moved.
        if (still && !display_run_->isChecked()) {
            scope_->set_trigger_state(tr("Paused: the wheel zooms the time axis, dragging pans it"));
        }
        const std::pair<double, double> window{scope_->window_start(), scope_->window_end()};
        if (last_window_ != window || scope_->traces().empty()) {
            last_window_ = window;
            // Two buckets per pixel column: the plot keeps each column's lowest and highest value.
            scope_->set_traces(collect(window.first, window.second, pixel_time(window.second - window.first) / 2));
            measurements_due_ = true;
        } else {
            // Scales, offsets and visibility may have changed: keep the samples,
            // and paint again only when one of them did (SN-284).
            const auto& shown = scope_->traces();
            bool changed = false;
            for (std::size_t i = 0; i < shown.size(); ++i) {
                changed = changed || (i < scales_.size() && shown[i].per_division != scales_[i])
                    || (i < offsets_.size() && shown[i].offset != offsets_[i])
                    || (i < visible_.size() && shown[i].visible != visible_[i]);
            }
            if (changed) {
                auto traces = shown;
                for (std::size_t i = 0; i < traces.size(); ++i) {
                    traces[i].per_division = i < scales_.size() ? scales_[i] : traces[i].per_division;
                    traces[i].offset = i < offsets_.size() ? offsets_[i] : traces[i].offset;
                    traces[i].visible = i < visible_.size() ? visible_[i] : traces[i].visible;
                }
                scope_->set_traces(std::move(traces));
            }
        }
        last_frame_.clear();
        update_measurements();
        return;
    }
    last_window_.reset(); // a display that freezes collects its window again
    const auto status = controller_->status();
    const double now = status.sim_time;
    const double div = timebase_->currentData().toDouble();
    // A run that ended stands still: the same time and the same settings give
    // the same picture, which is not collected and painted again (SN-284).
    {
        std::vector<double> frame{now, div, static_cast<double>(mode_->currentIndex()),
            static_cast<double>(trigger_source_->currentIndex()), trigger_level_->value(),
            static_cast<double>(trigger_slope_->currentIndex()), static_cast<double>(trigger_sweep_->currentIndex()),
            single_done_ ? 1.0 : 0.0, static_cast<double>(scope_->plot_rect().width()),
            static_cast<double>(scope_->plot_rect().height()), static_cast<double>(channel_count_)};
        frame.insert(frame.end(), scales_.begin(), scales_.end());
        frame.insert(frame.end(), offsets_.begin(), offsets_.end());
        frame.insert(frame.end(), visible_.begin(), visible_.end());
        frame.insert(frame.end(), automatic_.begin(), automatic_.end());
        if (status.state != sim::RunState::Running && !autoscale_pending_ && frame == last_frame_) {
            update_measurements();
            return;
        }
        last_frame_ = std::move(frame);
    }
    const double span = div * ScopeWidget::horizontal_divisions;
    // Roll mode needs one window; the trigger search looks further back.
    const bool triggered = mode_->currentIndex() == 1;
    const double pixel = pixel_time(span);
    auto traces = collect(now - (triggered ? 2.5 : 1.05) * span, now, pixel / 2);
    // Whole pixels: a window that scrolls by fractions of a pixel regroups the
    // samples of every column in each frame, and edges tremble.
    double start = std::max(0.0, std::floor((now - span) / pixel) * pixel);
    bool show = true;
    if (mode_->currentIndex() == 1 && !traces.empty()) {
        // Triggered: newest crossing that still has the full post-trigger part.
        const int source = std::clamp(trigger_source_->currentIndex(), 0, static_cast<int>(traces.size()) - 1);
        const auto found = sim::find_trigger(traces[static_cast<std::size_t>(source)].samples, trigger_level_->value(),
            trigger_slope_->currentIndex() == 0, now - 2.4 * span, now - 0.9 * span);
        const int sweep = trigger_sweep_->currentIndex();
        // Auto sweep: while new crossings arrive the display shows each triggered
        // frame; after a whole window without a new one it runs free (rolls), as an
        // oscilloscope does after its auto timeout, instead of standing still.
        if (found && found != last_trigger_) {
            last_trigger_ = found;
            trigger_seen_at_ = now;
        }
        const bool stale = found && sweep == 0 && now - trigger_seen_at_ > span;
        if (found && !stale) {
            start = *found - div;
            scope_->set_trigger_point(*found);
            scope_->set_trigger_state(
                tr("Triggered at %1s").arg(QString::fromStdString(model::format_engineering(*found, 6))));
            if (sweep == 2) {
                if (single_done_) {
                    show = false;
                } else {
                    single_done_ = true;
                    display_run_->setChecked(true); // freeze after one acquisition
                }
            }
        } else if (sweep != 0) {
            show = false; // normal/single: keep the last triggered frame
            scope_->set_trigger_state(sweep == 2 && single_done_ ? tr("Single: stopped") : tr("Waiting for trigger"));
        } else {
            scope_->set_trigger_point(std::nullopt);
            scope_->set_trigger_state(tr("Auto: no trigger, running free"));
        }
        const double units_per_pixel = scales_.empty()
            ? 1.0
            : scales_[static_cast<std::size_t>(source)] * ScopeWidget::vertical_divisions / scope_->plot_rect().height();
        const double offset = offsets_.empty() ? 0.0 : offsets_[static_cast<std::size_t>(source)];
        scope_->set_trigger_marker(scope_->plot_rect().center().y() - (trigger_level_->value() - offset) / units_per_pixel,
            controller_->channels()[static_cast<std::size_t>(source)].color);
    } else {
        scope_->set_trigger_marker(std::nullopt, {});
        scope_->set_trigger_point(std::nullopt);
        scope_->set_trigger_state({});
    }
    if (show) {
        scope_->set_window(start, start + span);
        const bool has_data = std::any_of(traces.begin(), traces.end(), [](const ScopeTrace& t) { return t.samples.size() > 10; });
        scope_->set_traces(std::move(traces));
        if (autoscale_pending_ && has_data && now > span * 0.5) {
            autoscale_pending_ = false;
            fit_scales();
            return;
        }
        // Not from inside fit_scales(), whose refresh comes back here: a fit
        // that leaves a signal off screen would call itself without end.
        if (!autoscale_pending_ && !fitting_ && automatic_off_screen()) {
            fit_scales(); // a signal grew beyond the screen: its automatic scale follows
            return;
        }
    }
    update_measurements();
}

void AnalyzerWindow::autoscale()
{
    std::fill(automatic_.begin(), automatic_.end(), true);
    for (std::size_t i = 0; i < automatic_.size(); ++i) {
        show_scale(i);
    }
    fit_scales();
}

bool AnalyzerWindow::frozen() const
{
    return !record_mode_ && controller_
        && (display_run_->isChecked() || controller_->state() == sim::RunState::Paused);
}

bool AnalyzerWindow::automatic_off_screen() const
{
    // The thinned traces keep each column's lowest and highest value.
    const double half = ScopeWidget::vertical_divisions / 2.0;
    const auto& traces = scope_->traces();
    for (std::size_t i = 0; i < traces.size() && i < automatic_.size(); ++i) {
        if (!automatic_[i] || !visible_[i]) {
            continue;
        }
        const double top = offsets_[i] + half * scales_[i];
        const double bottom = offsets_[i] - half * scales_[i];
        const double margin = 0.05 * scales_[i];
        for (const auto& sample : traces[i].samples) {
            if (sample.time >= scope_->window_start() && sample.time <= scope_->window_end()
                && (sample.value > top + margin || sample.value < bottom - margin)) {
                return true;
            }
        }
    }
    return false;
}

void AnalyzerWindow::fit_scales()
{
    // Channels of one unit put 0 V at the same height (SN-233), so that a
    // signal and its filtered copy read against one reference: one division
    // above the bottom when all are positive, below the top when all are
    // negative, the center otherwise. Each channel keeps its own scale, except
    // one without range (a logic output still at 0 V): it takes its unit's
    // range, or 1 V (1 mA) per division when no channel of the unit has one.
    const auto traces = collect(scope_->window_start(), scope_->window_end());
    const auto channels = controller_ ? controller_->channels() : std::vector<Channel>{};
    std::vector<std::optional<sim::Measurements>> measured(traces.size());
    std::map<QString, std::pair<double, double>> ranges; // unit -> lowest, highest
    const auto unit_of = [&channels](std::size_t i) { return i < channels.size() ? channels[i].unit : QString(); };
    for (std::size_t i = 0; i < traces.size() && i < scales_.size(); ++i) {
        measured[i] = sim::measure(traces[i].samples, scope_->window_start(), scope_->window_end());
        if (measured[i]) {
            auto [it, added] = ranges.try_emplace(unit_of(i), measured[i]->min, measured[i]->max);
            it->second = {std::min(it->second.first, measured[i]->min), std::max(it->second.second, measured[i]->max)};
        }
    }
    const double half = ScopeWidget::vertical_divisions / 2.0;
    for (std::size_t i = 0; i < traces.size() && i < scales_.size(); ++i) {
        const auto& m = measured[i];
        if (!m || !automatic_[i]) {
            continue;
        }
        const QString unit = unit_of(i);
        const bool amperes = unit == QStringLiteral("A");
        const auto [lowest, highest] = ranges[unit];
        const double widest = std::max(std::abs(lowest), std::abs(highest));
        const double tolerance = 0.02 * widest;
        const double nothing = amperes ? 1e-9 : 1e-6;
        double low = m->min;
        double high = m->max;
        if (std::max(std::abs(low), std::abs(high)) <= std::max(nothing, 1e-3 * widest)) {
            low = lowest; // no range of its own: its unit's
            high = highest;
        }
        double zero = 0.0; // divisions of 0 V below the center
        double extent = std::max(std::abs(high), std::abs(low));
        if (lowest >= -tolerance) {
            zero = half - 1.0;
            extent = high;
        } else if (highest <= tolerance) {
            zero = -(half - 1.0);
            extent = -low;
        }
        scales_[i] = widest <= nothing ? (amperes ? 1e-3 : 1.0)
                                       : nice_division(std::max(extent, nothing) / (half + std::abs(zero) - 0.5));
        // 0 V one division from the edge: a small signal of the other sign (within
        // the unit's tolerance, but large for this channel) must fit in that division.
        if (widest > nothing && zero > 0.0 && low < 0.0) {
            scales_[i] = std::max(scales_[i], nice_division(-low / 0.9));
        } else if (widest > nothing && zero < 0.0 && high > 0.0) {
            scales_[i] = std::max(scales_[i], nice_division(high / 0.9));
        }
        offsets_[i] = zero * scales_[i];
    }
    fitting_ = true;
    refresh();
    fitting_ = false;
}

void AnalyzerWindow::show_scale(std::size_t index)
{
    auto* item = channels_->topLevelItem(static_cast<int>(index));
    auto* box = item ? qobject_cast<QComboBox*>(channels_->itemWidget(item, 1)) : nullptr;
    if (!box || index >= scales_.size()) {
        return;
    }
    const QSignalBlocker blocker(box);
    if (automatic_[index]) {
        box->setCurrentIndex(0);
        return;
    }
    int found = box->findData(scales_[index]);
    if (found < 0) {
        // A scale that is not a step of the list (set by a command): an extra item.
        const auto& channels = controller_->channels();
        const QString unit = index < channels.size() ? channels[index].unit : QString();
        box->addItem(quantity(scales_[index], unit) + tr("/div"), scales_[index]);
        found = box->count() - 1;
    }
    box->setCurrentIndex(found);
}

int AnalyzerWindow::channel_index(const QString& name) const
{
    if (!controller_) {
        return -1;
    }
    const auto& channels = controller_->channels();
    for (std::size_t i = 0; i < channels.size(); ++i) {
        if (channels[i].name.compare(name, Qt::CaseInsensitive) == 0) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void AnalyzerWindow::set_tab(int index)
{
    tabs_->setCurrentIndex(std::clamp(index, 0, tabs_->count() - 1));
    refresh();
}

void AnalyzerWindow::set_timebase(double seconds_per_division)
{
    const auto distance = [&](int k) {
        return std::abs(std::log(timebase_->itemData(k).toDouble() / seconds_per_division));
    };
    int best = 0;
    for (int i = 1; i < timebase_->count(); ++i) {
        if (distance(i) < distance(best)) {
            best = i;
        }
    }
    timebase_->setCurrentIndex(best);
}

double AnalyzerWindow::timebase_value() const
{
    return timebase_->currentData().toDouble();
}

void AnalyzerWindow::set_triggered(bool triggered)
{
    mode_->setCurrentIndex(triggered ? 1 : 0);
}

bool AnalyzerWindow::triggered() const
{
    return mode_->currentIndex() == 1;
}

void AnalyzerWindow::set_trigger(int source, std::optional<double> level, std::optional<bool> rising, int sweep)
{
    if (source >= 0 && source < trigger_source_->count()) {
        trigger_source_->setCurrentIndex(source);
    }
    if (level) {
        trigger_level_->setValue(*level);
    }
    if (rising) {
        trigger_slope_->setCurrentIndex(*rising ? 0 : 1);
    }
    if (sweep >= 0 && sweep <= 2) {
        trigger_sweep_->setCurrentIndex(sweep);
    }
}

AnalyzerWindow::TriggerView AnalyzerWindow::trigger() const
{
    return {trigger_source_->currentIndex(), trigger_level_->value(), trigger_slope_->currentIndex() == 0,
        trigger_sweep_->currentIndex()};
}

void AnalyzerWindow::set_cursor_positions(bool enabled, std::optional<double> a, std::optional<double> b)
{
    cursors_->setChecked(enabled); // first: turning on brings cursors into the window
    if (a) {
        scope_->set_cursor(0, *a);
    }
    if (b) {
        scope_->set_cursor(1, *b);
    }
}

void AnalyzerWindow::select_channel(int index)
{
    if (auto* item = channels_->topLevelItem(index)) {
        channels_->setCurrentItem(item);
    }
}

int AnalyzerWindow::selected_channel() const
{
    return channels_->indexOfTopLevelItem(channels_->currentItem());
}

void AnalyzerWindow::set_channel_visible(int index, bool visible)
{
    if (auto* item = channels_->topLevelItem(index)) {
        item->setCheckState(0, visible ? Qt::Checked : Qt::Unchecked); // itemChanged updates visible_
    }
}

void AnalyzerWindow::set_channel_scale(int index, std::optional<double> per_division)
{
    if (index < 0 || static_cast<std::size_t>(index) >= scales_.size()) {
        return;
    }
    const auto i = static_cast<std::size_t>(index);
    automatic_[i] = !per_division;
    if (per_division) {
        scales_[i] = *per_division;
    }
    show_scale(i);
    per_division ? refresh() : fit_scales();
}

void AnalyzerWindow::set_channel_offset(int index, double offset)
{
    if (index < 0 || static_cast<std::size_t>(index) >= offsets_.size()) {
        return;
    }
    offsets_[static_cast<std::size_t>(index)] = offset;
    automatic_[static_cast<std::size_t>(index)] = false;
    show_scale(static_cast<std::size_t>(index));
    refresh();
}

std::vector<AnalyzerWindow::ChannelView> AnalyzerWindow::channel_views() const
{
    std::vector<ChannelView> views;
    for (std::size_t i = 0; i < channel_names_.size() && i < scales_.size(); ++i) {
        views.push_back({channel_names_[i].first, channel_names_[i].second, visible_[i], automatic_[i], scales_[i],
            offsets_[i]});
    }
    return views;
}

void AnalyzerWindow::set_lanes(const QStringList& titles)
{
    // Every lane known so far is unchosen, so that board pins no longer appear by themselves.
    for (auto& entry : lane_choice_) {
        entry.second = false;
    }
    for (const auto& lane : available_lanes()) {
        lane_choice_[lane] = false;
    }
    for (const auto& title : titles) {
        lane_choice_[title] = true;
    }
    lanes_fixed_ = true;
    logic_lanes_.clear(); // the list is built again from the choices
    if (controller_) {
        refresh_logic();
    }
}

void AnalyzerWindow::set_automatic_lanes()
{
    lane_choice_.clear();
    auto_shown_.clear();
    lanes_fixed_ = false;
    logic_lanes_.clear();
    if (controller_) {
        refresh_logic();
    }
}

QStringList AnalyzerWindow::shown_lanes() const
{
    QStringList shown;
    for (const auto& lane : logic_->lanes()) {
        shown << lane.title;
    }
    return shown;
}

QStringList AnalyzerWindow::available_lanes() const
{
    QStringList titles;
    if (controller_) {
        for (const auto& lane : controller_->logic_lanes()) {
            titles << lane.title;
        }
    }
    return titles;
}

void AnalyzerWindow::set_threshold(double volts)
{
    threshold_->setValue(volts);
}

double AnalyzerWindow::threshold() const
{
    return threshold_->value();
}

void AnalyzerWindow::set_controls_visible(bool visible)
{
    controls_->setVisible(visible);
}

bool AnalyzerWindow::controls_visible() const
{
    return !controls_->isHidden();
}

void AnalyzerWindow::set_display_stopped(bool stopped)
{
    display_run_->setChecked(stopped);
}

bool AnalyzerWindow::display_stopped() const
{
    return display_run_->isChecked();
}

bool AnalyzerWindow::navigable() const
{
    return record_mode_ || frozen();
}

void AnalyzerWindow::set_time_window(double start, double end)
{
    scope_->set_window(start, end);
    measurements_due_ = true;
    refresh();
}

void AnalyzerWindow::update_measurements()
{
    if (!controller_ || scope_->traces().empty()) {
        measurements_->setText(controller_ && !controller_->channels().empty()
                ? tr("Waiting for data.")
                : tr("Add a probe on the schematic and run the simulation."));
        return;
    }
    // Full data of the selected channel (the plot's are thinned), a few times a second.
    if (!measurements_due_ && measured_.isValid() && measured_.elapsed() < 250) {
        return;
    }
    measurements_due_ = false;
    measured_.restart();
    const int index = std::max(0, channels_->indexOfTopLevelItem(channels_->currentItem()));
    const auto& shown = scope_->traces();
    const std::size_t selected = std::min(static_cast<std::size_t>(index), shown.size() - 1);
    ScopeTrace t = shown[selected];
    if (record_mode_) {
        t.samples = collect(scope_->window_start(), scope_->window_end())[selected].samples;
    } else if (selected < controller_->channels().size()) {
        t.samples = controller_->samples(controller_->channels()[selected], scope_->window_start());
    }
    QStringList parts;
    if (const auto m = sim::measure(t.samples, scope_->window_start(), scope_->window_end())) {
        parts << QStringLiteral("<b>%1</b>").arg(t.name.toHtmlEscaped())
              << tr("min %1").arg(quantity(m->min, t.unit)) << tr("max %1").arg(quantity(m->max, t.unit))
              << tr("mean %1").arg(quantity(m->mean, t.unit)) << tr("RMS %1").arg(quantity(m->rms, t.unit))
              << tr("p-p %1").arg(quantity(m->peak_to_peak, t.unit));
        if (m->frequency) {
            parts << tr("f %1").arg(quantity(*m->frequency, QStringLiteral("Hz")));
        }
        if (m->duty) {
            parts << tr("duty %1 %").arg(QString::number(*m->duty * 100, 'f', 1));
        }
    } else if (!record_mode_ && !t.samples.empty() && t.samples.front().time > scope_->window_start()) {
        // The window shows only the envelope of older samples (AN-09).
        parts << QStringLiteral("<b>%1</b>").arg(t.name.toHtmlEscaped())
              << tr("measurements use the full-resolution samples, from %1").arg(format_seconds(t.samples.front().time));
    }
    QString text = parts.join(QStringLiteral("&nbsp;&nbsp;"));
    if (scope_->cursors_enabled()) {
        const double a = scope_->cursor(0);
        const double b = scope_->cursor(1);
        const double dt = b - a;
        QString cursor = tr("A %1  B %2  Δt %3").arg(format_seconds(a), format_seconds(b), format_seconds(dt));
        if (std::abs(dt) > 0) {
            cursor += tr("  1/Δt %1").arg(quantity(1.0 / std::abs(dt), QStringLiteral("Hz")));
        }
        const auto va = sim::value_at(t.samples, a);
        const auto vb = sim::value_at(t.samples, b);
        if (va && vb) {
            cursor += tr("  %1: %2 / %3  Δ %4")
                          .arg(t.name, quantity(*va, t.unit), quantity(*vb, t.unit), quantity(*vb - *va, t.unit));
        }
        text += QStringLiteral("<br>") + cursor.toHtmlEscaped();
    }
    measurements_->setText(text);
}

bool AnalyzerWindow::export_csv(const QString& path, QString& error) const
{
    // Every sample of the window, not the thinned ones on the screen.
    auto traces = collect(scope_->window_start(), scope_->window_end());
    for (std::size_t i = 0; i < traces.size() && i < scope_->traces().size(); ++i) {
        traces[i].visible = scope_->traces()[i].visible;
    }
    std::vector<const ScopeTrace*> visible;
    for (const auto& t : traces) {
        if (t.visible && !t.samples.empty()) {
            visible.push_back(&t);
        }
    }
    if (visible.empty()) {
        error = tr("There is no visible channel with data.");
        return false;
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        error = file.errorString();
        return false;
    }
    QTextStream out(&file);
    out << "# SimNodus " << QCoreApplication::applicationVersion() << "; "
        << (controller_ ? controller_->mode_description() : QString()) << "\n";
    out << "time_s";
    for (const auto* t : visible) {
        out << "," << t->name << "_" << t->unit;
    }
    out << "\n";
    out.setRealNumberPrecision(12);
    // Rows at the first channel's sample times; all channels share the
    // engine's accepted time points, others are interpolated if needed.
    for (const auto& s : visible.front()->samples) {
        if (s.time < scope_->window_start() || s.time > scope_->window_end()) {
            continue;
        }
        out << QString::number(s.time, 'g', 12);
        for (const auto* t : visible) {
            const auto v = sim::value_at(t->samples, s.time);
            out << "," << (v ? QString::number(*v, 'g', 12) : QString());
        }
        out << "\n";
    }
    return true;
}

void AnalyzerWindow::export_csv_dialog()
{
    const QString path = QFileDialog::getSaveFileName(this, tr("Export channels"), tr("signals.csv"), tr("CSV files (*.csv)"));
    if (path.isEmpty()) {
        return;
    }
    QString error;
    if (!export_csv(path, error)) {
        QMessageBox::warning(this, tr("Export channels"), error);
    }
}

bool AnalyzerWindow::export_vcd(const QString& path, QString& error) const
{
    std::vector<const RunController::LogicLane*> chosen;
    for (int i = 0; i < static_cast<int>(logic_lanes_.size()); ++i) {
        const auto* item = lane_list_->item(i);
        if (item && item->checkState() == Qt::Checked) {
            chosen.push_back(&logic_lanes_[static_cast<std::size_t>(i)]);
        }
    }
    if (!controller_ || chosen.empty()) {
        error = tr("Check the lanes to export in the Logic tab.");
        return false;
    }
    // The dump starts where every chosen lane has data: probe history is
    // limited by the sample buffer, pin logs reach further back.
    double start = 0.0;
    for (const auto* lane : chosen) {
        if (lane->channel >= 0 && lane->channel < static_cast<int>(controller_->channels().size())) {
            const auto samples = controller_->samples(controller_->channels()[static_cast<std::size_t>(lane->channel)], 0.0);
            if (!samples.empty()) {
                start = std::max(start, samples.front().time);
            }
        }
    }
    auto to_ns = [](double seconds) { return static_cast<std::uint64_t>(std::llround(std::max(0.0, seconds) * 1e9)); };
    std::vector<sim::VcdSignal> dump;
    for (const auto* lane : chosen) {
        const auto levels = controller_->lane_data(*lane, start, threshold_->value());
        sim::VcdSignal signal{lane->title.toStdString(), levels.initial, {}};
        for (const auto& [time, level] : levels.changes) {
            signal.changes.emplace_back(to_ns(time), level);
        }
        dump.push_back(std::move(signal));
    }
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        error = file.errorString();
        return false;
    }
    const std::string text = sim::write_vcd(dump, to_ns(start),
        "SimNodus " + QCoreApplication::applicationVersion().toStdString(),
        controller_->mode_description().toStdString());
    if (file.write(text.data(), static_cast<qint64>(text.size())) != static_cast<qint64>(text.size())) {
        error = file.errorString();
        return false;
    }
    return true;
}

void AnalyzerWindow::export_vcd_dialog()
{
    const QString path = QFileDialog::getSaveFileName(this, tr("Export logic lanes"), tr("signals.vcd"), tr("VCD files (*.vcd)"));
    if (path.isEmpty()) {
        return;
    }
    QString error;
    if (!export_vcd(path, error)) {
        QMessageBox::warning(this, tr("Export logic lanes"), error);
    }
}

void AnalyzerWindow::export_png_dialog()
{
    const QString path = QFileDialog::getSaveFileName(this, tr("Export plot"), tr("scope.png"), tr("PNG images (*.png)"));
    if (!path.isEmpty() && !scope_->grab().save(path)) {
        QMessageBox::warning(this, tr("Export plot"), tr("The image could not be written."));
    }
}

void AnalyzerWindow::save_settings(QSettings& settings) const
{
    settings.setValue(QStringLiteral("analyzer/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("analyzer/state"), saveState());
    settings.setValue(QStringLiteral("analyzer/visible"), isVisible());
    settings.setValue(QStringLiteral("analyzer/timebase"), timebase_->currentData());
    settings.setValue(QStringLiteral("analyzer/tab"), tabs_->currentIndex());
    settings.setValue(QStringLiteral("analyzer/mode"), mode_->currentIndex());
    // The decoders (SN-288), each as its JSON text.
    QStringList decoders;
    for (const auto& decoder : decoders_) {
        decoders << QString::fromUtf8(QJsonDocument(decoder.to_json()).toJson(QJsonDocument::Compact));
    }
    settings.setValue(QStringLiteral("analyzer/decoders"), decoders);
}

void AnalyzerWindow::restore_settings(const QSettings& settings)
{
    restore_window_geometry(*this, settings.value(QStringLiteral("analyzer/geometry")).toByteArray());
    restoreState(settings.value(QStringLiteral("analyzer/state")).toByteArray());
    const double step = settings.value(QStringLiteral("analyzer/timebase"), 0.1).toDouble();
    const int index = timebase_->findData(step);
    if (index >= 0) {
        timebase_->setCurrentIndex(index);
    }
    tabs_->setCurrentIndex(std::clamp(settings.value(QStringLiteral("analyzer/tab"), 0).toInt(), 0, tabs_->count() - 1));
    mode_->setCurrentIndex(std::clamp(settings.value(QStringLiteral("analyzer/mode"), 0).toInt(), 0, 1));
    std::vector<Decoder> decoders;
    for (const auto& text : settings.value(QStringLiteral("analyzer/decoders")).toStringList()) {
        if (const auto decoder = Decoder::from_json(QJsonDocument::fromJson(text.toUtf8()).object())) {
            decoders.push_back(*decoder);
        }
    }
    set_decoders(std::move(decoders));
}

void AnalyzerWindow::showEvent(QShowEvent* event)
{
    QMainWindow::showEvent(event);
    timer_.start();
    refresh();
    emit visibility_changed(true);
}

void AnalyzerWindow::hideEvent(QHideEvent* event)
{
    QMainWindow::hideEvent(event);
    timer_.stop();
    emit visibility_changed(false);
}

} // namespace simnodus::ui
