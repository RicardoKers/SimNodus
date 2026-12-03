// Copyright (c) 2026 Ricardo Kerschbaumer
// SPDX-License-Identifier: MIT
//
// End-to-end tests of the Circuit Editor and the run controls (SN-112..SN-122),
// driven through the real main window, offscreen.
#include "analyzer_window.hpp"
#include "chart_painter.hpp"
#include "app_settings.hpp"
#include "document.hpp"
#include "logic_widget.hpp"
#include "user_models.hpp"
#include "component_panel.hpp"
#include "control_server.hpp"
#include "diagram_export.hpp"
#include "io_link.hpp"
#include "main_window.hpp"
#include "memory_window.hpp"
#include "register_window.hpp"
#include "messages_panel.hpp"
#include "fuses_dialog.hpp"
#include "properties_panel.hpp"
#include "run_controller.hpp"
#include "schematic_scene.hpp"
#include "schematic_view.hpp"
#include "settings_dialog.hpp"
#include "theme.hpp"
#include "uart_terminal.hpp"

#ifndef Q_MOC_RUN // Qt 6.4's moc cannot parse the C++20 standard headers these pull in
#include "automation/automation.hpp"
#include "editing/operations.hpp"
#include "model/engineering.hpp"
#include "io/project_file.hpp"
#include "netlist/connectivity.hpp"
#include "sim/engine_host.hpp"
#endif

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QClipboard>
#include <QComboBox>
#include <QCursor>
#include <QDialog>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QTreeView>
#include <QFile>
#include <QFileInfo>
#include <QGraphicsItem>
#include <QImage>
#include <QMenu>
#include <QProcess>
#include <QSet>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocalSocket>
#include <QTcpServer>
#include <QTcpSocket>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableView>
#include <QTableWidget>
#include <QPointer>
#include <QScrollArea>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QTranslator>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QUndoStack>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <memory>

using namespace simnodus;
using namespace simnodus::ui;

class EditorTests : public QObject {
    Q_OBJECT

private:
    QTemporaryDir dir_;
    std::unique_ptr<QSettings> settings_;
    MainWindow* window_ = nullptr;
    int counter_ = 0;

    Document& doc() { return *window_->document(); }
    SchematicView* view() { return window_->schematic(); }

    QPoint at(model::Point grid) const { return window_->schematic()->mapFromScene(to_scene(grid)); }

    // QTest::mouseMove does not deliver move events offscreen; send them.
    void move_to(model::Point grid, Qt::MouseButtons buttons)
    {
        const QPointF local = at(grid);
        QMouseEvent event(QEvent::MouseMove, local, view()->viewport()->mapToGlobal(local), Qt::NoButton, buttons,
            Qt::NoModifier);
        QApplication::sendEvent(view()->viewport(), &event);
    }

    model::Id place(const char* type, model::Point position, model::Orientation o = {})
    {
        model::Id id = model::no_id;
        doc().apply(editing::add_component(doc().id_source(), *window_->library().find(type), position, o, &id));
        return id;
    }

    void label(model::Id component, const char* pin, const char* name)
    {
        const auto* c = doc().schematic().component(component);
        const auto* d = window_->library().find(c->type);
        doc().apply(editing::add_label(doc().id_source(), library::pin_position(*d, *d->pin(pin), *c), name));
    }

    // A request through the window's external control (SN-216); the result, or null on failure.
    automation::json control(const std::string& command, automation::json args = automation::json::object())
    {
        last_reply_ = window_->control()->execute({{"command", command}, {"args", std::move(args)}});
        return last_reply_.value("ok", false) ? last_reply_["result"] : automation::json(nullptr);
    }
    automation::json last_reply_;

    // 100 Hz square wave into an RC low-pass, built through external control.
    void control_rc()
    {
        QVERIFY(control("component.add", {{"type", "vpulse"}, {"at", {0, 0}}, {"parameters", {{"f", "100"}}}}).is_object());
        QVERIFY(control("component.add",
            {{"type", "resistor"}, {"at", {6, -6}}, {"rotation", 270}, {"parameters", {{"R", "1k"}}}}).is_object());
        QVERIFY(control("component.add", {{"type", "capacitor"}, {"at", {12, 0}}, {"parameters", {{"C", "1u"}}}}).is_object());
        QVERIFY(control("component.add", {{"type", "ground"}, {"attach", {{"to", "V1.-"}}}}).is_object());
        QVERIFY(control("wire.connect", {{"from", "V1.+"}, {"to", "R1.1"}}).is_object());
        QVERIFY(control("wire.connect", {{"from", "R1.2"}, {"to", "C1.1"}}).is_object());
        QVERIFY(control("wire.connect", {{"from", "C1.2"}, {"to", "V1.-"}}).is_object());
        QVERIFY(control("label.add", {{"name", "OUT"}, {"at", "C1.1"}}).is_object());
    }

    static bool engine_available()
    {
#ifdef SIMNODUS_TEST_NGSPICE_LIBRARY
        return true;
#else
        return false;
#endif
    }

private slots:
    void initTestCase()
    {
        QVERIFY(dir_.isValid());
        theme::apply(*qApp);
#ifdef SIMNODUS_TEST_NGSPICE_LIBRARY
        sim::EngineHost::instance().set_location({SIMNODUS_TEST_NGSPICE_LIBRARY, SIMNODUS_TEST_NGSPICE_SCRIPTS});
#endif
    }

    void init()
    {
        settings_ = open_settings(dir_.filePath(QStringLiteral("editor-%1.ini").arg(++counter_)));
        window_ = new MainWindow(*settings_);
        window_->set_confirm_discard(true);
        window_->resize(1200, 800);
        window_->show();
        QVERIFY(QTest::qWaitForWindowExposed(window_));
        QVERIFY(!window_->library().empty());
    }

    void cleanup()
    {
        delete window_;
        window_ = nullptr;
    }

    void placing_by_clicks_numbers_designators_and_undoes()
    {
        view()->begin_place(window_->library().find("resistor"));
        QCOMPARE(view()->tool(), Tool::Place);
        move_to({10, 10}, Qt::NoButton);
        QTest::mouseClick(view()->viewport(), Qt::LeftButton, {}, at({10, 10}));
        move_to({20, 10}, Qt::NoButton);
        QTest::mouseClick(view()->viewport(), Qt::LeftButton, {}, at({20, 10}));
        QTest::keyClick(view(), Qt::Key_Escape);
        QCOMPARE(view()->tool(), Tool::Select);
        const auto& s = doc().schematic();
        QCOMPARE(s.components().size(), std::size_t{2});
        QCOMPARE(s.components()[0].designator, std::string("R1"));
        QCOMPARE(s.components()[1].designator, std::string("R2"));
        QCOMPARE(s.components()[0].position, (model::Point{10, 10}));
        doc().undo_stack()->undo();
        QCOMPARE(doc().schematic().components().size(), std::size_t{1});
        doc().undo_stack()->redo();
        QCOMPARE(doc().schematic().components().size(), std::size_t{2});
        QVERIFY(window_->isWindowModified());
    }

    void wire_tool_connects_two_pins()
    {
        const model::Id a = place("resistor", {0, 0});
        const model::Id b = place("resistor", {10, 0});
        view()->set_tool(Tool::Wire);
        QTest::mouseClick(view()->viewport(), Qt::LeftButton, {}, at({0, 3}));
        move_to({10, 6}, Qt::NoButton);
        QTest::mouseClick(view()->viewport(), Qt::LeftButton, {}, at({10, 3})); // ends on a pin: finishes
        QCOMPARE(doc().schematic().wires().size(), std::size_t{1});
        const auto conn = netlist::build_connectivity(doc().schematic(), window_->library());
        QCOMPARE(conn.net_of_pin({a, "2"}), conn.net_of_pin({b, "2"}));
        QVERIFY(editing::is_orthogonal(doc().schematic().wires()[0].points));
    }

    void dragging_a_component_keeps_its_wire_attached()
    {
        const model::Id r = place("resistor", {0, 0});
        doc().apply(editing::add_wire(doc().id_source(), {{0, 3}, {0, 10}, {8, 10}}));
        QTest::mousePress(view()->viewport(), Qt::LeftButton, {}, at({0, 0}));
        move_to({3, -1}, Qt::LeftButton);
        move_to({5, -2}, Qt::LeftButton);
        QTest::mouseRelease(view()->viewport(), Qt::LeftButton, {}, at({5, -2}));
        const auto* c = doc().schematic().component(r);
        QCOMPARE(c->position, (model::Point{5, -2}));
        const auto& w = doc().schematic().wires()[0].points;
        QCOMPARE(w.front(), (model::Point{5, 1})); // pin 2 moved with the component
        QCOMPARE(w.back(), (model::Point{8, 10}));
        QVERIFY(editing::is_orthogonal(w));
        doc().undo_stack()->undo(); // one undo step for the whole drag
        QCOMPARE(doc().schematic().component(r)->position, (model::Point{0, 0}));
    }

    void properties_panel_edits_values_with_validation()
    {
        const model::Id r = place("resistor", {0, 0});
        window_->scene()->select_ids({r});
        auto* edit = window_->properties()->findChild<QLineEdit*>(QStringLiteral("parameter_R"));
        QVERIFY(edit);
        edit->setFocus();
        edit->selectAll();
        QTest::keyClicks(edit, QStringLiteral("4k7"));
        QTest::keyClick(edit, Qt::Key_Return);
        QCOMPARE(doc().schematic().component(r)->parameters.at("R"), std::string("4k7"));
        edit = window_->properties()->findChild<QLineEdit*>(QStringLiteral("parameter_R"));
        edit->setFocus();
        edit->selectAll();
        QTest::keyClicks(edit, QStringLiteral("abc"));
        QTest::keyClick(edit, Qt::Key_Return);
        QCOMPARE(doc().schematic().component(r)->parameters.at("R"), std::string("4k7")); // invalid: not applied
        QVERIFY(!edit->toolTip().isEmpty());
    }

    void properties_panel_offers_the_computers_serial_ports()
    {
        // SN-237: the Port of a Serial Port part lists the computer's ports and
        // loopback, and takes a typed name too.
        const model::Id j = place("serial_port", {0, 0});
        window_->scene()->select_ids({j});
        auto* box = window_->properties()->findChild<QComboBox*>(QStringLiteral("parameter_port"));
        QVERIFY(box);
        QVERIFY(box->isEditable());
        QVERIFY(box->findText(QStringLiteral("loopback")) >= 0);
        QCOMPARE(box->currentText(), QStringLiteral("loopback"));
        box->lineEdit()->setFocus();
        box->lineEdit()->selectAll();
        QTest::keyClicks(box->lineEdit(), QStringLiteral("COM7"));
        QTest::keyClick(box->lineEdit(), Qt::Key_Return);
        QCOMPARE(doc().schematic().component(j)->parameters.at("port"), std::string("COM7"));
        auto* parity = window_->properties()->findChild<QComboBox*>(QStringLiteral("parameter_parity"));
        QVERIFY(parity);
        QCOMPARE(parity->currentData().toString(), QStringLiteral("None"));
    }

    void buses_and_splitters_edit_in_the_properties_panel()
    {
        model::Id bus = model::no_id;
        model::Id splitter = model::no_id;
        doc().apply(editing::add_bus(doc().id_source(), {{0, 0}, {20, 0}}, "D", &bus));
        doc().apply(editing::add_splitter(doc().id_source(), {20, 0}, "D", 0, {4}, {1, 1, 1, 1}, &splitter));
        QVERIFY(window_->scene()->item_of(bus));
        QVERIFY(window_->scene()->item_of(splitter));
        QCOMPARE(window_->scene()->element_at(view()->mapToScene(at({10, 0}))), bus);
        // Bit 2's pin is a named net: a wire may end there.
        QCOMPARE(window_->scene()->net_name_at({22, 4}).value_or(""), std::string("D2"));
        window_->scene()->select_ids({bus});
        auto* name = window_->properties()->findChild<QLineEdit*>(QStringLiteral("busName"));
        QVERIFY(name);
        name->setText(QStringLiteral("DATA"));
        emit name->editingFinished();
        QCOMPARE(doc().schematic().bus(bus)->name, std::string("DATA"));
        QCOMPARE(doc().schematic().splitter(splitter)->bus, std::string("DATA")); // follows the bus
        window_->scene()->select_ids({splitter});
        auto* outputs = window_->properties()->findChild<QLineEdit*>(QStringLiteral("splitterOutputs"));
        QVERIFY(outputs);
        QCOMPARE(outputs->text(), QStringLiteral("4*1"));
        outputs->setText(QStringLiteral("2,2"));
        emit outputs->editingFinished();
        QCOMPARE(doc().schematic().splitter(splitter)->outputs, (std::vector<int>{2, 2}));
        doc().undo_stack()->undo();
        QCOMPARE(doc().schematic().splitter(splitter)->outputs, (std::vector<int>{1, 1, 1, 1}));
    }

    void dragging_a_potentiometer_moves_the_wiper_with_the_mouse()
    {
        // Upside down (pin 1 at the bottom, as in examples 14-16): dragging up must
        // move the arrow up, that is towards 100 %.
        const model::Id rv = place("potentiometer", {0, 0}, {180, false});
        double last = -1;
        connect(view(), &SchematicView::control_changed, this, [&last](model::Id, double value) { last = value; });
        view()->set_running(true);
        QTest::mousePress(view()->viewport(), Qt::LeftButton, Qt::NoModifier, at({0, 0}));
        move_to({0, -4}, Qt::LeftButton);
        QTest::mouseRelease(view()->viewport(), Qt::LeftButton, Qt::NoModifier, at({0, -4}));
        view()->set_running(false);
        QVERIFY2(last > 0.0, qPrintable(QStringLiteral("value %1").arg(last)));
        (void)rv;
    }

    void clicking_a_sensor_while_running_selects_it()
    {
        // Owner's report of 2026-11-13: an LM75 could not be selected while
        // running, every click went to its temperature. A click without
        // dragging selects the part and leaves its value alone.
        const model::Id u = place("lm75", {0, 0});
        bool changed = false;
        connect(view(), &SchematicView::control_changed, this, [&changed](model::Id, double) { changed = true; });
        view()->set_running(true);
        window_->scene()->clearSelection();
        QTest::mousePress(view()->viewport(), Qt::LeftButton, Qt::NoModifier, at({0, 0}));
        QTest::mouseRelease(view()->viewport(), Qt::LeftButton, Qt::NoModifier, at({0, 0}));
        view()->set_running(false);
        QVERIFY(!changed);
        QCOMPARE(window_->scene()->selected_ids(), (std::set<model::Id>{u}));
    }

    void dragging_a_joystick_moves_both_axes_and_springs_back()
    {
        // SN-273: the stick follows the mouse on both axes and returns to the
        // center on release; the SW square holds the push switch.
        const model::Id js = place("joystick_ky023", {0, 0});
        std::map<int, double> last;
        std::vector<std::pair<int, double>> seen;
        connect(view(), &SchematicView::control_changed, this, [&](model::Id id, double value, int slot) {
            if (id == js) {
                last[slot] = value;
                seen.emplace_back(slot, value);
            }
        });
        view()->set_running(true);
        QTest::mousePress(view()->viewport(), Qt::LeftButton, Qt::NoModifier, at({-1, -2}));
        move_to({2, -5}, Qt::LeftButton); // right and up
        const double x = last[0];
        const double y = last[1];
        QTest::mouseRelease(view()->viewport(), Qt::LeftButton, Qt::NoModifier, at({2, -5}));
        QVERIFY2(x > 0.8 && y > 0.8, qPrintable(QStringLiteral("x %1, y %2").arg(x).arg(y)));
        QCOMPARE(last[0], 0.5);
        QCOMPARE(last[1], 0.5);
        seen.clear();
        QTest::mousePress(view()->viewport(), Qt::LeftButton, Qt::NoModifier, at({4, -5}));
        QVERIFY(!seen.empty() && seen.back() == std::make_pair(2, 1.0));
        QTest::mouseRelease(view()->viewport(), Qt::LeftButton, Qt::NoModifier, at({4, -5}));
        QVERIFY(seen.back() == std::make_pair(2, 0.0));
        view()->set_running(false);
    }

    void keys_of_the_keyboard_work_switches_buttons_and_inputs()
    {
        // A part's Keyboard key works it while running: a switch and a digital
        // input change over at each press, a button stays closed while held.
        const model::Id sw = place("spst", {0, 0});
        const model::Id button = place("button_no", {20, 0});
        const model::Id input = place("digital_input", {40, 0});
        const model::Id other = place("button_no", {60, 0}); // no key
        doc().apply(editing::set_parameter(doc().schematic(), sw, "key", "a"));
        doc().apply(editing::set_parameter(doc().schematic(), button, "key", "B"));
        doc().apply(editing::set_parameter(doc().schematic(), input, "key", " up "));
        std::vector<std::pair<model::Id, double>> seen;
        const auto watch = connect(view(), &SchematicView::control_changed, this,
            [&](model::Id id, double value, int slot) {
                QCOMPARE(slot, 0);
                seen.emplace_back(id, value);
            });
        view()->setFocus();
        // Not running: the keys are the editor's.
        QTest::keyClick(view(), Qt::Key_A);
        QVERIFY(seen.empty());
        view()->set_running(true);
        QTest::keyClick(view(), Qt::Key_A);
        QCOMPARE(seen.size(), std::size_t{1});
        QVERIFY(seen.back() == std::make_pair(sw, 1.0));
        QTest::keyClick(view(), Qt::Key_A, Qt::ShiftModifier); // "A" and "a" are the same key
        QCOMPARE(seen.size(), std::size_t{2});
        QKeyEvent with_ctrl(QEvent::KeyPress, Qt::Key_A, Qt::ControlModifier, QString());
        QApplication::sendEvent(view(), &with_ctrl); // Ctrl+A is not the key A
        QCOMPARE(seen.size(), std::size_t{2});
        QTest::keyPress(view(), Qt::Key_B);
        QVERIFY(seen.back() == std::make_pair(button, 1.0));
        QKeyEvent repeat(QEvent::KeyPress, Qt::Key_B, Qt::NoModifier, QStringLiteral("b"), true);
        QApplication::sendEvent(view(), &repeat); // held: no second press
        QCOMPARE(seen.size(), std::size_t{3});
        QTest::keyRelease(view(), Qt::Key_B);
        QVERIFY(seen.back() == std::make_pair(button, 0.0));
        QTest::keyClick(view(), Qt::Key_Up);
        QVERIFY(seen.back() == std::make_pair(input, 1.0));
        QCOMPARE(seen.size(), std::size_t{5});
        // A key given to a part is not a menu's shortcut while running.
        QKeyEvent override(QEvent::ShortcutOverride, Qt::Key_B, Qt::NoModifier, QStringLiteral("b"));
        override.ignore();
        QApplication::sendEvent(view(), &override);
        QVERIFY(override.isAccepted());
        QKeyEvent free_key(QEvent::ShortcutOverride, Qt::Key_C, Qt::NoModifier, QStringLiteral("c"));
        free_key.ignore();
        QApplication::sendEvent(view(), &free_key);
        QVERIFY(!free_key.isAccepted());
        // A button held when the diagram loses the keyboard is released.
        QTest::keyPress(view(), Qt::Key_B);
        QVERIFY(seen.back() == std::make_pair(button, 1.0));
        if (view()->hasFocus()) {
            view()->clearFocus();
        } else {
            QTest::keyRelease(view(), Qt::Key_B); // a window that is not active has no focus to lose
        }
        QVERIFY(seen.back() == std::make_pair(button, 0.0));
        for (const auto& [id, value] : seen) {
            QVERIFY(id != other);
        }
        view()->set_running(false);
        disconnect(watch); // `seen` ends with this function
    }

    void a_keyboard_key_is_given_and_removed_in_the_properties_panel()
    {
        // Owner's report of 2026-11-16: the field did not take an empty text, so a
        // key once given could not be removed.
        const model::Id sw = place("spst", {0, 0});
        window_->scene()->select_ids({sw});
        const auto field = [&] {
            auto* edit = window_->properties()->findChild<QLineEdit*>(QStringLiteral("parameter_key"));
            edit->setFocus();
            edit->selectAll();
            return edit;
        };
        QVERIFY(window_->properties()->findChild<QLineEdit*>(QStringLiteral("parameter_key")));
        auto* edit = field();
        QTest::keyClicks(edit, QStringLiteral("k"));
        QTest::keyClick(edit, Qt::Key_Return); // to the field itself: a window that is not active has no focus widget
        QCOMPARE(doc().schematic().component(sw)->parameters.at("key"), std::string("k"));
        edit = field();
        QTest::keyClick(edit, Qt::Key_Delete);
        QVERIFY(edit->text().isEmpty());
        QVERIFY(edit->toolTip().isEmpty()); // not marked as a mistake
        QTest::keyClick(edit, Qt::Key_Return);
        QCOMPARE(doc().schematic().component(sw)->parameters.at("key"), std::string());
        // No key again: nothing answers the keyboard.
        bool changed = false;
        const auto watch = connect(view(), &SchematicView::control_changed, this, [&changed] { changed = true; });
        view()->set_running(true);
        QTest::keyClick(view(), Qt::Key_K);
        view()->set_running(false);
        disconnect(watch);
        QVERIFY(!changed);
        // A text that has a default (a block port's name) still cannot be emptied.
        const auto* port = window_->library().find("io_bit_in");
        QVERIFY(port && !port->parameter("address")->default_value.empty());
    }

    void the_digital_input_drives_its_level_and_follows_a_click()
    {
        if (!engine_available()) {
            QSKIP("No ngspice library configured for this build.");
        }
        const model::Id input = place("digital_input", {0, 0});
        doc().apply(editing::set_parameter(doc().schematic(), input, "Vhigh", "3.3"));
        label(input, "1", "A");
        const model::Id r = place("resistor", {20, 0});
        doc().apply(editing::set_parameter(doc().schematic(), r, "R", "330"));
        label(r, "1", "A");
        label(r, "2", "K");
        const model::Id led = place("led", {40, 0});
        label(led, "A", "K");
        label(led, "K", "0");
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(window_->scene()->live().glow.count(led) > 0, 5000);
        QVERIFY(window_->scene()->live().glow.at(led).level < 1e-4); // level 0: dark
        QTest::mouseClick(view()->viewport(), Qt::LeftButton, Qt::NoModifier, at({-1, 0}));
        QTRY_VERIFY_WITH_TIMEOUT(window_->scene()->live().glow.at(led).level > 0.1, 5000);
        QTRY_COMPARE_WITH_TIMEOUT(window_->scene()->live().controls.at(input), 1.0, 5000);
        window_->stop();
    }

    void the_digital_output_shows_the_level_and_lights()
    {
        // SN-306: a digital input on IN, a digital output on IN; a click turns both to 1.
        if (!engine_available()) {
            QSKIP("No ngspice library configured for this build.");
        }
        const model::Id input = place("digital_input", {0, 0});
        label(input, "1", "IN");
        const model::Id output = place("digital_output", {20, 0});
        label(output, "1", "IN");
        QVERIFY(control("circuit.check")["errors"] == 0); // no ground symbol needed
        window_->run();
        QTRY_VERIFY2_WITH_TIMEOUT(window_->run_controller()->active(), qPrintable(window_->messages()->text(false)), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(window_->scene()->live().states.count(output) > 0, 5000);
        QCOMPARE(window_->scene()->live().states.at(output), QStringLiteral("0"));
        QTest::mouseClick(view()->viewport(), Qt::LeftButton, Qt::NoModifier, at({-1, 0}));
        QTRY_COMPARE_WITH_TIMEOUT(window_->scene()->live().states.at(output), QStringLiteral("1"), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(window_->scene()->live().lights.count(output) > 0
                && window_->scene()->live().lights.at(output).levels.at(0) > 0.5,
            5000);
        window_->stop();
    }

    void a_net_is_highlighted_by_pin_by_name_and_from_the_keyboard()
    {
        // SN-309: every wire, pin and label of the net; it follows edits and ends with its anchor.
        control_rc();
        auto* scene = window_->scene();
        auto result = control("view.net", {{"target", "R1.2"}});
        QVERIFY2(result.is_object(), last_reply_.dump().c_str());
        QCOMPARE(result["net"].get<std::string>(), std::string("OUT"));
        QCOMPARE(result["pins"].size(), std::size_t{2}); // R1.2 and C1.1
        QVERIFY(scene->highlighted_net().has_value());
        const QString summary = scene->net_summary(*scene->highlighted_net());
        QVERIFY2(summary.contains(QStringLiteral("C1.1")) && summary.contains(QStringLiteral("R1.2")), qPrintable(summary));
        QVERIFY(control("view.net", {{"target", "out"}}).is_object()); // by the net's name
        QVERIFY(control("view.net", {{"target", "R9.1"}}).is_null());
        // Esc clears it.
        view()->setFocus();
        QTest::keyClick(view(), Qt::Key_Escape);
        QVERIFY(!scene->highlighted_net().has_value());
        // H with a wire selected and the mouse away from the canvas; H again clears it.
        model::Id wire = model::no_id;
        for (const auto& [id, net] : scene->connectivity().wire_net) {
            if (scene->connectivity().nets[static_cast<std::size_t>(net)].name == "OUT") {
                wire = id;
            }
        }
        QVERIFY(wire != model::no_id);
        QCursor::setPos(view()->mapToGlobal(QPoint(-40, -40)));
        scene->select_ids({wire});
        view()->toggle_net_highlight();
        QVERIFY(scene->highlighted_net().has_value());
        QCOMPARE(scene->connectivity().nets[static_cast<std::size_t>(*scene->highlighted_net())].name, std::string("OUT"));
        view()->toggle_net_highlight();
        QVERIFY(!scene->highlighted_net().has_value());
        // The highlight follows an edit and ends when its pin goes away.
        QVERIFY(control("view.net", {{"target", "C1.1"}}).is_object());
        QVERIFY(control("component.set", {{"component", "R1"}, {"parameters", {{"R", "2k"}}}}).is_object());
        QVERIFY(scene->highlighted_net().has_value());
        QVERIFY(control("items.delete", {{"items", {"C1"}}}).is_object());
        QVERIFY(!scene->highlighted_net().has_value());
    }

    void the_diagram_is_exported_as_png_or_svg_in_light_or_dark()
    {
        // SN-310: drawn in the chosen colors, the window's own colors and selection kept.
        control_rc();
        auto* scene = window_->scene();
        const model::Id r1 = doc().schematic().component_by_designator("R1")->id;
        scene->select_ids({r1});
        const QColor before = theme::canvas_background;
        const QString png = dir_.filePath(QStringLiteral("rc.png"));
        auto result = control("view.export", {{"path", png.toStdString()}, {"background", "dark"}, {"scale", 2}});
        QVERIFY2(result.is_object(), last_reply_.dump().c_str());
        const QImage image(png);
        QVERIFY(!image.isNull());
        const QRectF rect = diagram_rect(*scene);
        QCOMPARE(image.width(), static_cast<int>(std::ceil(rect.width() * 2)));
        QCOMPARE(image.height(), static_cast<int>(std::ceil(rect.height() * 2)));
        QCOMPARE(image.pixelColor(1, 1).rgb(), theme::canvas_colors(true).canvas.rgb());
        QCOMPARE(theme::canvas_background, before);
        QCOMPARE(scene->selected_ids(), std::set<model::Id>{r1});
        // Light SVG: a drawing with the parts' texts.
        const QString svg = dir_.filePath(QStringLiteral("rc.svg"));
        QVERIFY(control("view.export", {{"path", svg.toStdString()}}).is_object());
        QFile file(svg);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray text = file.readAll();
        QVERIFY(text.contains("<svg"));
        QVERIFY(text.contains(">R1<") || text.contains("R1</text>"));
        QVERIFY(text.contains(theme::canvas_colors(false).canvas.name().toLatin1()));
        QVERIFY(control("view.export", {{"path", dir_.filePath(QStringLiteral("rc.jpg")).toStdString()}}).is_null());
        // An empty diagram has nothing to export.
        QVERIFY(control("project.new", {{"discard", true}}).is_object());
        QVERIFY(control("view.export", {{"path", png.toStdString()}}).is_null());
    }

    void the_examples_menu_has_a_submenu_per_folder()
    {
        // SN-305: examples/01_Analog_circuits is File > Examples > Analog circuits.
        QMenu* analog = nullptr;
        for (auto* menu : window_->findChildren<QMenu*>()) {
            analog = menu->title() == QStringLiteral("Analog circuits") ? menu : analog;
        }
        QVERIFY(analog != nullptr);
        QStringList names;
        for (const auto* action : analog->actions()) {
            names << action->text();
        }
        QVERIFY2(names.contains(QStringLiteral("01 LED and push button")), qPrintable(names.join(QStringLiteral(", "))));
        QVERIFY(names.contains(QStringLiteral("74 Optocoupler PC817 and 4N25")));
        // An example opens from its folder: its files (firmware) are found relative to it.
        QMenu* blue_pill = nullptr;
        for (auto* menu : window_->findChildren<QMenu*>()) {
            blue_pill = menu->title() == QStringLiteral("Blue Pill (STM32F103)") ? menu : blue_pill;
        }
        QVERIFY(blue_pill != nullptr);
    }

    void dragging_an_adjustable_source_up_raises_it()
    {
        // Owner's report of 2026-10-25: up lowered the value, against the wheel.
        place("vadj", {0, 0});
        double last = -1;
        connect(view(), &SchematicView::control_changed, this, [&last](model::Id, double value) { last = value; });
        view()->set_running(true);
        QTest::mousePress(view()->viewport(), Qt::LeftButton, Qt::NoModifier, at({0, 0}));
        move_to({0, -4}, Qt::LeftButton);
        QTest::mouseRelease(view()->viewport(), Qt::LeftButton, Qt::NoModifier, at({0, -4}));
        view()->set_running(false);
        QVERIFY2(last > 0.0, qPrintable(QStringLiteral("value %1").arg(last)));
    }

    void messages_can_be_copied()
    {
        auto* messages = window_->messages();
        messages->clear();
        messages->add(Severity::Warning, QStringLiteral("first"), QStringLiteral("check"));
        messages->add(Severity::Error, QStringLiteral("second"));
        const QStringList all = messages->text(false).split(QLatin1Char('\n'));
        QCOMPARE(all.size(), 2);
        QVERIFY(all[0].endsWith(QStringLiteral(": first (check)")));
        QVERIFY(all[1].endsWith(QStringLiteral(": second")));
        QVERIFY(messages->text(true).isEmpty()); // nothing selected
        auto* list = messages->findChild<QTreeWidget*>(QStringLiteral("messageList"));
        QVERIFY(list);
        list->topLevelItem(1)->setSelected(true);
        QVERIFY(messages->text(true).endsWith(QStringLiteral(": second")));
        list->setFocus();
        QTest::keyClick(list, Qt::Key_C, Qt::ControlModifier);
        QVERIFY(QApplication::clipboard()->text().endsWith(QStringLiteral(": second")));
        messages->clear();
    }

    void potentiometer_shows_its_position()
    {
        const model::Id rv = place("potentiometer", {0, 0});
        auto* item = window_->scene()->item_of(rv);
        QVERIFY(item);
        const QRectF at_half = item->boundingRect(); // "50 %" left of the body
        doc().apply(editing::set_parameter(doc().schematic(), rv, "position", "100"));
        const QRectF at_full = item->boundingRect(); // "100 %", wider and lower
        QVERIFY(at_full.left() < at_half.left());
        QVERIFY(at_full.bottom() >= at_half.bottom());
    }

    void op_amp_offers_vendor_subcircuits_from_the_models_folder()
    {
        const QString folder = dir_.filePath(QStringLiteral("subckt-models"));
        QVERIFY(QDir().mkpath(folder));
        QFile file(folder + QStringLiteral("/amps.lib"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("* MYAMP: a test op-amp\n.SUBCKT MYAMP 1 2 3 4 5\nE1 5 0 1 2 1E5\nR1 3 4 1MEG\n.ENDS\n"
                   ".SUBCKT TWO 1 2\nR1 1 2 1k\n.ENDS\n");
        file.close();
        qputenv("SIMNODUS_MODELS_DIR", folder.toUtf8());
        const model::Id u = place("opamp", {0, 0});
        window_->scene()->select_ids({u});
        auto* box = window_->properties()->findChild<QComboBox*>(QStringLiteral("parameter_model"));
        QVERIFY(box);
        QCOMPARE(box->currentText(), QStringLiteral("Behavioral"));
        QVERIFY(window_->properties()->findChild<QPushButton*>(QStringLiteral("modelPins")) == nullptr);
        const int amp = box->findText(QStringLiteral("MYAMP"));
        QVERIFY(amp >= 0);
        QVERIFY(box->findText(QStringLiteral("TWO")) < 0); // two ports do not fit an op-amp
        QVERIFY(box->itemData(amp, Qt::ToolTipRole).toString().contains(QStringLiteral("ports 1 2 3 4 5")));
        emit box->activated(amp);
        const auto* c = doc().schematic().component(u);
        QCOMPARE(c->parameters.at("model"), std::string("MYAMP"));
        QVERIFY(c->models.at("model").find(".SUBCKT MYAMP") != std::string::npos);
        // Now a subcircuit: its pins can be assigned.
        QTRY_VERIFY(window_->properties()->findChild<QPushButton*>(QStringLiteral("modelPins")) != nullptr);
        qunsetenv("SIMNODUS_MODELS_DIR");
    }

    void model_list_offers_built_in_and_folder_models()
    {
        // A models folder with a user's NPN (and a line that is not a model).
        const QString folder = dir_.filePath(QStringLiteral("models"));
        QVERIFY(QDir().mkpath(folder));
        QFile file(folder + QStringLiteral("/mine.lib"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("* MY-NPN: a test transistor\n.model MY-NPN NPN(BF=50)\nR1 1 2 1k\n"
                   ".model ODD NPN(BF=80 FOO=2)\n.subckt AMP 1 2\n.ends\n");
        file.close();
        qputenv("SIMNODUS_MODELS_DIR", folder.toUtf8());
        const model::Id q = place("npn", {0, 0});
        window_->scene()->select_ids({q});
        auto* box = window_->properties()->findChild<QComboBox*>(QStringLiteral("parameter_model"));
        QVERIFY(box);
        QCOMPARE(box->currentText(), QStringLiteral("Generic"));
        QVERIFY(box->findText(QStringLiteral("2N2222A")) >= 0);
        QVERIFY(box->findText(QStringLiteral("1N4148")) < 0); // diodes are not offered for an NPN
        const int mine = box->findText(QStringLiteral("MY-NPN"));
        QVERIFY(mine >= 0);
        QVERIFY(box->itemData(mine, Qt::ToolTipRole).toString().contains(QStringLiteral("mine.lib")));
        QVERIFY(box->findText(QStringLiteral("ODD")) >= 0); // kept, without FOO
        // What was left out or skipped is in the Messages panel, once per read.
        QCOMPARE(window_->messages()->warning_count(), 1);
        const auto& issues = user_model_issues();
        QCOMPARE(static_cast<int>(issues.size()), 1);
        QCOMPARE(issues[0], QStringLiteral("models/mine.lib, line 4, ODD: left out FOO=2 (not a NPN parameter)"));
        QVERIFY(box->findText(QStringLiteral("AMP")) < 0); // a two-pin subcircuit does not fit an NPN
        emit box->activated(mine);
        const auto* c = doc().schematic().component(q);
        QCOMPARE(c->parameters.at("model"), std::string("MY-NPN"));
        QCOMPARE(c->models.at("model"), std::string(".model MY-NPN NPN(BF=50)"));
        // Back to a built-in model: nothing is kept in the component.
        box = window_->properties()->findChild<QComboBox*>(QStringLiteral("parameter_model"));
        emit box->activated(box->findText(QStringLiteral("2N3904")));
        QVERIFY(doc().schematic().component(q)->models.empty());
        qunsetenv("SIMNODUS_MODELS_DIR");
    }

    void text_notes_show_move_and_edit_in_the_properties_panel()
    {
        model::Id note = model::no_id;
        doc().apply(editing::add_note(doc().id_source(), {4, 4}, "Close SW1.\nThen watch the LED.", &note));
        QVERIFY(window_->scene()->item_of(note));
        // Clicking the text selects the note; dragging it moves it on the grid.
        const QPoint start = at({6, 5});
        QCOMPARE(window_->scene()->element_at(view()->mapToScene(start)), note);
        QTest::mousePress(view()->viewport(), Qt::LeftButton, Qt::NoModifier, start);
        move_to({9, 7}, Qt::LeftButton);
        QTest::mouseRelease(view()->viewport(), Qt::LeftButton, Qt::NoModifier, at({9, 7}));
        QCOMPARE(doc().schematic().note(note)->position, (model::Point{7, 6}));
        window_->scene()->select_ids({note});
        auto* text = window_->properties()->findChild<QPlainTextEdit*>(QStringLiteral("noteText"));
        QVERIFY(text);
        QCOMPARE(text->toPlainText(), QStringLiteral("Close SW1.\nThen watch the LED."));
        text->setPlainText(QStringLiteral("Press the button."));
        auto* apply = window_->properties()->findChild<QPushButton*>(QStringLiteral("noteApply"));
        QVERIFY(apply);
        apply->click();
        QCOMPARE(doc().schematic().note(note)->text, std::string("Press the button."));
        doc().undo_stack()->undo();
        QCOMPARE(doc().schematic().note(note)->text, std::string("Close SW1.\nThen watch the LED."));
    }

    void leaving_a_value_field_by_clicking_the_schematic_applies_it()
    {
        // Owner report 2026-10-14: the program closed while changing a resistor
        // value. Leaving the field applies the value; that used to rebuild the
        // form and delete the field inside its own focus-out handler.
        const model::Id r1 = place("resistor", {0, 0});
        const model::Id r2 = place("resistor", {20, 0});
        window_->scene()->select_ids({r1});
        QPointer<QLineEdit> edit = window_->properties()->findChild<QLineEdit*>(QStringLiteral("parameter_R"));
        QVERIFY(edit);
        edit->selectAll();
        QTest::keyClicks(edit, QStringLiteral("2k2"));
        view()->setFocus(); // focus is elsewhere, as after a click on the schematic
        QFocusEvent focus_out(QEvent::FocusOut, Qt::MouseFocusReason);
        QApplication::sendEvent(edit, &focus_out);
        QCOMPARE(doc().schematic().component(r1)->parameters.at("R"), std::string("2k2"));
        QTest::mouseClick(view()->viewport(), Qt::LeftButton, {}, at({20, 0}));
        QCoreApplication::processEvents();
        QCOMPARE(window_->scene()->selected_ids(), (std::set<model::Id>{r2}));
        QVERIFY(edit.isNull() || edit->parent() == nullptr); // old field detached, deleted later
        auto* fresh = window_->properties()->findChild<QLineEdit*>(QStringLiteral("parameter_R"));
        QVERIFY(fresh);
        QCOMPARE(fresh->text(), QStringLiteral("1k")); // r2's value
    }

    void choosing_a_value_from_a_list_applies_it()
    {
        const model::Id led = place("led", {0, 0});
        window_->scene()->select_ids({led});
        auto* box = window_->properties()->findChild<QComboBox*>(QStringLiteral("parameter_color"));
        QVERIFY(box);
        box->setCurrentIndex(box->findData(QStringLiteral("blue")));
        emit box->activated(box->currentIndex());
        QCoreApplication::processEvents();
        QCOMPARE(doc().schematic().component(led)->parameters.at("color"), std::string("blue"));
        box = window_->properties()->findChild<QComboBox*>(QStringLiteral("parameter_color"));
        QVERIFY(box);
        QCOMPARE(box->currentData().toString(), QStringLiteral("blue"));
    }

    void copy_paste_rotate_and_delete()
    {
        const model::Id r = place("capacitor", {0, 0});
        window_->scene()->select_ids({r});
        view()->rotate();
        QCOMPARE(doc().schematic().component(r)->orientation.rotation, 90);
        view()->copy_selection();
        view()->paste();
        QCOMPARE(doc().schematic().components().size(), std::size_t{2});
        QCOMPARE(doc().schematic().components()[1].designator, std::string("C2"));
        window_->scene()->select_ids({r});
        view()->delete_selection();
        QCOMPARE(doc().schematic().components().size(), std::size_t{1});
    }

    void save_and_open_round_trip()
    {
        const model::Id r = place("resistor", {0, 0});
        label(r, "1", "IN");
        const QString path = dir_.filePath(QStringLiteral("round.snx"));
        QVERIFY(window_->save_to(path));
        QVERIFY(!window_->isWindowModified());
        QVERIFY(window_->windowTitle().startsWith(QStringLiteral("round.snx")));
        const model::Schematic saved = doc().schematic();
        window_->new_file();
        QVERIFY(doc().schematic().empty());
        QVERIFY(window_->open_file(path));
        QVERIFY(doc().schematic() == saved);
        QVERIFY(!window_->open_file(dir_.filePath(QStringLiteral("missing.snx"))));
        QVERIFY(window_->messages()->error_count() > 0);
    }

    void logic_cursors_are_dragged_like_the_scope_cursors()
    {
        LogicWidget logic;
        logic.resize(600, 120);
        logic.set_lanes({{QStringLiteral("CLK"), Qt::blue, false, {{0.2, true}, {0.4, false}, {0.6, true}}, false, {}}});
        logic.set_window(0.0, 1.0);
        logic.set_cursors(true, 0.3, 0.7);
        logic.show();
        QVERIFY(QTest::qWaitForWindowExposed(&logic));
        std::vector<std::pair<int, double>> moved;
        connect(&logic, &LogicWidget::cursor_moved, this, [&moved](int i, double t) { moved.push_back({i, t}); });
        // The plot starts after the 96-pixel lane names and ends 8 pixels before the edge.
        const double width = 600 - 96 - 8;
        const QPoint a(static_cast<int>(96 + 0.3 * width), 40);
        const QPoint target(static_cast<int>(96 + 0.5 * width), 40);
        QTest::mousePress(&logic, Qt::LeftButton, {}, a);
        QMouseEvent move(QEvent::MouseMove, QPointF(target), logic.mapToGlobal(QPointF(target)), Qt::NoButton,
            Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&logic, &move);
        QTest::mouseRelease(&logic, Qt::LeftButton, {}, target);
        QVERIFY(!moved.empty());
        QCOMPARE(moved.back().first, 0);
        QVERIFY(std::abs(moved.back().second - 0.5) < 0.01);
    }

    void logic_axis_labels_differ_late_in_a_run()
    {
        // A 1 ms window two seconds into a run read "2s 2s 2s 2s 2s 2s".
        LogicWidget logic;
        logic.resize(700, 120);
        logic.set_lanes({{QStringLiteral("PA0"), Qt::blue, false, {{2.0004, true}}, false, {}}});
        logic.set_window(2.0, 2.001);
        const QStringList labels = logic.axis_labels();
        QCOMPARE(labels.size(), 6);
        QCOMPARE(QSet<QString>(labels.begin(), labels.end()).size(), labels.size());
        QVERIFY(labels.front().startsWith(QStringLiteral("2s")) || labels.front().startsWith(QStringLiteral("2.000")));
        QCOMPARE(labels.at(3), QStringLiteral("2.0006s"));
        // A narrow widget labels fewer grid lines rather than overlapping them.
        logic.resize(330, 120);
        logic.set_window(125.0, 125.00001);
        const QStringList narrow = logic.axis_labels();
        QVERIFY(narrow.size() < 6);
        QCOMPARE(QSet<QString>(narrow.begin(), narrow.end()).size(), narrow.size());
    }

    void model_folders_are_chosen_and_all_read()
    {
        QTemporaryDir one;
        QTemporaryDir two;
        auto write = [](const QString& path, const char* text) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(text);
        };
        write(one.filePath(QStringLiteral("a.lib")), ".model FOLDER-ONE NPN(BF=50)\n");
        write(two.filePath(QStringLiteral("b.lib")), ".model FOLDER-TWO NPN(BF=80)\n");
        window_->set_model_folders({one.path(), two.path()});
        QCOMPARE(user_models_folders(), (QStringList{one.path(), two.path()}));
        QCOMPARE(settings_->value(QStringLiteral("models/folders")).toStringList(), (QStringList{one.path(), two.path()}));
        QStringList names;
        for (const auto& m : user_models()) {
            names << QString::fromStdString(m.model.name);
        }
        QVERIFY(names.contains(QStringLiteral("FOLDER-ONE")));
        QVERIFY(names.contains(QStringLiteral("FOLDER-TWO")));
        window_->set_model_folders({});
        QCOMPARE(user_models_folders(), QStringList{default_models_folder()});
        QVERIFY(!settings_->contains(QStringLiteral("models/folders")));
    }

    void blocks_are_placed_from_files_opened_and_updated()
    {
        // A block file: IN -R1- OUT, with two ports (PRJ-06).
        model::Schematic circuit;
        model::Id r = model::no_id;
        model::Id in = model::no_id;
        model::Id out = model::no_id;
        editing::add_component(circuit, *window_->library().find("resistor"), {0, 0}, {}, &r).apply(circuit);
        editing::add_component(circuit, *window_->library().find("port"), {-10, 0}, {}, &in).apply(circuit);
        editing::add_component(circuit, *window_->library().find("port"), {10, 0}, {}, &out).apply(circuit);
        editing::set_parameter(circuit, out, "name", "OUT").apply(circuit);
        editing::set_parameter(circuit, out, "side", "right").apply(circuit);
        const QString block_file = dir_.filePath(QStringLiteral("Stage.snx"));
        QVERIFY(io::save_project(circuit, block_file.toStdWString()).ok);
        const QString project = dir_.filePath(QStringLiteral("uses_block.snx"));
        QVERIFY(window_->save_to(project));

        QString error;
        QCOMPARE(window_->add_block_file(block_file, error), QStringLiteral("block:Stage"));
        const auto* d = doc().library().find("block:Stage");
        QVERIFY(d);
        QCOMPARE(d->pins.size(), std::size_t{2});
        QCOMPARE(doc().schematic().block("Stage")->source, std::string("Stage.snx"));
        // The parts tree lists the project's block.
        bool listed = false;
        for (QTreeWidgetItemIterator it(window_->components()->tree()); *it; ++it) {
            listed = listed || (*it)->data(0, Qt::UserRole).toString() == QStringLiteral("block:Stage");
        }
        QVERIFY(listed);
        // A project cannot hold itself.
        QVERIFY(window_->add_block_file(project, error).isEmpty());
        QVERIFY(!error.isEmpty());

        model::Id u1 = model::no_id;
        doc().apply(editing::add_component(doc().id_source(), *d, {20, 20}, {}, &u1));
        QCOMPARE(doc().schematic().component(u1)->designator, std::string("U1"));
        window_->scene()->select_ids({u1});
        QTRY_VERIFY(window_->properties()->findChild<QPushButton*>(QStringLiteral("updateBlock")));

        // The file changes: Update copies it into the project, and undo takes it back.
        editing::set_parameter(circuit, r, "R", "2k2").apply(circuit);
        QVERIFY(io::save_project(circuit, block_file.toStdWString()).ok);
        QCOMPARE(window_->changed_block_files(), QStringList{QStringLiteral("Stage")});
        window_->properties()->findChild<QPushButton*>(QStringLiteral("updateBlock"))->click();
        QVERIFY(window_->changed_block_files().isEmpty());
        QCOMPARE(doc().schematic().block("Stage")->schematic->component(r)->parameters.at("R"), std::string("2k2"));
        doc().undo_stack()->undo();
        QCOMPARE(window_->changed_block_files(), QStringList{QStringLiteral("Stage")});
        doc().undo_stack()->redo();

        // Saved and opened again, the block is still there; then a double-click opens its file.
        QVERIFY(window_->save_to(project));
        QVERIFY(window_->open_file(project));
        QVERIFY(doc().library().find("block:Stage"));
        QVERIFY(netlist::build_connectivity(doc().schematic(), doc().library()).pin_net.count({u1, "OUT"}));
        QTest::mouseDClick(view()->viewport(), Qt::LeftButton, {}, at({20, 20}));
        QCOMPARE(QFileInfo(doc().file_path()), QFileInfo(block_file));
    }

    void unsaved_work_is_recovered_after_a_crash()
    {
        place("resistor", {0, 0});
        place("capacitor", {10, 0});
        QVERIFY(window_->write_recovery());
        const QString recovery = window_->recovery_file();
        QVERIFY(QFileInfo::exists(recovery));
        const model::Schematic before = doc().schematic();
        delete window_; // like a crash: no close event, the recovery file stays
        window_ = nullptr;
        QVERIFY(QFileInfo::exists(recovery));
        window_ = new MainWindow(*settings_);
        window_->set_confirm_discard(true);
        QVERIFY(window_->check_recovery(true));
        QCOMPARE(doc().schematic().components(), before.components());
        QVERIFY(doc().file_path().isEmpty()); // restored as an untitled copy
        window_->close();                      // clean exit removes it
        QVERIFY(!QFileInfo::exists(recovery));
        QVERIFY(!window_->check_recovery(true));
    }

    void prerun_check_reports_missing_ground()
    {
        place("resistor", {0, 0});
        window_->run();
        QVERIFY(!window_->run_controller()->active());
        QVERIFY(window_->messages()->error_count() > 0);
    }

    void event_engine_menu_option_runs_on_the_event_engine()
    {
        // SN-319: Simulate > Event-Driven Analog Engine (Experimental).
        if (!engine_available()) {
            QSKIP("No ngspice library configured for this build.");
        }
        if (sim::analog_engine_from_environment() == sim::AnalogEngine::Events) {
            QSKIP("SIMNODUS_ANALOG_ENGINE chooses the engine in this environment.");
        }
        auto* action = window_->findChild<QAction*>(QStringLiteral("eventEngineAction"));
        QVERIFY(action);
        QVERIFY(action->isCheckable() && action->isEnabled() && !action->isChecked());
        action->setChecked(true);
        QCOMPARE(settings_->value(QStringLiteral("simulation/eventEngine")).toBool(), true);
        {
            MainWindow second(*settings_); // an app setting, not the project's
            auto* again = second.findChild<QAction*>(QStringLiteral("eventEngineAction"));
            QVERIFY(again && again->isChecked());
        }

        const model::Id v = place("vdc", {0, 0});
        label(v, "+", "VCC");
        label(v, "-", "0");
        const model::Id r = place("resistor", {20, 0});
        label(r, "1", "VCC");
        label(r, "2", "OUT");
        const model::Id c = place("capacitor", {40, 0});
        label(c, "1", "OUT");
        label(c, "2", "0");
        const bool project_edges = doc().schematic().settings().exact_edges;
        auto* mode = window_->findChild<QLabel*>(QStringLiteral("runMode"));
        QVERIFY(mode);

        window_->run();
        QTRY_VERIFY2_WITH_TIMEOUT(window_->run_controller()->active(), qPrintable(window_->messages()->text(false)), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->status().sim_time > 0.05, 10000);
        QVERIFY(window_->run_controller()->events_engine_used());
        QVERIFY(!action->isEnabled()); // the engine is chosen before a run
        QTRY_VERIFY_WITH_TIMEOUT(mode->text().contains(QStringLiteral("event engine")), 2000);
        QVERIFY(mode->toolTip().contains(QStringLiteral("event engine")));
        QVERIFY(window_->messages()->text(false).contains(QStringLiteral("SimNodus events")));

        // The settings dialog shows exact edges on and locked, and keeps the project's value.
        {
            SimulationSettingsDialog dialog(doc().schematic().settings(), window_->run_controller()->analog_engine() == sim::AnalogEngine::Events);
            auto* edges = dialog.findChild<QCheckBox*>(QStringLiteral("exactEdges"));
            QVERIFY(edges && edges->isChecked() && !edges->isEnabled());
            auto* buttons = dialog.findChild<QDialogButtonBox*>();
            QVERIFY(buttons);
            buttons->button(QDialogButtonBox::Ok)->click();
            QCOMPARE(dialog.result(), int(QDialog::Accepted));
            QCOMPARE(dialog.settings().exact_edges, project_edges);
        }
        {
            SimulationSettingsDialog dialog(doc().schematic().settings(), false);
            auto* edges = dialog.findChild<QCheckBox*>(QStringLiteral("exactEdges"));
            QVERIFY(edges && edges->isEnabled() && edges->isChecked() == project_edges);
        }

        window_->stop();
        QVERIFY(!window_->run_controller()->active());
        QVERIFY(action->isEnabled());
        action->setChecked(false);
        QCOMPARE(settings_->value(QStringLiteral("simulation/eventEngine")).toBool(), false);
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->status().sim_time > 0.05, 10000);
        QVERIFY(!window_->run_controller()->events_engine_used());
        QTRY_VERIFY_WITH_TIMEOUT(mode->text().contains(QStringLiteral("approximate timing")), 2000);
        window_->stop();
    }

    void interactive_run_button_lights_the_led()
    {
        if (!engine_available()) {
            QSKIP("No ngspice library configured for this build.");
        }
        const model::Id v = place("vdc", {0, 0});
        label(v, "+", "VCC");
        label(v, "-", "0");
        const model::Id button = place("button_no", {20, 0});
        label(button, "1", "VCC");
        label(button, "2", "A");
        const model::Id r = place("resistor", {40, 0});
        doc().apply(editing::set_parameter(doc().schematic(), r, "R", "330"));
        label(r, "1", "A");
        label(r, "2", "K");
        const model::Id led = place("led", {60, 0});
        label(led, "A", "K");
        label(led, "K", "0");
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        QTest::qWait(300);
        QVERIFY(window_->scene()->live().glow.count(led));
        QVERIFY(window_->scene()->live().glow.at(led).level < 1e-4); // button released: dark
        window_->run_controller()->set_control(button, 1.0);
        QTRY_VERIFY_WITH_TIMEOUT(window_->scene()->live().glow.at(led).level > 0.5, 5000);
        // Structural edits are refused while running unless the run is stopped.
        window_->run_controller()->set_control(button, 0.0);
        QTRY_VERIFY_WITH_TIMEOUT(window_->scene()->live().glow.at(led).level < 1e-4, 5000);
        const auto status = window_->run_controller()->status();
        QVERIFY(status.sim_time > 0.2);
        window_->stop();
        QVERIFY(!window_->run_controller()->active());
    }

    void engine_crash_fails_the_run_and_the_editor_keeps_working()
    {
        // SIM-08 (SN-151): the run happens in the engine process; when that process
        // dies, the run fails with a message and the editor and its document stay.
        if (!engine_available()) {
            QSKIP("No ngspice library configured for this build.");
        }
        const model::Id v = place("vdc", {0, 0});
        label(v, "+", "VCC");
        label(v, "-", "0");
        const model::Id r = place("resistor", {20, 0});
        label(r, "1", "VCC");
        label(r, "2", "0");
        const model::Schematic before = doc().schematic();
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        const qint64 pid = window_->run_controller()->engine_process_id();
        QVERIFY(pid > 0);
        QVERIFY(pid != QCoreApplication::applicationPid());
        const int errors = window_->messages()->error_count();
#ifdef Q_OS_WIN
        QProcess::execute(QStringLiteral("taskkill"), {QStringLiteral("/F"), QStringLiteral("/PID"), QString::number(pid)});
#else
        QProcess::execute(QStringLiteral("kill"), {QStringLiteral("-9"), QString::number(pid)});
#endif
        QTRY_COMPARE_WITH_TIMEOUT(window_->run_controller()->state(), sim::RunState::Failed, 5000);
        // The message follows at the next live refresh.
        QTRY_VERIFY_WITH_TIMEOUT(window_->messages()->error_count() > errors, 2000);
        QVERIFY(QString::fromStdString(window_->run_controller()->status().message).contains(QStringLiteral("engine")));
        QCOMPARE(doc().schematic().components(), before.components());
        // The next run starts a new engine.
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        QVERIFY(window_->run_controller()->engine_process_id() > 0);
        QVERIFY(window_->run_controller()->engine_process_id() != pid);
        window_->stop();
        QVERIFY(!window_->run_controller()->active());
    }

    void scope_zero_marker_drag_holds_in_a_live_run()
    {
        // Owner's report (2026-10-18): dragging the selected channel's 0 V marker in a
        // live run snapped back. The offset must stay where the drag left it.
        if (!engine_available()) {
            QSKIP("No ngspice library configured for this build.");
        }
        const model::Id v = place("vpulse", {0, 0});
        label(v, "+", "IN");
        label(v, "-", "0");
        const model::Id r = place("resistor", {20, 0});
        label(r, "1", "IN");
        label(r, "2", "OUT");
        const model::Id c = place("capacitor", {40, 0});
        label(c, "1", "OUT");
        label(c, "2", "0");
        for (const model::Id item : {v, c}) {
            model::Probe probe;
            probe.target = {item, item == v ? "+" : "1", {}};
            doc().apply(editing::add_probe(doc().id_source(), probe));
        }
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        window_->show_analyzer();
        auto* analyzer = window_->analyzer();
        auto* scope = analyzer->scope();
        scope->resize(700, 400);
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->status().sim_time > 1.5, 20000); // after the first autoscale
        QTest::qWait(300);
        scope->set_selected_trace(1);
        const QRectF plot = scope->plot_rect();
        const auto& before = scope->traces();
        QCOMPARE(before.size(), std::size_t{2});
        // Both voltages have 0 V at the same height after the autoscale (SN-233).
        QCOMPARE(before[0].offset / before[0].per_division, before[1].offset / before[1].per_division);
        const double upp = before[1].per_division * ScopeWidget::vertical_divisions / plot.height();
        const QPointF marker(plot.left() - 3, std::clamp(plot.center().y() + before[1].offset / upp, plot.top(), plot.bottom()));
        auto send = [scope](QEvent::Type type, QPointF at, Qt::MouseButtons buttons) {
            QMouseEvent event(type, at, scope->mapToGlobal(at), Qt::LeftButton, buttons, Qt::NoModifier);
            QApplication::sendEvent(scope, &event);
        };
        const double division = plot.height() / ScopeWidget::vertical_divisions;
        const double start = before[1].offset;
        send(QEvent::MouseButtonPress, marker, Qt::LeftButton);
        for (int i = 1; i <= 10; ++i) {
            send(QEvent::MouseMove, marker - QPointF(0, i * division / 5), Qt::LeftButton); // up two divisions
            QTest::qWait(30);
        }
        send(QEvent::MouseButtonRelease, marker - QPointF(0, 2 * division), Qt::NoButton);
        const double expected = start - 2 * scope->traces()[1].per_division;
        QCOMPARE(scope->traces()[1].offset, expected);
        QTest::qWait(500); // several refreshes of the live display
        QCOMPARE(scope->selected_trace(), 1);
        QVERIFY2(std::abs(scope->traces()[1].offset - expected) < 1e-9,
            qPrintable(QStringLiteral("offset %1, expected %2").arg(scope->traces()[1].offset).arg(expected)));
        window_->stop();
    }

    void chart_recorder_draws_its_record_while_running()
    {
        // SN-287: the chart on the schematic follows its record about twice a
        // second. (It stood still for tens of seconds once only parts whose
        // live state changed were painted again, SN-284.)
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/01_Analog_circuits/66_Capacitor_charge_on_a_chart_recorder.snx"), errors, warnings));
        model::Id chart = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            chart = c.type == "chart_recorder" ? c.id : chart;
        }
        QVERIFY(chart != model::no_id);
        auto* scene = window_->scene();
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->status().sim_time > 0.2, 20000);
        const QRectF where = scene->item_of(chart)->sceneBoundingRect();
        int painted = 0;
        const auto connection = connect(scene, &QGraphicsScene::changed, this, [&](const QList<QRectF>& regions) {
            for (const auto& region : regions) {
                if (region.intersects(where)) {
                    ++painted;
                    break;
                }
            }
        });
        QTest::qWait(3000);
        disconnect(connection);
        qInfo("chart painted %d times in 3 s", painted);
        QVERIFY(painted >= 4); // about six at 2 Hz
        QVERIFY(painted <= 10);
        window_->stop();
#endif
    }

    void chart_recorder_is_resized_by_its_corner()
    {
        const model::Id chart = place("chart_recorder", {0, 0});
        window_->scene()->select_ids({chart});
        // The plot starts at (4, -1) and is 30 x 18 grid units: its corner is at (34, 17).
        QCOMPARE(window_->scene()->chart_handle_at(to_scene({34, 17})), chart);
        QCOMPARE(window_->scene()->chart_handle_at(to_scene({20, 8})), model::no_id);
        QTest::mousePress(view()->viewport(), Qt::LeftButton, {}, at({34, 17}));
        move_to({44, 22}, Qt::LeftButton);
        QTest::mouseRelease(view()->viewport(), Qt::LeftButton, {}, at({44, 22}));
        const auto* c = doc().schematic().component(chart);
        QCOMPARE(c->parameters.at("width"), std::string("40"));
        QCOMPARE(c->parameters.at("height"), std::string("23"));
        QCOMPARE(c->position, (model::Point{0, 0})); // resized, not moved
        doc().undo_stack()->undo(); // one step
        QVERIFY(!doc().schematic().component(chart)->parameters.count("width")
            || doc().schematic().component(chart)->parameters.at("width") == "30");
    }

    void chart_recorder_records_a_transient_run()
    {
        if (!engine_available()) {
            QSKIP("No ngspice library configured for this build.");
        }
        const model::Id v = place("vdc", {0, 0});
        label(v, "+", "IN");
        label(v, "-", "0");
        const model::Id r = place("resistor", {20, 0});
        label(r, "1", "IN");
        label(r, "2", "OUT");
        const model::Id c = place("capacitor", {40, 0});
        doc().apply(editing::set_parameter(doc().schematic(), c, "C", "1m"));
        label(c, "1", "OUT");
        label(c, "2", "0");
        const model::Id chart = place("chart_recorder", {60, 0});
        label(chart, "CH1+", "OUT");
        label(chart, "CH1-", "0");
        doc().apply(editing::set_parameters(doc().schematic(), chart,
            {{"time_window", "5"}, {"ch1_reference", "0 0;1 3.0;2 4.2;3 4.7;4 4.85;5 4.95"}}, "Set"));
        auto settings = doc().schematic().settings();
        settings.mode = model::SimulationMode::Transient;
        settings.transient_stop = 5.0;
        settings.transient_max_step = 1e-2;
        doc().apply(editing::set_settings(doc().schematic(), settings));
        window_->run();
        QTRY_COMPARE_WITH_TIMEOUT(window_->run_controller()->state(), sim::RunState::Finished, 20000);
        // The last refresh after the end pulls the rest of the record.
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->chart_records().at(chart)[0].end_time() > 4.9, 5000);
        const auto& records = window_->run_controller()->chart_records().at(chart);
        QCOMPARE(records.size(), std::size_t{2});
        QVERIFY(window_->run_controller()->chart_channel_on(chart, 0));
        QVERIFY(!window_->run_controller()->chart_channel_on(chart, 1)); // CH2 left open
        QVERIFY(records[1].empty());
        QVERIFY(std::abs(records[0].latest()->value - 5.0 * (1 - std::exp(-5.0))) < 0.05); // tau = 1 s
        QVERIFY(records[0].buckets().size() > 50);
        // The record stays after the run for the chart and its export.
        window_->stop();
        QVERIFY(!window_->run_controller()->chart_records().at(chart)[0].empty());
        const auto* part = doc().schematic().component(chart);
        const QImage image = render_chart(*window_->library().find("chart_recorder"), *part, &records);
        QCOMPARE(image.size(), QSize(600, 360)); // 30 x 18 grid units at twice 100 %
        if (const QString out = qEnvironmentVariable("SIMNODUS_CHART_PNG"); !out.isEmpty()) {
            image.save(out); // for a look at the chart and at the schematic
            const QRectF area = window_->scene()->itemsBoundingRect().adjusted(-10, -10, 10, 10);
            QImage scene_image((area.size() * 1.5).toSize(), QImage::Format_ARGB32_Premultiplied);
            scene_image.fill(Qt::white);
            QPainter painter(&scene_image);
            window_->scene()->render(&painter, QRectF(), area);
            painter.end();
            scene_image.save(QString(out).replace(QStringLiteral(".png"), QStringLiteral("-scene.png")));
        }
        const std::string csv = sim::chart_csv(records, {"CH1 (V)", "CH2 (V)"});
        QVERIFY(csv.rfind("time (s),CH1 (V),CH2 (V)\n", 0) == 0);
    }

    void transient_run_opens_the_record_in_the_analyzer()
    {
        if (!engine_available()) {
            QSKIP("No ngspice library configured for this build.");
        }
        const model::Id v = place("vdc", {0, 0});
        label(v, "+", "IN");
        label(v, "-", "0");
        const model::Id r = place("resistor", {20, 0});
        label(r, "1", "IN");
        label(r, "2", "OUT");
        const model::Id c = place("capacitor", {40, 0});
        doc().apply(editing::set_parameter(doc().schematic(), c, "C", "1u"));
        label(c, "1", "OUT");
        label(c, "2", "0");
        model::Probe probe;
        probe.target = {c, "1", {}};
        doc().apply(editing::add_probe(doc().id_source(), probe));
        auto settings = doc().schematic().settings();
        settings.mode = model::SimulationMode::Transient;
        settings.transient_stop = 5e-3;
        settings.transient_max_step = 1e-6;
        doc().apply(editing::set_settings(doc().schematic(), settings));
        window_->run();
        QTRY_COMPARE_WITH_TIMEOUT(window_->run_controller()->state(), sim::RunState::Finished, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(window_->analyzer()->isVisible(), 2000);
        const auto& channels = window_->run_controller()->channels();
        QCOMPARE(channels.size(), std::size_t{1});
        QCOMPARE(channels[0].name, QStringLiteral("V(OUT)"));
        window_->analyzer()->refresh();
        const auto& traces = window_->analyzer()->scope()->traces();
        QCOMPARE(traces.size(), std::size_t{1});
        // The plot holds a thinned copy (a few points per pixel); the record keeps every step.
        QVERIFY(traces[0].samples.size() > 100);
        QVERIFY(window_->run_controller()->transient_result().time.size() > 1000);
        QVERIFY(std::abs(traces[0].samples.back().value - 5.0 * (1 - std::exp(-5.0))) < 0.05);
        QVERIFY(window_->analyzer()->measurement_row()->text().contains(QStringLiteral("max")));
        const QString csv = dir_.filePath(QStringLiteral("out.csv"));
        QString error;
        QVERIFY2(window_->analyzer()->export_csv(csv, error), qPrintable(error));
        QVERIFY(QFileInfo(csv).size() > 1000);
        QFile exported(csv);
        QVERIFY(exported.open(QIODevice::ReadOnly | QIODevice::Text));
        QVERIFY(exported.readLine().startsWith("# SimNodus")); // how the data was computed (SIM-09)
        QVERIFY(exported.readLine().startsWith("time_s,V(OUT)_V"));
    }

    void shift_register_example_lights_its_leds_in_turn()
    {
        // SN-203: a 74HC595 on the board's pins, run in the engine process.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/03_Blue_Pill_STM32F103/25_Shift_register_74HC595.snx"), errors, warnings));
        std::map<std::string, model::Id> leds;
        for (const auto& c : doc().schematic().components()) {
            if (c.type == "led") {
                leds[c.designator] = c.id;
            }
        }
        QCOMPARE(leds.size(), std::size_t{8});
        const int before = window_->messages()->warning_count();
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        auto glow = [&](const char* designator) {
            const auto& live = window_->scene()->live().glow;
            const auto it = live.find(leds.at(designator));
            return it == live.end() ? 0.0 : it->second.level;
        };
        // The light runs from Q0 (LED1) to Q1 (LED2), 100 ms per step.
        QTRY_VERIFY_WITH_TIMEOUT(glow("LED1") > 0.1 && glow("LED2") < 0.01, 10000);
        QTRY_VERIFY_WITH_TIMEOUT(glow("LED2") > 0.1 && glow("LED1") < 0.01, 10000);
        QCOMPARE(window_->messages()->warning_count(), before);
        bool lane = false;
        for (const auto& l : window_->run_controller()->logic_lanes()) {
            lane = lane || l.title == QStringLiteral("U2.Q0");
        }
        QVERIFY(lane);
        window_->stop();
#endif
    }

    void led_matrix_example_shows_a_heart_through_spi()
    {
        // SN-204: SPI1 and a MAX7219 scanning an 8x8 matrix; the glow is averaged as the eye does.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/03_Blue_Pill_STM32F103/26_LED_matrix_MAX7219_SPI.snx"), errors, warnings));
        model::Id matrix = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            matrix = c.type == "led_matrix_8x8" ? c.id : matrix;
        }
        QVERIFY(matrix != model::no_id);
        const int before = window_->messages()->warning_count();
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        const std::uint8_t heart[8] = {0x00, 0x66, 0xFF, 0xFF, 0xFF, 0x7E, 0x3C, 0x18};
        // The heart shows for the first second; its LEDs glow, the others stay dark.
        auto heart_shown = [&] {
            const auto& lights = window_->scene()->live().lights;
            const auto it = lights.find(matrix);
            if (it == lights.end() || it->second.levels.size() != 64) {
                return false;
            }
            double dimmest_lit = 1e9;
            double brightest_dark = 0;
            for (int r = 0; r < 8; ++r) {
                for (int c = 0; c < 8; ++c) {
                    const double level = it->second.levels[static_cast<std::size_t>(r * 8 + c)];
                    if ((heart[r] >> (7 - c)) & 1u) {
                        dimmest_lit = std::min(dimmest_lit, level);
                    } else {
                        brightest_dark = std::max(brightest_dark, level);
                    }
                }
            }
            return dimmest_lit > 0.002 && dimmest_lit > 10 * brightest_dark;
        };
        QTRY_VERIFY_WITH_TIMEOUT(heart_shown(), 40000); // CI runners are slower than real time here
        // Already in the first picture, at the lowest intensity (rows went missing there before 2026-10-20).
        QVERIFY(window_->run_controller()->status().sim_time < 1.0);
        // One warning: the MAX7219 on 5 V wants 3.5 V as a high input, the Blue Pill gives 3.3 V.
        QCOMPARE(window_->messages()->warning_count(), before + 1);
        window_->stop();
#endif
    }

    void digital_led_matrix_lights_the_dots_its_chip_reads()
    {
        // SN-303: example 69's MAX7219 scans a digital matrix; the dots light from the
        // levels its chip reads, with no LEDs in the circuit and no logic lanes of its own.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/07_STM32F407/69_STM32F407_SPI_I2C_DMA.snx"), errors, warnings));
        model::Id matrix = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            matrix = c.type == "led_matrix_8x8_digital" ? c.id : matrix;
        }
        QVERIFY(matrix != model::no_id);
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        const std::uint8_t smiley[7] = {0x3C, 0x42, 0xA5, 0x81, 0xA5, 0x99, 0x42}; // the last row counts
        auto smiley_shown = [&] {
            const auto& lights = window_->scene()->live().lights;
            const auto it = lights.find(matrix);
            if (it == lights.end() || it->second.levels.size() != 64) {
                return false;
            }
            for (int r = 0; r < 7; ++r) {
                for (int c = 0; c < 8; ++c) {
                    const bool lit = ((smiley[r] >> (7 - c)) & 1u) != 0;
                    if (it->second.levels[static_cast<std::size_t>(r * 8 + c)] != (lit ? 1.0 : 0.0)) {
                        return false;
                    }
                }
            }
            return true;
        };
        QTRY_VERIFY_WITH_TIMEOUT(smiley_shown(), 40000);
        for (const auto& lane : window_->run_controller()->logic_lanes()) {
            QVERIFY(!lane.title.startsWith(QStringLiteral("DS1.")));
        }
        window_->stop();
#endif
    }

    void lcd_example_shows_its_text_on_the_schematic()
    {
        // SN-206: an HD44780 behind a PCF8574 on I2C; the text reaches the canvas from the engine process.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/03_Blue_Pill_STM32F103/28_LCD_16x2_I2C_backpack.snx"), errors, warnings));
        model::Id lcd = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            lcd = c.type == "lcd_hd44780" ? c.id : lcd;
        }
        QVERIFY(lcd != model::no_id);
        const int before = window_->messages()->warning_count();
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        auto shown = [&] {
            const auto& texts = window_->scene()->live().texts;
            const auto it = texts.find(lcd);
            return it != texts.end() && it->second.startsWith(QStringLiteral("Hello, SimNodus!\nSeconds:"));
        };
        QTRY_VERIFY_WITH_TIMEOUT(shown(), 15000);
        QCOMPARE(window_->messages()->warning_count(), before);
        window_->scene()->update(); // paints the screen with its text
        QTest::qWait(50);
        window_->stop();
#endif
    }

    void temperature_changes_while_running()
    {
        // SN-207: the LM75's temperature is a live parameter; the firmware reports the new value.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/03_Blue_Pill_STM32F103/27_I2C_EEPROM_sensor_expander.snx"), errors, warnings));
        model::Id sensor = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            sensor = c.type == "lm75" ? c.id : sensor;
        }
        QVERIFY(sensor != model::no_id);
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        auto uart_text = [&] {
            std::string text;
            for (const auto& port : window_->run_controller()->uart_ports()) {
                std::string bytes;
                window_->run_controller()->uart_received(port, 0, bytes);
                text += bytes;
            }
            return text;
        };
        QTRY_VERIFY_WITH_TIMEOUT(uart_text().find("Temperature: 23.5 C") != std::string::npos, 20000);
        doc().apply(editing::set_parameter(doc().schematic(), sensor, "temperature", "31"));
        QTRY_VERIFY_WITH_TIMEOUT(uart_text().find("Temperature: 31.0 C") != std::string::npos, 20000);
        QVERIFY(window_->run_controller()->active()); // no restart
        window_->stop();
#endif
    }

    void adjustable_sources_turn_while_running()
    {
        // SN-209: example 29; V1 and I1 are turned like potentiometers, E1 and F1 follow.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/01_Analog_circuits/29_Adjustable_and_controlled_sources.snx"), errors, warnings));
        std::map<std::string, model::Id> ids;
        for (const auto& c : doc().schematic().components()) {
            ids[c.designator] = c.id;
        }
        const int before = window_->messages()->warning_count();
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        auto readout = [&](const char* designator) {
            const auto& r = window_->scene()->live().readouts;
            const auto it = r.find(ids[designator]);
            return it == r.end() ? QString() : it->second;
        };
        // 40 % of 0-5 V is 2 V; E1 doubles it. I1 at 50 % of 20 mA, F1 x5.
        QTRY_COMPARE_WITH_TIMEOUT(readout("VM1"), QStringLiteral("4V"), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(readout("AM1"), QStringLiteral("50mA"), 10000);
        QVERIFY(window_->scene()->live().glow.count(ids["LED1"]));
        window_->run_controller()->set_control(ids["V1"], 1.0);
        window_->run_controller()->set_control(ids["I1"], 0.1);
        QTRY_COMPARE_WITH_TIMEOUT(readout("VM1"), QStringLiteral("10V"), 10000);
        QTRY_COMPARE_WITH_TIMEOUT(readout("AM1"), QStringLiteral("10mA"), 10000);
        // A selected wire shows its net's voltage among the live values.
        const model::Id wire = doc().schematic().wires().front().id;
        QVERIFY(window_->run_controller()->live_text({wire}).startsWith(QStringLiteral("V(")));
        QCOMPARE(window_->messages()->warning_count(), before);
        window_->stop();
#endif
    }

    void solar_panel_live_values_give_its_current()
    {
        // SN-279 (owner's report of 2026-11-09): the % MPP readout was shown as
        // the current ("I = 100A"); the library's live values give the real one.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        const model::Id pv = place("solar_10w_12v", {0, 0}); // + at (0,-4), - at (0,4)
        place("resistor", {10, 0});                          // 1k: pins at (10,-3) and (10,3)
        place("ground", {0, 6});
        doc().apply(editing::add_wire(doc().id_source(), {{0, -4}, {0, -6}, {10, -6}, {10, -3}}));
        doc().apply(editing::add_wire(doc().id_source(), {{0, 4}, {0, 6}, {10, 6}, {10, 3}}));
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        auto value = [&](const QString& label) {
            for (const QString& line : window_->run_controller()->live_text({pv}).split(QLatin1Char('\n'))) {
                if (line.startsWith(label + QStringLiteral(" = "))) {
                    return line.mid(label.size() + 3);
                }
            }
            return QString();
        };
        QTRY_VERIFY_WITH_TIMEOUT(!value(QStringLiteral("I")).isEmpty(), 10000);
        // About 21 V into 1 kOhm: some 21 mA, not the 100 of the readout.
        const auto current = model::parse_engineering(value(QStringLiteral("I")).toStdString(), "A");
        QVERIFY2(current && *current > 0.015 && *current < 0.025, qPrintable(value(QStringLiteral("I"))));
        QVERIFY(!value(QStringLiteral("P")).isEmpty());
        QCOMPARE(value(QStringLiteral("Irradiance")), QString::fromUtf8("1kW/m²"));
        window_->run_controller()->set_control(pv, 0.5);
        QTRY_COMPARE_WITH_TIMEOUT(value(QStringLiteral("Irradiance")), QString::fromUtf8("600W/m²"), 10000);
        window_->stop();
#endif
    }

    void keypad_key_clicked_reaches_the_firmware()
    {
        // SN-210: example 30; holding the mouse on key "5" of the keypad, the Blue Pill reports it.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/03_Blue_Pill_STM32F103/30_Keypad_4x4_scanned_by_Blue_Pill.snx"), errors, warnings));
        model::Id keypad = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            keypad = c.type == "keypad_4x4" ? c.id : keypad;
        }
        QVERIFY(keypad != model::no_id);
        const auto* definition = doc().library().find("keypad_4x4");
        QVERIFY(definition && definition->interactive && definition->interactive->keys.size() == 16);
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        auto uart_text = [&] {
            std::string text;
            for (const auto& port : window_->run_controller()->uart_ports()) {
                std::string bytes;
                window_->run_controller()->uart_received(port, 0, bytes);
                text += bytes;
            }
            return text;
        };
        QTRY_VERIFY_WITH_TIMEOUT(uart_text().find("Keypad ready") != std::string::npos, 20000);
        // The middle of key "5" (the sixth key) on screen.
        const auto& key = definition->interactive->keys[5];
        view()->centerOn(window_->scene()->item_of(keypad));
        const QPointF local((key[0] + key[2] / 2) * scene_grid, (key[1] + key[3] / 2) * scene_grid);
        const QPoint on_view = view()->mapFromScene(window_->scene()->item_of(keypad)->mapToScene(local));
        QTest::mousePress(view()->viewport(), Qt::LeftButton, Qt::NoModifier, on_view);
        QTRY_COMPARE(window_->scene()->live().controls.at(keypad), 6.0);
        QTRY_VERIFY_WITH_TIMEOUT(uart_text().find("Key: 5") != std::string::npos, 20000);
        QTest::mouseRelease(view()->viewport(), Qt::LeftButton, Qt::NoModifier, on_view);
        QTRY_COMPARE(window_->scene()->live().controls.at(keypad), 0.0);
        window_->stop();
#endif
    }

    void converters_quantize_while_running()
    {
        // SN-211: example 31; the 8-bit ADC and DAC turn V3 into steps of 5 V / 256.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/02_Digital_logic/31_AD_and_DA_converters.snx"), errors, warnings));
        std::map<std::string, model::Id> ids;
        for (const auto& c : doc().schematic().components()) {
            ids[c.designator] = c.id;
        }
        const int before = window_->messages()->warning_count();
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        auto net = [&](const char* name) {
            const auto& nets = window_->scene()->live().nets;
            const auto it = nets.find(name);
            return it == nets.end() ? -1.0 : it->second;
        };
        // V3 at 50 %: code 128 of 256, 2.5 V; at 30 %: 1.5 V gives code 76, 1.484 V.
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->status().sim_time > 0.05, 10000);
        window_->run_controller()->set_control(ids["V3"], 0.3);
        QTRY_VERIFY_WITH_TIMEOUT(window_->scene()->live().readouts.count(ids["VM1"])
                && window_->scene()->live().readouts.at(ids["VM1"]).startsWith(QStringLiteral("1.48")),
            10000);
        // The 4-bit staircase: OUT4 is always a multiple of 5 V / 16 (between the steps' 10 ns edges).
        QTRY_VERIFY_WITH_TIMEOUT(net("out4") > 0.1, 10000);
        const double out4 = net("out4") / (5.0 / 16);
        QVERIFY(std::abs(out4 - std::round(out4)) < 0.01);
        QCOMPARE(window_->messages()->warning_count(), before);
        window_->stop();
#endif
    }

    void rom_without_a_board_drives_a_display()
    {
        // SN-212: example 32 through the engine process; the Memory Viewer shows the ROM's file.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/02_Digital_logic/32_ROM_lookup_seven_segment.snx"), errors, warnings));
        model::Id rom = model::no_id;
        model::Id display = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            rom = c.type == "rom" ? c.id : rom;
            display = c.type == "seven_segment_cc" ? c.id : display;
        }
        QVERIFY(rom != model::no_id && display != model::no_id);
        const int before = window_->messages()->warning_count();
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        // Some segments lit, and the picture changes with the count.
        auto picture = [&] {
            const auto& lights = window_->scene()->live().lights;
            const auto it = lights.find(display);
            QString lit;
            if (it != lights.end()) {
                for (const double level : it->second.levels) {
                    lit += level > 0.3 ? QLatin1Char('1') : QLatin1Char('0');
                }
            }
            return lit;
        };
        QTRY_VERIFY_WITH_TIMEOUT(picture().contains(QLatin1Char('1')), 10000);
        const QString first = picture();
        QTRY_VERIFY_WITH_TIMEOUT(picture().contains(QLatin1Char('1')) && picture() != first, 10000);
        QCOMPARE(window_->messages()->warning_count(), before);
        window_->scene()->select_ids({rom});
        window_->memory_viewer()->show_chip(rom);
        const auto& bytes = window_->memory_viewer()->bytes();
        QCOMPARE(bytes.size(), std::size_t{16});
        QCOMPARE(bytes[0], std::uint8_t{0x3F});
        QCOMPARE(bytes[15], std::uint8_t{0x71});
        window_->memory_viewer()->close();
        window_->stop();
#endif
    }

    void timers_555_blink_and_time_a_pulse()
    {
        // SN-213: example 34; the astable keeps blinking across segments, the monostable times SW1.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/01_Analog_circuits/34_Timer_555_astable_and_monostable.snx"), errors, warnings));
        std::map<std::string, model::Id> ids;
        for (const auto& c : doc().schematic().components()) {
            ids[c.designator] = c.id;
        }
        // In real time (the example's speed): what the canvas shows keeps up with the simulated time.
        const int before = window_->messages()->warning_count();
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        auto lit = [&](const char* led) {
            const auto& glow = window_->scene()->live().glow;
            const auto it = glow.find(ids[led]);
            return it != glow.end() && it->second.level > 0.3;
        };
        // About 1 Hz: count the LED's changes over 3.5 s of simulated time (three segments).
        int changes = 0;
        bool last = lit("LED1");
        QElapsedTimer wall;
        wall.start();
        while (window_->run_controller()->status().sim_time < 3.5 && wall.elapsed() < 60000) {
            QTest::qWait(10);
            if (lit("LED1") != last) {
                last = !last;
                ++changes;
            }
        }
        QVERIFY2(changes >= 5 && changes <= 8, qPrintable(QString::number(changes)));
        QVERIFY(!lit("LED2"));
        // A short press on SW1: the green LED lights for about 1.1 s.
        window_->run_controller()->set_control(ids["SW1"], 1.0);
        QTRY_VERIFY_WITH_TIMEOUT(lit("LED2"), 10000);
        const double on = window_->run_controller()->status().sim_time;
        window_->run_controller()->set_control(ids["SW1"], 0.0);
        QTRY_VERIFY_WITH_TIMEOUT(!lit("LED2"), 20000);
        const double length = window_->run_controller()->status().sim_time - on;
        QVERIFY2(length > 0.8 && length < 1.4, qPrintable(QString::number(length)));
        QCOMPARE(window_->messages()->warning_count(), before);
        window_->stop();
#endif
    }

    void vendor_subcircuit_is_placed_and_runs()
    {
        // SN-214: Place > Subcircuit takes a .subckt from the model folders as a part of its own.
        qputenv("SIMNODUS_MODELS_DIR", QByteArray(SIMNODUS_TEST_EXAMPLES_DIR "/models"));
        QVERIFY(window_->begin_subcircuit("DARLINGTON4"));
        QTest::mouseClick(view()->viewport(), Qt::LeftButton, Qt::NoModifier, at({10, 10}));
        qunsetenv("SIMNODUS_MODELS_DIR");
        model::Id placed = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            placed = c.type == "subckt:DARLINGTON4" ? c.id : placed;
        }
        QVERIFY(placed != model::no_id);
        const auto* c = doc().schematic().component(placed);
        QVERIFY(c->models.count("model") && c->models.at("model").find(".subckt DARLINGTON4") != std::string::npos);
        const auto* d = doc().library().find("subckt:DARLINGTON4");
        QVERIFY(d && d->pins.size() == 10);
#if defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        // Example 35 keeps its subcircuit: it runs without the model folder.
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/01_Analog_circuits/35_Vendor_subcircuit_Darlington_driver.snx"), errors, warnings));
        std::map<std::string, model::Id> ids;
        for (const auto& part : doc().schematic().components()) {
            ids[part.designator] = part.id;
        }
        const int before = window_->messages()->warning_count();
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        auto lit = [&](const char* led) {
            const auto& glow = window_->scene()->live().glow;
            const auto it = glow.find(ids[led]);
            return it != glow.end() && it->second.level > 0.3;
        };
        QTRY_VERIFY_WITH_TIMEOUT(lit("LED1"), 10000); // SW1 closed
        QVERIFY(!lit("LED2"));
        window_->run_controller()->set_control(ids["SW2"], 1.0);
        QTRY_VERIFY_WITH_TIMEOUT(lit("LED2"), 10000);
        QCOMPARE(window_->messages()->warning_count(), before);
        window_->stop();
#endif
    }

    void decoders_are_kept_with_the_settings_and_reach_external_control()
    {
        // SN-288: analyzer.set gives and takes the decoders; the window's
        // settings keep them for the next session.
        using automation::json;
        control_rc();
        auto* analyzer = window_->analyzer();
        const json uart = {{"protocol", "uart"}, {"signals", json::array({"U1.PA9"})}, {"baud", 9600}, {"bits", 7},
            {"parity", "even"}, {"inverted", true}};
        const json spi = {{"protocol", "spi"}, {"signals", json::array({"U1.PA5", "U1.PA7", "", "U1.PA4"})}, {"mode", 3},
            {"bits", 16}, {"order", "lsb"}};
        const json i2c = {{"protocol", "i2c"}, {"signals", json::array({"U1.PB6", "U1.PB7"})}};
        const json onewire = {{"protocol", "onewire"}, {"signals", json::array({"U1.PB5"})}}; // SN-318
        auto state = control("analyzer.set", {{"decoders", json::array({uart, spi, i2c, onewire})}});
        QVERIFY2(state.is_object(), last_reply_.dump().c_str());
        QCOMPARE(state["decoders"].size(), std::size_t{4});
        QCOMPARE(state["decoders"][3]["protocol"].get<std::string>(), std::string("onewire"));
        QCOMPARE(state["decoders"][3]["signals"][0].get<std::string>(), std::string("U1.PB5"));
        QCOMPARE(state["decoders"][0]["protocol"].get<std::string>(), std::string("uart"));
        QCOMPARE(state["decoders"][0]["parity"].get<std::string>(), std::string("even"));
        QCOMPARE(state["decoders"][0]["baud"].get<double>(), 9600.0);
        QVERIFY(state["decoders"][0]["inverted"].get<bool>());
        QCOMPARE(state["decoders"][1]["order"].get<std::string>(), std::string("lsb"));
        QCOMPARE(state["decoders"][1]["signals"][3].get<std::string>(), std::string("U1.PA4"));
        QVERIFY(state["decoders"][2]["items"].is_array());
        QCOMPARE(analyzer->decoders().size(), std::size_t{4});
        QVERIFY(analyzer->decoders()[3].protocol == AnalyzerWindow::Decoder::Protocol::OneWire);
        QCOMPARE(analyzer->decoders()[1].spi.mode, 3);
        QCOMPARE(analyzer->decoders()[1].spi.bits, 16);
        QVERIFY(!analyzer->decoders()[1].spi.msb_first);
        // What does not fit is refused with its reason, and changes nothing.
        QVERIFY(control("analyzer.set", {{"decoders", json::array({{{"protocol", "can"}, {"signals", json::array({"A"})}}})}})
                    .is_null());
        QVERIFY(last_reply_.dump().find("i2c, spi, uart or onewire") != std::string::npos);
        QVERIFY(control("analyzer.set", {{"decoders", json::array({{{"protocol", "i2c"}, {"signals", json::array({"A"})}}})}})
                    .is_null());
        QVERIFY(control("analyzer.set", {{"decoders", "i2c"}}).is_null());
        QCOMPARE(analyzer->decoders().size(), std::size_t{4});
        // Kept by the window's settings.
        window_->save_settings();
        analyzer->clear_decoders();
        QVERIFY(analyzer->decoders().empty());
        analyzer->restore_settings(*settings_);
        QCOMPARE(analyzer->decoders().size(), std::size_t{4});
        QCOMPARE(analyzer->decoders()[3].title(), QStringLiteral("1-Wire"));
        QCOMPARE(analyzer->decoders()[0].uart.parity, 'E');
        QCOMPARE(analyzer->decoders()[0].uart.data_bits, 7);
        QCOMPARE(analyzer->decoders()[2].signal_lanes, QStringList({QStringLiteral("U1.PB6"), QStringLiteral("U1.PB7")}));
        state = control("analyzer.set", {{"decoders", json::array()}});
        QCOMPARE(state["decoders"].size(), std::size_t{0});
        QVERIFY(analyzer->decoders().empty());
    }

    void protocol_decoders_read_the_buses_of_the_examples()
    {
        // SN-286: decoders over the logic lanes, with the signals of real runs.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        using Decoder = AnalyzerWindow::Decoder;
        auto* analyzer = window_->analyzer();
        auto texts = [analyzer](int index) {
            QStringList out;
            for (const auto& item : analyzer->decoded(index)) {
                out << QString::fromStdString(item.text);
            }
            return out;
        };
        QStringList errors;
        QStringList warnings;

        // I2C: example 27 writes "SimNodus" to the 24C02 at 0x50 on PB6 (SCL) and PB7 (SDA).
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/03_Blue_Pill_STM32F103/27_I2C_EEPROM_sensor_expander.snx"), errors, warnings));
        window_->show_analyzer();
        analyzer->set_tab(1);
        analyzer->set_timebase(1.0); // ten seconds on screen: the first frames stay in view
        Decoder i2c;
        i2c.protocol = Decoder::Protocol::I2c;
        i2c.signal_lanes = {QStringLiteral("U1.PB6"), QStringLiteral("U1.PB7")};
        analyzer->add_decoder(i2c);
        QCOMPARE(analyzer->decoders().size(), std::size_t{1});
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(texts(0).contains(QStringLiteral("50 W A")), 30000);
        QTRY_VERIFY_WITH_TIMEOUT(texts(0).contains(QStringLiteral("P")), 30000);
        const QStringList frames = texts(0);
        QCOMPARE(frames.first(), QStringLiteral("S"));
        // The bytes of "SimNodus" follow one another on the bus, each acknowledged.
        const int s_at = frames.indexOf(QStringLiteral("53 A"));
        QVERIFY(s_at > 0);
        QCOMPARE(frames.mid(s_at, 8).join(QLatin1Char(',')),
            QStringLiteral("53 A,69 A,6D A,4E A,6F A,64 A,75 A,73 A"));
        // The decoder is a lane of its own, under the signals.
        QCOMPARE(analyzer->shown_lanes().last(), QStringLiteral("I2C"));
        QVERIFY(analyzer->logic()->lanes().back().decoded);
        QVERIFY(!analyzer->logic()->lanes().back().items.empty());
        window_->stop();
        QTRY_VERIFY_WITH_TIMEOUT(!window_->run_controller()->active(), 5000);
        analyzer->clear_decoders();
        QVERIFY(analyzer->decoders().empty());

        // UART: example 09 prints on USART1's TX (PA9); the rate is found from the bits.
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/03_Blue_Pill_STM32F103/09_Blue_Pill_serial_terminal.snx"), errors, warnings));
        Decoder uart;
        uart.protocol = Decoder::Protocol::Uart;
        uart.signal_lanes = {QStringLiteral("U1.PA9")};
        analyzer->add_decoder(uart);
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        auto printed = [&texts] {
            QString text;
            for (const auto& item : texts(0)) {
                const int quote = item.indexOf(QLatin1Char('\''));
                text += quote > 0 ? item.mid(quote + 1, 1) : QString();
            }
            return text;
        };
        QTRY_VERIFY_WITH_TIMEOUT(printed().contains(QStringLiteral("Blue Pill ready")), 30000);
        window_->stop();
        QTRY_VERIFY_WITH_TIMEOUT(!window_->run_controller()->active(), 5000);
        analyzer->clear_decoders();

        // 1-Wire (SN-318): example 40 reads its DS18B20 (22.5 C, 0x0168 sixteenths) on PB5:
        // Convert T, bytes read until the conversion is done, then the scratchpad.
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/03_Blue_Pill_STM32F103/40_OneWire_DS18B20_DHT22_HCSR04_WS2812.snx"),
            errors, warnings));
        Decoder onewire;
        onewire.protocol = Decoder::Protocol::OneWire;
        onewire.signal_lanes = {QStringLiteral("U1.PB5")};
        analyzer->add_decoder(onewire);
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        // The items that follow the first `first, second` pair, `count` of them.
        auto after = [&texts](const QString& first, const QString& second, int count) {
            const QStringList all = texts(0);
            for (int i = 0; i + 1 + count < all.size(); ++i) {
                if (all[i] == first && all[i + 1] == second) {
                    return all.mid(i + 2, count);
                }
            }
            return QStringList();
        };
        QTRY_VERIFY_WITH_TIMEOUT(!after(QStringLiteral("CC Skip ROM"), QStringLiteral("BE"), 2).isEmpty(), 30000);
        QCOMPARE(after(QStringLiteral("CC Skip ROM"), QStringLiteral("BE"), 2).join(QLatin1Char(',')),
            QStringLiteral("68,01"));
        const QStringList read = texts(0);
        QCOMPARE(read.first(), QStringLiteral("Reset"));
        QVERIFY(read.contains(QStringLiteral("CC Skip ROM")));
        // After Convert T the firmware reads 00 while the chip converts, then FF.
        const QStringList converting = after(QStringLiteral("CC Skip ROM"), QStringLiteral("44"), 2);
        QCOMPARE(converting.size(), 2);
        QVERIFY(converting[0] == QStringLiteral("00") || converting[0] == QStringLiteral("FF"));
        QVERIFY(!read.contains(QStringLiteral("Reset (no presence)")));
        QCOMPARE(analyzer->shown_lanes().last(), QStringLiteral("1-Wire"));
        window_->stop();
        QTRY_VERIFY_WITH_TIMEOUT(!window_->run_controller()->active(), 5000);
        analyzer->clear_decoders();
        analyzer->set_tab(0);
#endif
    }

    void memory_viewer_opens_a_4_mb_flash_at_once()
    {
        // SN-285: example 39's W25Q32 (4 MB) froze the window for seconds when
        // its contents were opened, and kept it busy afterwards.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/03_Blue_Pill_STM32F103/39_SPI_ADC_digital_pot_flash_HX711.snx"), errors, warnings));
        model::Id flash = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            flash = c.type == "w25q32" ? c.id : flash;
        }
        QVERIFY(flash != model::no_id);
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        auto* viewer = window_->memory_viewer();
        QElapsedTimer clock;
        clock.start();
        viewer->show_chip(flash);
        QApplication::processEvents(); // the first paint
        const qint64 opened = clock.elapsed();
        qInfo("memory viewer opened in %lld ms", static_cast<long long>(opened));
        QVERIFY(opened < 1500);
        QCOMPARE(viewer->bytes().size(), std::size_t{4u * 1024 * 1024});
        // Its refreshes (four a second) leave the window free.
        clock.restart();
        QTest::qWait(1000);
        QVERIFY(clock.elapsed() < 1500);
        window_->stop();
        viewer->close();
#endif
    }

    void stm32f407_chip_runs_in_the_window_with_its_registers()
    {
        // SN-295: example 67 in the window: the terminal shows the clock line,
        // the Register Viewer has the chip's map, LED1 follows PC13.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/07_STM32F407/67_STM32F407_clock_and_serial.snx"), errors, warnings));
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char('\n'))));
        model::Id chip = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            chip = c.designator == "U1" ? c.id : chip;
        }
        QVERIFY(chip != model::no_id);
        const auto* part = doc().library().find("stm32f407vet6_lqfp100");
        QVERIFY(part != nullptr);
        QCOMPARE(part->pins.size(), std::size_t{100});
        const QString shot = qEnvironmentVariable("SIMNODUS_TEST_SHOT");
        if (!shot.isEmpty()) {
            window_->resize(1500, 1000);
            window_->schematic()->fit_content();
            QTest::qWait(300);
            window_->grab().save(shot);
        }
        auto* action = window_->findChild<QAction*>(QStringLiteral("registerViewerAction"));
        action->trigger();
        auto* viewer = window_->register_viewer();
        RegisterModel* model = viewer->model();
        QVERIFY(model->map() != nullptr);
        QCOMPARE(QString::fromStdString(model->map()->chip), QStringLiteral("stm32f407"));
        QVERIFY(model->index_of(QStringLiteral("RCC"), QStringLiteral("PLLCFGR"), QStringLiteral("PLLN")).isValid());
        QVERIFY(model->index_of(QStringLiteral("FPU"), QStringLiteral("FPSCR")).isValid());
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        std::uint32_t value = 0;
        // The PLL becomes the system clock: SWS = 2 in RCC.CFGR, and PLLN is the firmware's 336.
        QTRY_VERIFY_WITH_TIMEOUT(
            model->value(QStringLiteral("RCC"), QStringLiteral("CFGR"), value) && ((value >> 2) & 3u) == 2u, 20000);
        QVERIFY(model->value(QStringLiteral("RCC"), QStringLiteral("PLLCFGR"), value));
        QCOMPARE((value >> 6) & 0x1FFu, 336u);
        QVERIFY(model->value(QStringLiteral("GPIOC"), QStringLiteral("MODER"), value));
        QCOMPARE((value >> 26) & 3u, 1u); // PC13: an output
        QVERIFY(model->value(QStringLiteral("CORE"), QStringLiteral("PC"), value));
        QVERIFY(value >= 0x08000000u && value < 0x08080000u);
        // The live text names the chip's state of work.
        QVERIFY(window_->run_controller()->mode_description().contains(QStringLiteral("cycles measured on a real chip")));
        window_->stop();
        QTRY_VERIFY_WITH_TIMEOUT(!window_->run_controller()->active(), 10000);
        viewer->close();
#endif
    }

    void register_viewer_shows_the_registers_of_a_running_board()
    {
        // SN-290: Window > Register Viewer on example 07: PC13 is an output in
        // GPIOC's CRH and its bit in ODR follows the blink; the values stay
        // when the run stops.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/03_Blue_Pill_STM32F103/07_Blue_Pill_blink.snx"), errors, warnings));
        auto* action = window_->findChild<QAction*>(QStringLiteral("registerViewerAction"));
        QVERIFY(action != nullptr);
        action->trigger();
        auto* viewer = window_->register_viewer();
        QVERIFY(viewer->isVisible());
        auto* boards = viewer->findChild<QComboBox*>(QStringLiteral("registerBoards"));
        auto* tree = viewer->findChild<QTreeView*>(QStringLiteral("registerTree"));
        auto* filter = viewer->findChild<QLineEdit*>(QStringLiteral("registerFilter"));
        QCOMPARE(boards->count(), 1);
        RegisterModel* model = viewer->model();
        QVERIFY(model->map() != nullptr);
        QVERIFY(model->index_of(QStringLiteral("GPIOC"), QStringLiteral("ODR"), QStringLiteral("ODR13")).isValid());
        // Not run yet: the tree is there, without values.
        std::uint32_t value = 0;
        QVERIFY(!model->value(QStringLiteral("GPIOC"), QStringLiteral("ODR"), value));
        const QModelIndex odr = model->index_of(QStringLiteral("GPIOC"), QStringLiteral("ODR"));
        QCOMPARE(odr.siblingAtColumn(RegisterModel::Value).data().toString(), QStringLiteral("-"));
        QCOMPARE(odr.siblingAtColumn(RegisterModel::Name).data().toString(), QStringLiteral("ODR"));

        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(model->value(QStringLiteral("GPIOC"), QStringLiteral("ODR"), value), 10000);
        bool high = false;
        bool low = false;
        bool marked = false;
        const QModelIndex bit = model->index_of(QStringLiteral("GPIOC"), QStringLiteral("ODR"), QStringLiteral("ODR13"));
        QElapsedTimer clock;
        clock.start();
        while (!(high && low && marked) && clock.elapsed() < 20000) {
            QTest::qWait(50);
            QVERIFY(model->value(QStringLiteral("GPIOC"), QStringLiteral("ODR"), value));
            ((value >> 13) & 1u ? high : low) = true;
            marked = marked || bit.data(Qt::BackgroundRole).isValid();
        }
        QVERIFY(high);
        QVERIFY(low);
        QVERIFY(marked); // the bit that changed is marked, for a moment
        QVERIFY(model->value(QStringLiteral("GPIOC"), QStringLiteral("CRH"), value));
        QVERIFY(((value >> 20) & 3u) != 0); // MODE13: an output
        const QModelIndex mode = model->index_of(QStringLiteral("GPIOC"), QStringLiteral("CRH"), QStringLiteral("MODE13"));
        QCOMPARE(mode.siblingAtColumn(RegisterModel::Bits).data().toString(), QStringLiteral("[21:20]"));
        QVERIFY(mode.siblingAtColumn(RegisterModel::Value).data().toString() != QStringLiteral("-"));
        QVERIFY(model->value(QStringLiteral("RCC"), QStringLiteral("APB2ENR"), value));
        QVERIFY((value & (1u << 4)) != 0); // IOPCEN: the firmware turned port C on
        QCOMPARE(bit.siblingAtColumn(RegisterModel::Bits).data().toString(), QStringLiteral("[13]"));
        // The filter leaves what matches and what holds it.
        filter->setText(QStringLiteral("odr13"));
        QCOMPARE(tree->model()->rowCount(), 4); // GPIOA to GPIOD
        QCOMPARE(tree->model()->rowCount(tree->model()->index(0, 0)), 1); // ODR alone
        filter->setText(QStringLiteral("usart1"));
        QCOMPARE(tree->model()->rowCount(), 3); // USART1, RCC for USART1EN and USART1RST, AFIO for USART1_REMAP
        filter->clear();
        QCOMPARE(tree->model()->rowCount(), static_cast<int>(model->map()->peripherals.size()));
        tree->expand(tree->model()->index(odr.parent().row(), 0));
        const QString shot = qEnvironmentVariable("SIMNODUS_TEST_SHOT");
        if (!shot.isEmpty()) {
            tree->expand(tree->model()->index(odr.row(), 0, tree->model()->index(odr.parent().row(), 0)));
            tree->scrollTo(tree->model()->index(odr.parent().row(), 0), QAbstractItemView::PositionAtTop);
            QTest::qWait(300);
            viewer->grab().save(shot);
        }

        // Paused: the values stay and stand still.
        window_->run_controller()->pause_or_resume();
        QTest::qWait(600);
        QVERIFY(model->value(QStringLiteral("GPIOC"), QStringLiteral("ODR"), value));
        const std::uint32_t paused = value;
        QTest::qWait(600);
        QVERIFY(model->value(QStringLiteral("GPIOC"), QStringLiteral("ODR"), value));
        QCOMPARE(value, paused);
        // SN-291: a value typed over goes to the chip. What a typed value means first.
        std::uint32_t typed = 0;
        QVERIFY(RegisterModel::parse_value(QStringLiteral(" 0x1A "), typed) && typed == 26);
        QVERIFY(RegisterModel::parse_value(QStringLiteral("0b1 1010"), typed) && typed == 26);
        QVERIFY(RegisterModel::parse_value(QStringLiteral("26"), typed) && typed == 26);
        QVERIFY(RegisterModel::parse_value(QStringLiteral("0xFFFF_FFFF"), typed) && typed == 0xFFFFFFFFu);
        QVERIFY(!RegisterModel::parse_value(QStringLiteral("0x100000000"), typed));
        QVERIFY(!RegisterModel::parse_value(QStringLiteral("1A"), typed));
        QVERIFY(!RegisterModel::parse_value(QString(), typed));
        auto* note = viewer->findChild<QLabel*>(QStringLiteral("registerNote"));
        const QModelIndex bit_value = bit.siblingAtColumn(RegisterModel::Value);
        QVERIFY(model->flags(bit_value) & Qt::ItemIsEditable);
        QVERIFY(!(model->flags(bit) & Qt::ItemIsEditable)); // the name is not edited
        QVERIFY(!(model->flags(odr.parent().siblingAtColumn(RegisterModel::Value)) & Qt::ItemIsEditable)); // a peripheral
        QVERIFY(!model->setData(bit_value, QStringLiteral("2"))); // one bit
        QVERIFY(!model->refusal().isEmpty());
        QVERIFY(!model->setData(bit_value, QStringLiteral("x")));
        const std::uint32_t flipped = paused ^ (1u << 13);
        QVERIFY(model->setData(bit_value, QString::number((flipped >> 13) & 1u)));
        QVERIFY(model->refusal().isEmpty());
        QVERIFY(!note->text().isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(model->value(QStringLiteral("GPIOC"), QStringLiteral("ODR"), value) && value == flipped, 5000);
        QCOMPARE(bit_value.data(Qt::EditRole).toString(), QString::number((flipped >> 13) & 1u));
        // A whole register, and the CPU's own registers while it stands still.
        const QModelIndex arr = model->index_of(QStringLiteral("TIM2"), QStringLiteral("ARR")).siblingAtColumn(RegisterModel::Value);
        QVERIFY(!model->setData(arr, QStringLiteral("0x10000"))); // 16 bits
        QVERIFY(model->setData(arr, QStringLiteral("0x1234")));
        QTRY_VERIFY_WITH_TIMEOUT(model->value(QStringLiteral("TIM2"), QStringLiteral("ARR"), value) && value == 0x1234u, 5000);
        QCOMPARE(arr.data(Qt::EditRole).toString(), QStringLiteral("0x1234"));
        QVERIFY(model->value(QStringLiteral("CORE"), QStringLiteral("PC"), value));
        QVERIFY(value >= 0x08000000u && value < 0x08010000u);
        const QModelIndex r7 = model->index_of(QStringLiteral("CORE"), QStringLiteral("R7")).siblingAtColumn(RegisterModel::Value);
        QVERIFY(model->setData(r7, QStringLiteral("0xCAFE0001")));
        QTRY_VERIFY_WITH_TIMEOUT(model->value(QStringLiteral("CORE"), QStringLiteral("R7"), value) && value == 0xCAFE0001u, 5000);
        window_->stop();
        QTRY_VERIFY_WITH_TIMEOUT(!window_->run_controller()->active(), 10000);
        QTest::qWait(400);
        QVERIFY(model->value(QStringLiteral("GPIOC"), QStringLiteral("CRH"), value)); // as the run left them
        QVERIFY(!(model->flags(bit.siblingAtColumn(RegisterModel::Value)) & Qt::ItemIsEditable)); // nothing runs: no edit
        // A second run is watched again without reopening the window.
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(model->value(QStringLiteral("GPIOC"), QStringLiteral("ODR"), value), 10000);
        window_->stop();
        QTRY_VERIFY_WITH_TIMEOUT(!window_->run_controller()->active(), 10000);
        viewer->close();

        // An AVR: its own map, in its data space (example 50's ATmega8 drives its LED on PB0... as an output).
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/06_AVR_and_Arduino/50_ATmega8_serial_and_EEPROM.snx"), errors, warnings));
        action->trigger();
        QVERIFY(model->map() != nullptr);
        QCOMPARE(QString::fromStdString(model->map()->chip), QStringLiteral("atmega8"));
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        QTRY_VERIFY_WITH_TIMEOUT(model->value(QStringLiteral("USART"), QStringLiteral("UCSRB"), value), 10000);
        QTRY_VERIFY_WITH_TIMEOUT(model->value(QStringLiteral("USART"), QStringLiteral("UCSRB"), value) && (value & 0x08u) != 0,
            10000); // TXEN: the firmware prints
        QVERIFY(model->value(QStringLiteral("CPU"), QStringLiteral("SP"), value));
        QVERIFY(value > 0x60 && value <= 0x45F); // the stack is in the SRAM
        window_->stop();
        QTRY_VERIFY_WITH_TIMEOUT(!window_->run_controller()->active(), 10000);
        viewer->close();
#endif
    }

    void memory_viewer_shows_the_eeprom_while_running()
    {
        // SN-208: View... on the 24C02 opens the Memory Viewer; the firmware's write appears live.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/03_Blue_Pill_STM32F103/27_I2C_EEPROM_sensor_expander.snx"), errors, warnings));
        model::Id eeprom = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            eeprom = c.type == "24c02" ? c.id : eeprom;
        }
        QVERIFY(eeprom != model::no_id);
        window_->scene()->select_ids({eeprom});
        QPushButton* view = nullptr;
        QTRY_VERIFY((view = window_->properties()->findChild<QPushButton*>(QStringLiteral("view_contents"))) != nullptr);
        view->click();
        auto* viewer = window_->memory_viewer();
        QVERIFY(viewer->isVisible());
        auto* chips = viewer->findChild<QComboBox*>(QStringLiteral("memoryChips"));
        QCOMPARE(chips->count(), 1);
        QVERIFY(chips->currentText().startsWith(QStringLiteral("U2 (")));
        // Not run yet: erased.
        QCOMPARE(viewer->bytes().size(), std::size_t{256});
        QCOMPARE(viewer->bytes()[0x10], std::uint8_t{0xFF});
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        auto written = [&] {
            const auto& b = viewer->bytes();
            return b.size() == 256 && std::string(b.begin() + 0x10, b.begin() + 0x18) == "SimNodus";
        };
        QTRY_VERIFY_WITH_TIMEOUT(written(), 20000);
        auto* table = viewer->findChild<QTableView*>(QStringLiteral("memoryTable"));
        QCOMPARE(table->model()->index(1, 0).data().toString(), QStringLiteral("53")); // 'S'
        QCOMPARE(table->model()->index(1, 16).data().toString().left(8), QStringLiteral("SimNodus"));
        // What Load... does while running, through the engine process.
        std::vector<std::uint8_t> zeros(256, 0x00);
        std::copy_n("SimNodus", 8, zeros.begin() + 0x10);
        window_->run_controller()->load_device_memory(eeprom, zeros);
        QTRY_VERIFY_WITH_TIMEOUT(viewer->bytes()[0] == 0x00, 5000);
        QVERIFY(written());
        // SN-289: Go to, Find and a byte typed over, in the running chip.
        auto* go_to = viewer->findChild<QLineEdit*>(QStringLiteral("memoryGoTo"));
        auto* find = viewer->findChild<QLineEdit*>(QStringLiteral("memoryFind"));
        auto* note = viewer->findChild<QLabel*>(QStringLiteral("memoryNote"));
        go_to->setText(QStringLiteral("0x9C"));
        QTest::keyClick(go_to, Qt::Key_Return);
        QCOMPARE(table->currentIndex().row(), 9);
        QCOMPARE(table->currentIndex().column(), 12);
        go_to->setText(QStringLiteral("100")); // past the end of 256 bytes
        QTest::keyClick(go_to, Qt::Key_Return);
        QCOMPARE(table->currentIndex().row(), 9);
        QVERIFY(!note->text().isEmpty());
        find->setText(QStringLiteral("Nodus"));
        QTest::keyClick(find, Qt::Key_Return);
        QCOMPARE(table->currentIndex().row(), 1);
        QCOMPARE(table->currentIndex().column(), 3);
        QVERIFY(note->text().contains(QStringLiteral("0013")));
        find->setText(QStringLiteral("DE AD"));
        QTest::keyClick(find, Qt::Key_Return);
        QCOMPARE(table->currentIndex().column(), 3); // not found: the cell stays
        QVERIFY(table->model()->flags(table->currentIndex()) & Qt::ItemIsEditable);
        QVERIFY(table->model()->setData(table->model()->index(2, 5), QStringLiteral("a5")));
        QCOMPARE(viewer->bytes()[0x25], std::uint8_t{0xA5}); // on screen at once
        QTest::qWait(1500);
        QCOMPARE(viewer->bytes()[0x25], std::uint8_t{0xA5}); // and it is the chip's byte, not only the screen's
        QVERIFY(written());
        window_->stop();
        QTRY_VERIFY_WITH_TIMEOUT(!window_->run_controller()->active(), 5000);
        QTest::qWait(300);
        QVERIFY(written()); // the last run's contents stay on display
        viewer->close();
#endif
    }

    void blue_pill_example_runs_its_firmware_and_resets()
    {
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/03_Blue_Pill_STM32F103/07_Blue_Pill_blink.snx"), errors, warnings));
        model::Id board = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            if (c.type == "bluepill") {
                board = c.id;
            }
        }
        QVERIFY(board != model::no_id);
        QVERIFY(doc().base_dir().endsWith(QStringLiteral("examples/03_Blue_Pill_STM32F103")));

        // The firmware field shows the path relative to the example's folder.
        window_->scene()->select_ids({board});
        auto* firmware = window_->properties()->findChild<QLineEdit*>(QStringLiteral("file_firmware"));
        QTRY_VERIFY(firmware != nullptr || (firmware = window_->properties()->findChild<QLineEdit*>(
                                                QStringLiteral("file_firmware"))) != nullptr);
        QCOMPARE(firmware->text(), QStringLiteral("../firmware/blink/blink.elf"));
        QVERIFY(window_->properties()->findChild<QPushButton*>(QStringLiteral("reload_firmware")));

        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        // The board starts first; then the pins appear on it.
        QTRY_VERIFY_WITH_TIMEOUT(!window_->run_controller()->status().starting_mcu
                && window_->scene()->live().mcu_pins.count(board)
                && window_->scene()->live().mcu_pins.at(board).at("PC13").mode == mcu::PinMode::Output,
            150000);
        // PC13 low lights the on-board LED, high turns it off: both within a second.
        QTRY_VERIFY_WITH_TIMEOUT(!window_->scene()->live().mcu_pins.at(board).at("PC13").level, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(window_->scene()->live().mcu_pins.at(board).at("PC13").level, 5000);
        // PA0 drives the external LED through 330 Ohm (SN-132): it blinks at 2 Hz.
        model::Id led = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            if (c.type == "led") {
                led = c.id;
            }
        }
        auto led_current = [this, led] {
            const auto& live = window_->scene()->live().glow; // level x 10 mA = amperes
            const auto it = live.find(led);
            return it == live.end() ? 0.0 : it->second.level * 0.01;
        };
        QTRY_VERIFY_WITH_TIMEOUT(led_current() > 2e-3, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(led_current() < 1e-4, 5000);

        // The reset button on the board restarts the firmware.
        view()->fit_content();
        QTest::mouseClick(view()->viewport(), Qt::LeftButton, Qt::NoModifier, at({0, -11}));
        QTRY_COMPARE_WITH_TIMEOUT(window_->run_controller()->mcu_status(board)->resets, 1, 5000);
        QVERIFY(window_->run_controller()->active());
        window_->stop();
        QVERIFY(!window_->run_controller()->active());
#endif
    }

    void blue_pill_button_triggers_the_interrupt()
    {
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/03_Blue_Pill_STM32F103/08_Blue_Pill_button_interrupt.snx"), errors, warnings));
        model::Id button = model::no_id;
        model::Id led = model::no_id;
        model::Id board = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            button = c.type == "button_no" ? c.id : button;
            led = c.type == "led" ? c.id : led;
            board = c.type == "bluepill" ? c.id : board;
        }
        auto led_current = [this, led] {
            const auto& live = window_->scene()->live().glow; // level x 10 mA = amperes
            const auto it = live.find(led);
            return it == live.end() ? 0.0 : it->second.level * 0.01;
        };
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(!window_->run_controller()->status().starting_mcu
                && window_->scene()->live().mcu_pins.count(board)
                && window_->scene()->live().mcu_pins.at(board).at("PA1").mode == mcu::PinMode::Input,
            150000);
        // The internal pull-up gives the open button's input a 1.
        QTRY_VERIFY_WITH_TIMEOUT(window_->scene()->live().mcu_pins.at(board).at("PA1").level, 5000);
        QVERIFY(led_current() < 1e-4);
        window_->run_controller()->set_control(button, 1.0); // press: EXTI1 toggles PA0
        QTRY_VERIFY_WITH_TIMEOUT(led_current() > 2e-3, 5000);
        QVERIFY(!window_->scene()->live().mcu_pins.at(board).at("PA1").level);
        window_->run_controller()->set_control(button, 0.0);
        QTest::qWait(300);
        QVERIFY(led_current() > 2e-3); // release keeps it on
        window_->run_controller()->set_control(button, 1.0);
        QTRY_VERIFY_WITH_TIMEOUT(led_current() < 1e-4, 5000);
        window_->stop();
#endif
    }

    void uart_terminal_talks_to_the_firmware()
    {
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/03_Blue_Pill_STM32F103/09_Blue_Pill_serial_terminal.snx"), errors, warnings));
        model::Id led = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            led = c.type == "led" ? c.id : led;
        }
        auto led_current = [this, led] {
            const auto& live = window_->scene()->live().glow; // level x 10 mA = amperes
            const auto it = live.find(led);
            return it == live.end() ? 0.0 : it->second.level * 0.01;
        };
        window_->show_analyzer();
        UartTerminal* terminal = window_->analyzer()->terminal();
        terminal->timestamps()->setChecked(true);
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(terminal->ports()->count() == 3, 150000);
        QVERIFY(terminal->ports()->currentText().contains(QStringLiteral("USART1")));
        QTRY_VERIFY_WITH_TIMEOUT(terminal->output()->toPlainText().contains(QStringLiteral("Blue Pill ready")), 150000);
        QTRY_VERIFY_WITH_TIMEOUT(terminal->output()->toPlainText().contains(QStringLiteral("tick 1")), 10000);
        // Time stamps: "tick 1" is printed at about 1 s of simulated time (1.000021 s).
        QVERIFY(terminal->output()->toPlainText().contains(QStringLiteral("[1.00")));
        QVERIFY(terminal->output()->toPlainText().contains(QStringLiteral(" s] tick 1")));
        QVERIFY(led_current() < 1e-4);
        terminal->input()->setText(QStringLiteral("1"));
        terminal->send();
        QTRY_VERIFY_WITH_TIMEOUT(led_current() > 2e-3, 5000);
        terminal->input()->setText(QStringLiteral("0"));
        QTest::keyClick(terminal->input(), Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(led_current() < 1e-4, 5000);
        // SN-285: Up and Down walk through the lines sent ("1", then "0") and
        // come back to the line being typed.
        terminal->input()->setText(QStringLiteral("dra"));
        QTest::keyClick(terminal->input(), Qt::Key_Up);
        QCOMPARE(terminal->input()->text(), QStringLiteral("0"));
        QTest::keyClick(terminal->input(), Qt::Key_Up);
        QCOMPARE(terminal->input()->text(), QStringLiteral("1"));
        QTest::keyClick(terminal->input(), Qt::Key_Up); // the oldest stays
        QCOMPARE(terminal->input()->text(), QStringLiteral("1"));
        QTest::keyClick(terminal->input(), Qt::Key_Return); // sent again: the LED turns on
        QTRY_VERIFY_WITH_TIMEOUT(led_current() > 2e-3, 5000);
        QTest::keyClick(terminal->input(), Qt::Key_Up);
        QCOMPARE(terminal->input()->text(), QStringLiteral("1"));
        QTest::keyClick(terminal->input(), Qt::Key_Down);
        QCOMPARE(terminal->input()->text(), QString());
        window_->stop();
#endif
    }

    void esp32c3_board_runs_in_the_window()
    {
        // SN-246 (ADR 0106): the experimental ESP32-C3 board in a run, with its
        // serial ports in the terminal and its GPIO lanes in the Logic tab.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/05_ESP32-C3/45_ESP32-C3_blink.snx"), errors, warnings));
        window_->show_analyzer();
        UartTerminal* terminal = window_->analyzer()->terminal();
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(terminal->ports()->count() == 2, 150000);
        QVERIFY(terminal->ports()->currentText().contains(QStringLiteral("UART0")));
        QTRY_VERIFY_WITH_TIMEOUT(terminal->output()->toPlainText().contains(QStringLiteral("Turning the LED ON!")), 150000);
        QStringList lanes;
        for (const auto& l : window_->run_controller()->logic_lanes()) {
            if (l.channel < 0) { // pin lanes, not the probe's
                lanes << l.title;
            }
        }
        QCOMPARE(lanes.size(), 15);
        QCOMPARE(lanes.front(), QStringLiteral("U1.GPIO0"));
        QCOMPARE(lanes.back(), QStringLiteral("U1.GPIO21"));
        const QString mode = window_->run_controller()->mode_description();
        QVERIFY(mode.contains(QStringLiteral("33 Ohm")));
        QVERIFY(mode.contains(QStringLiteral("ESP32-C3 is experimental")));
        QVERIFY(!mode.contains(QStringLiteral("Cortex-M3")));
        window_->stop();
#endif
    }

    void esp32c3_keeps_what_its_firmware_writes_to_the_flash()
    {
        // SN-248: MicroPython's files live in the flash; a saved project keeps
        // them in "<project>-U1-flash.bin", which the next run starts from.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/05_ESP32-C3/45_ESP32-C3_blink.snx"), errors, warnings));
        model::Id board = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            board = c.designator == "U1" ? c.id : board;
        }
        QVERIFY(board != model::no_id);
        const std::string micropython = QFileInfo(QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR
            "/../tests/experiments/esp32c3/firmware/ESP32_GENERIC_C3-20260824-v1.29.0.bin")).absoluteFilePath().toStdString();
        doc().apply(editing::set_parameter(doc().schematic(), board, "firmware", micropython));
        auto settings = doc().schematic().settings();
        settings.speed = 0; // as fast as possible
        doc().apply(editing::set_settings(doc().schematic(), settings));
        QStringList messages;
        QObject listening; // the connection ends with this test
        connect(window_->run_controller(), &RunController::mcu_message, &listening,
            [&](model::Id, const QString& text) { messages << text; });
        auto console = [&] {
            for (const auto& port : window_->run_controller()->uart_ports()) {
                if (port.board == board && port.uart == "usb") {
                    std::string bytes;
                    window_->run_controller()->uart_received(port, 0, bytes);
                    return bytes;
                }
            }
            return std::string();
        };
        auto send = [&](const std::string& line) {
            for (const auto& port : window_->run_controller()->uart_ports()) {
                if (port.board == board && port.uart == "usb") {
                    window_->run_controller()->uart_send(port, line + "\r");
                }
            }
        };
        auto write_main = [&] {
            window_->run();
            QTRY_VERIFY_WITH_TIMEOUT(console().find(">>> ") != std::string::npos, 150000);
            send("f=open('main.py','w'); f.write('print(\"main.py ran\")'); f.close(); print('wr' + 'ote')");
            QTRY_VERIFY_WITH_TIMEOUT(console().find("wrote") != std::string::npos, 150000);
            window_->stop();
        };
        // An unsaved copy keeps nothing beside the example.
        write_main();
        QVERIFY(messages.join('\n').contains(QStringLiteral("kept when you save the project")));
        QVERIFY(!QFile::exists(QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/U1-flash.bin")));
        QString error;
        const QString project = dir_.filePath(QStringLiteral("micropython/board.snx"));
        QVERIFY(QDir().mkpath(QFileInfo(project).absolutePath()));
        QVERIFY2(doc().save(project, error), qPrintable(error));
        messages.clear();
        write_main();
        const QString kept = dir_.filePath(QStringLiteral("micropython/board-U1-flash.bin"));
        QVERIFY(QFile::exists(kept));
        QCOMPARE(QString::fromStdString(doc().schematic().component(board)->parameters.at("firmware")),
            QStringLiteral("board-U1-flash.bin"));
        QVERIFY(messages.join('\n').contains(QStringLiteral("now the board's firmware")));
        // The next run starts from it: main.py runs at boot.
        messages.clear();
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(console().find("main.py ran") != std::string::npos, 150000);
        window_->stop();
        for (const auto& m : messages) {
            QVERIFY(!m.contains(QStringLiteral("now the board's firmware"))); // already it: no new edit
        }
#endif
    }

    void atmega8_fuses_dialog_decodes_and_writes_the_bytes()
    {
        // E-10, SN-258: the Fuses... dialog and the hex bytes stay in step.
        FusesDialog dialog("atmega8a", 0xE1, 0xD9, 0xFF);
        auto* clock = dialog.findChild<QComboBox*>(QStringLiteral("fuseClock"));
        auto* start_up = dialog.findChild<QComboBox*>(QStringLiteral("fuseStartUp"));
        auto* low = dialog.findChild<QLineEdit*>(QStringLiteral("fuseByte0"));
        auto* ckopt = dialog.findChild<QCheckBox*>(QStringLiteral("fuseBit1_4"));
        QVERIFY(clock && start_up && low && ckopt);
        QCOMPARE(clock->currentData().toInt(), 0x1); // internal RC, 1 MHz
        QVERIFY(start_up->currentText().contains(QStringLiteral("65 ms")));
        QVERIFY(dialog.clock_summary().contains(QStringLiteral("1 MHz")));
        QVERIFY(!ckopt->isChecked()); // D9: CKOPT unprogrammed
        // A crystal of 3-16 MHz with CKOPT: the bytes of example 51.
        clock->setCurrentIndex(clock->findData(0xE));
        emit clock->activated(clock->currentIndex());
        QCOMPARE(dialog.low(), std::uint8_t{0xEF}); // 16K CK + 4.1 ms
        QCOMPARE(low->text(), QStringLiteral("EF"));
        ckopt->setChecked(true);
        QCOMPARE(dialog.high(), std::uint8_t{0xC9});
        QVERIFY(dialog.clock_summary().contains(QStringLiteral("Crystal")));
        // Typing a byte updates the fields: E4 is the internal 8 MHz.
        low->setText(QStringLiteral("e4"));
        emit low->textEdited(low->text());
        QCOMPARE(clock->currentData().toInt(), 0x4);
        QCOMPARE(dialog.low(), std::uint8_t{0xE4});
        std::uint8_t v = 0;
        QVERIFY(FusesDialog::parse_byte(QStringLiteral("0xC9"), v) && v == 0xC9);
        QVERIFY(!FusesDialog::parse_byte(QStringLiteral("1FF"), v));
    }

    void atmega328_fuses_dialog_has_the_extended_fuse_and_the_unos_bytes()
    {
        // SN-260: the 328's fields, CKDIV8 and the extended fuse.
        FusesDialog dialog("atmega328p", 0x62, 0xD9, 0xFF, nullptr, 0xFF);
        QVERIFY(dialog.has_extended());
        auto* clock = dialog.findChild<QComboBox*>(QStringLiteral("fuseClock"));
        auto* ckdiv8 = dialog.findChild<QCheckBox*>(QStringLiteral("fuseBit0_7"));
        auto* bodlevel = dialog.findChild<QComboBox*>(QStringLiteral("fuseField3_7"));
        auto* extended = dialog.findChild<QLineEdit*>(QStringLiteral("fuseByte3"));
        QVERIFY(clock && ckdiv8 && bodlevel && extended);
        QCOMPARE(clock->currentData().toInt(), 0x2); // the internal 8 MHz RC
        QVERIFY(ckdiv8->isChecked());
        QVERIFY(dialog.clock_summary().contains(QStringLiteral("divided by 8")));
        // The UNO's bytes: a low-power crystal of 8-16 MHz, no CKDIV8, BODLEVEL 2.7 V.
        clock->setCurrentIndex(clock->findData(0xE));
        emit clock->activated(clock->currentIndex());
        ckdiv8->setChecked(false);
        QCOMPARE(dialog.low(), std::uint8_t{0xEF}); // 16K CK + 4.1 ms
        bodlevel->setCurrentIndex(bodlevel->findData(0x05));
        emit bodlevel->activated(bodlevel->currentIndex());
        QCOMPARE(dialog.extended(), std::uint8_t{0xFD});
        QCOMPARE(extended->text(), QStringLiteral("FD"));
        QCOMPARE(FusesDialog::factory("atmega328")[0], std::uint8_t{0x62});
    }

    void atmega32_fuses_dialog_shows_jtagen()
    {
        // SN-263: the ATmega32's high fuse: JTAGEN programmed at the factory (99).
        FusesDialog dialog("atmega32a", 0xE1, 0x99, 0xFF);
        auto* jtagen = dialog.findChild<QCheckBox*>(QStringLiteral("fuseBit1_6"));
        QVERIFY(jtagen && jtagen->isChecked());
        QVERIFY(jtagen->text().contains(QStringLiteral("JTAGEN")));
        jtagen->setChecked(false);
        QCOMPARE(dialog.high(), std::uint8_t{0xD9});
        QVERIFY(!dialog.has_extended());
        QCOMPARE(FusesDialog::factory("atmega32")[1], std::uint8_t{0x99});
    }

    void atmega8_takes_the_fuses_of_its_elf_into_the_project()
    {
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/06_AVR_and_Arduino/51_ATmega8_crystal_16_MHz.snx"), errors, warnings));
        model::Id chip = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            chip = c.designator == "U1" ? c.id : chip;
        }
        QVERIFY(chip != model::no_id);
        doc().apply(editing::set_parameter(doc().schematic(), chip, "fuse_low", "E1"));
        doc().apply(editing::set_parameter(doc().schematic(), chip, "fuse_high", "D9"));
        QStringList messages;
        QObject listening;
        connect(window_->run_controller(), &RunController::mcu_message, &listening,
            [&](model::Id, const QString& text) { messages << text; });
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 20000);
        window_->stop();
        const auto& parameters = doc().schematic().component(chip)->parameters;
        QCOMPARE(QString::fromStdString(parameters.at("fuse_low")), QStringLiteral("EF"));
        QCOMPARE(QString::fromStdString(parameters.at("fuse_high")), QStringLiteral("C9"));
        QVERIFY(messages.join('\n').contains(QStringLiteral("now the chip's")));
        // One undo step brings the part's fuses back.
        doc().undo_stack()->undo();
        QCOMPARE(QString::fromStdString(doc().schematic().component(chip)->parameters.at("fuse_low")), QStringLiteral("E1"));
#endif
    }

    void atmega8_eeprom_of_an_unsaved_run_is_kept_on_save_and_shown()
    {
        // The owner's case (2026-11-02): example 50 opened from File > Examples
        // is a copy without a file; a run writes the EEPROM; saving the project
        // afterwards keeps it, and the Memory Viewer shows it.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/06_AVR_and_Arduino/50_ATmega8_serial_and_EEPROM.snx"), errors, warnings));
        model::Id chip = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            chip = c.designator == "U1" ? c.id : chip;
        }
        const std::string firmware = QFileInfo(QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/firmware/avr_serial/avr_serial.elf"))
                                         .absoluteFilePath()
                                         .toStdString();
        doc().apply(editing::set_parameter(doc().schematic(), chip, "firmware", firmware));
        auto settings = doc().schematic().settings();
        settings.speed = 0;
        doc().apply(editing::set_settings(doc().schematic(), settings));
        QStringList messages;
        QObject listening;
        connect(window_->run_controller(), &RunController::mcu_message, &listening,
            [&](model::Id, const QString& text) { messages << text; });
        auto port = [&] {
            for (const auto& p : window_->run_controller()->uart_ports()) {
                if (p.board == chip) {
                    return p;
                }
            }
            return RunController::UartPort{};
        };
        auto console = [&] {
            std::string bytes;
            window_->run_controller()->uart_received(port(), 0, bytes);
            return bytes;
        };
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(console().find("> ") != std::string::npos, 60000);
        window_->run_controller()->uart_send(port(), "ab?");
        QTRY_VERIFY_WITH_TIMEOUT(console().find("bytes: 3") != std::string::npos, 60000);
        QTest::qWait(50);
        window_->stop();
        QVERIFY(messages.join('\n').contains(QStringLiteral("kept when you save the project")));
        // The Memory Viewer shows the chip's EEPROM: the count 3 at address 0.
        window_->scene()->select_ids({chip});
        QPushButton* view = nullptr;
        QTRY_VERIFY((view = window_->properties()->findChild<QPushButton*>(QStringLiteral("view_eeprom"))) != nullptr);
        view->click();
        auto* viewer = window_->memory_viewer();
        QVERIFY(viewer->isVisible());
        QCOMPARE(viewer->bytes().size(), std::size_t{512});
        QCOMPARE(viewer->bytes()[0], std::uint8_t{3});
        viewer->close();
        // Saving the copy keeps what the run wrote, and saves the project with it.
        const QString project = dir_.filePath(QStringLiteral("unsaved/serial.snx"));
        QVERIFY(QDir().mkpath(QFileInfo(project).absolutePath()));
        QVERIFY(window_->save_to(project));
        QVERIFY(QFile::exists(dir_.filePath(QStringLiteral("unsaved/serial-U1-eeprom.bin"))));
        QCOMPARE(QString::fromStdString(doc().schematic().component(chip)->parameters.at("eeprom")), QStringLiteral("serial-U1-eeprom.bin"));
        QVERIFY(!doc().modified());
        // The next run continues the count.
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(console().find("> ") != std::string::npos, 60000);
        window_->run_controller()->uart_send(port(), "?");
        QTRY_VERIFY_WITH_TIMEOUT(console().find("bytes: 4") != std::string::npos, 60000);
        window_->stop();
#endif
    }

    void atmega8_keeps_its_eeprom_in_the_project()
    {
        // E-10, SN-258: what the firmware writes to the EEPROM is kept as
        // "<project>-U1-eeprom.bin", the chip's EEPROM for the next run.
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/06_AVR_and_Arduino/50_ATmega8_serial_and_EEPROM.snx"), errors, warnings));
        model::Id chip = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            chip = c.designator == "U1" ? c.id : chip;
        }
        QVERIFY(chip != model::no_id);
        const std::string firmware = QFileInfo(QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/firmware/avr_serial/avr_serial.elf"))
                                         .absoluteFilePath()
                                         .toStdString();
        doc().apply(editing::set_parameter(doc().schematic(), chip, "firmware", firmware));
        auto settings = doc().schematic().settings();
        settings.speed = 0;
        doc().apply(editing::set_settings(doc().schematic(), settings));
        QStringList messages;
        QObject listening;
        connect(window_->run_controller(), &RunController::mcu_message, &listening,
            [&](model::Id, const QString& text) { messages << text; });
        auto port_of = [&]() -> std::optional<RunController::UartPort> {
            for (const auto& port : window_->run_controller()->uart_ports()) {
                if (port.board == chip && port.uart == "usart") {
                    return port;
                }
            }
            return std::nullopt;
        };
        auto console = [&] {
            std::string bytes;
            if (const auto port = port_of()) {
                window_->run_controller()->uart_received(*port, 0, bytes);
            }
            return bytes;
        };
        auto session = [&](const std::string& typed, const std::string& wanted) {
            window_->run();
            QTRY_VERIFY_WITH_TIMEOUT(console().find("> ") != std::string::npos, 60000);
            window_->run_controller()->uart_send(*port_of(), typed);
            QTRY_VERIFY_WITH_TIMEOUT(console().find(wanted) != std::string::npos, 60000);
            QTest::qWait(50); // the EEPROM's write (8.4 ms) ends
            window_->stop();
        };
        QString error;
        const QString project = dir_.filePath(QStringLiteral("atmega8/serial.snx"));
        QVERIFY(QDir().mkpath(QFileInfo(project).absolutePath()));
        QVERIFY2(doc().save(project, error), qPrintable(error));
        session("ab?", "bytes: 3");
        QVERIFY(QFile::exists(dir_.filePath(QStringLiteral("atmega8/serial-U1-eeprom.bin"))));
        QCOMPARE(QString::fromStdString(doc().schematic().component(chip)->parameters.at("eeprom")),
            QStringLiteral("serial-U1-eeprom.bin"));
        QVERIFY(messages.join('\n').contains(QStringLiteral("now the chip's EEPROM")));
        // The next run continues the count.
        session("?", "bytes: 4");
#endif
    }

    void analyzer_stays_responsive_with_a_long_timebase()
    {
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        // 1 s/div shows 10 s: up to 100 000 samples per channel at the 100 us step.
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/01_Analog_circuits/02_RC_filter_with_pulse.snx"), errors, warnings));
        auto settings = doc().schematic().settings();
        settings.speed = 0; // as fast as possible
        doc().apply(editing::set_settings(doc().schematic(), settings));
        window_->show_analyzer();
        AnalyzerWindow* analyzer = window_->analyzer();
        analyzer->timebase()->setCurrentIndex(analyzer->timebase()->findData(1.0));
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->status().sim_time > 12.0, 120000);
        const auto& channels = window_->run_controller()->channels();
        QVERIFY(!channels.empty());
        const auto held = window_->run_controller()->samples(channels.front(), 0.0).size();
        qInfo("%.1f s simulated, %zu samples held per channel", window_->run_controller()->status().sim_time, held);
        QVERIFY(held > 90000);
        for (const int tab : {0, 1}) {
            analyzer->tabs()->setCurrentIndex(tab);
            QElapsedTimer timer;
            timer.start();
            for (int i = 0; i < 20; ++i) {
                analyzer->refresh();
                analyzer->repaint(); // drawing included
            }
            const double each = static_cast<double>(timer.elapsed()) / 20.0;
            QElapsedTimer paint_only;
            paint_only.start();
            for (int i = 0; i < 20; ++i) {
                analyzer->scope()->repaint();
            }
            qInfo("  scope repaint alone: %.1f ms", static_cast<double>(paint_only.elapsed()) / 20.0);
            paint_only.restart();
            for (int i = 0; i < 20; ++i) {
                analyzer->repaint();
            }
            qInfo("  window repaint alone: %.1f ms", static_cast<double>(paint_only.elapsed()) / 20.0);
            qInfo("analyzer refresh at 1 s/div, %s tab: %.1f ms", tab == 0 ? "Scope" : "Logic", each);
            QVERIFY(each < 80.0); // 16 ms on the owner's laptop, 130 ms before the fix
        }
        window_->stop();
#endif
    }

    void analyzer_fills_its_window_at_a_1_us_step()
    {
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        // Owner's report of 2026-12-03: example 02 at a 1 us step, 50 ms/div,
        // triggered, drew only the last 0.2 s (200 000 samples). The plot now
        // reaches back through the envelope of the dropped samples (AN-09).
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(
            QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/01_Analog_circuits/02_RC_filter_with_pulse.snx"), errors, warnings));
        auto settings = doc().schematic().settings();
        settings.max_step = 1e-6;
        settings.speed = 0.0;
        doc().apply(editing::set_settings(doc().schematic(), settings));
        window_->show_analyzer();
        AnalyzerWindow* analyzer = window_->analyzer();
        analyzer->set_timebase(0.05);
        analyzer->set_triggered(true);
        analyzer->set_trigger(0, 1.0, true, 0); // the 2 Hz pulse's rising edges
        window_->run();
        QElapsedTimer wall;
        wall.start();
        while (window_->run_controller()->status().sim_time < 1.3 && wall.elapsed() < 120000) {
            QTest::qWait(40);
        }
        window_->run_controller()->pause_or_resume();
        QTRY_COMPARE_WITH_TIMEOUT(window_->run_controller()->state(), sim::RunState::Paused, 5000);
        const double now = window_->run_controller()->status().sim_time;
        // The full-resolution samples cover the last 0.2 s only.
        const auto full = window_->run_controller()->samples(window_->run_controller()->channels()[0], 0.0);
        QVERIFY(!full.empty());
        QVERIFY2(full.front().time > now - 0.25, qPrintable(QStringLiteral("full from %1 s").arg(full.front().time)));
        analyzer->refresh();
        const double start = analyzer->scope()->window_start();
        const double end = analyzer->scope()->window_end();
        QVERIFY(std::abs((end - start) - 0.5) < 1e-6);
        QVERIFY2(start < now - 0.3, qPrintable(QStringLiteral("window %1-%2 s at %3 s").arg(start).arg(end).arg(now)));
        const auto& traces = analyzer->scope()->traces();
        QCOMPARE(traces.size(), std::size_t{2});
        for (const auto& trace : traces) {
            QVERIFY(!trace.samples.empty());
            // Data from the left edge of the window to its right edge.
            QVERIFY2(trace.samples.front().time <= start + 0.005,
                qPrintable(QStringLiteral("%1 starts at %2 s, window %3 s").arg(trace.name).arg(trace.samples.front().time).arg(start)));
            QVERIFY(trace.samples.back().time >= std::min(end, now) - 0.005);
        }
        // The pulse keeps its levels and the RC its charge curve.
        double low = 9;
        double high = -9;
        for (const auto& s : traces[0].samples) {
            if (s.time >= start && s.time <= end) {
                low = std::min(low, s.value);
                high = std::max(high, s.value);
            }
        }
        QVERIFY(std::abs(low) < 1e-3);
        QVERIFY(std::abs(high - 5.0) < 1e-3);
        window_->stop();
#endif
    }

    void scrolling_traces_do_not_tremble()
    {
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        // Owner's report of 2026-10-19: example 03 at 1 s/div, the potentiometer moving.
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/01_Analog_circuits/03_Potentiometer_and_meters.snx"), errors, warnings));
        model::Id pot = model::no_id;
        for (const auto& c : doc().schematic().components()) {
            if (c.type == "potentiometer") {
                pot = c.id;
            }
        }
        window_->show_analyzer();
        AnalyzerWindow* analyzer = window_->analyzer();
        analyzer->timebase()->setCurrentIndex(analyzer->timebase()->findData(1.0));
        window_->run();
        QElapsedTimer wall;
        wall.start();
        int k = 0;
        // Past 10 s the window scrolls.
        while (window_->run_controller()->status().sim_time < 11.5 && wall.elapsed() < 60000) {
            QTest::qWait(40);
            window_->run_controller()->set_control(pot, 0.5 + 0.4 * std::sin(k++ * 0.2));
        }
        analyzer->refresh();
        const auto first = analyzer->scope()->traces();
        const double first_start = analyzer->scope()->window_start();
        QTest::qWait(300);
        analyzer->refresh();
        const auto second = analyzer->scope()->traces();
        const double start = analyzer->scope()->window_start();
        const double end = analyzer->scope()->window_end();
        QVERIFY(start > first_start); // it scrolled
        // The window starts on a pixel boundary of the plot.
        const double pixel = (end - start) / analyzer->scope()->plot_rect().width();
        QVERIFY(std::abs(start / pixel - std::round(start / pixel)) < 1e-6);
        // The stretch both frames show was thinned the same way.
        QVERIFY(!first.empty() && !second.empty());
        std::map<double, double> before;
        for (const auto& s : first[0].samples) {
            before[s.time] = s.value;
        }
        int compared = 0;
        int different = 0;
        for (const auto& s : second[0].samples) {
            if (s.time < start + 0.1 || s.time > first[0].samples.back().time - 0.1) {
                continue;
            }
            ++compared;
            const auto it = before.find(s.time);
            different += it == before.end() || it->second != s.value;
        }
        qInfo("%d samples compared, %d different", compared, different);
        QVERIFY(compared > 100);
        QCOMPARE(different, 0);
        window_->stop();
#endif
    }

    void trigger_point_is_marked_and_auto_runs_free_without_trigger()
    {
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        // Owner's report of 2026-10-19: with long timebases the triggered display
        // stood still on an old frame and showed no trigger point.
        auto run_triggered = [&](const char* example, double level) {
            QStringList errors;
            QStringList warnings;
            QVERIFY(doc().open_copy(QString::fromUtf8(SIMNODUS_TEST_EXAMPLES_DIR) + QLatin1Char('/') + QLatin1String(example),
                errors, warnings));
            auto settings = doc().schematic().settings();
            settings.speed = 0;
            doc().apply(editing::set_settings(doc().schematic(), settings));
            window_->show_analyzer();
            AnalyzerWindow* analyzer = window_->analyzer();
            analyzer->timebase()->setCurrentIndex(analyzer->timebase()->findData(0.1)); // 100 ms/div
            analyzer->findChild<QComboBox*>(QStringLiteral("scopeMode"))->setCurrentIndex(1);
            const auto level_box = analyzer->findChildren<QDoubleSpinBox*>();
            for (auto* box : level_box) {
                if (box->value() == 1.0 && box->decimals() == 4) {
                    box->setValue(level);
                }
            }
            window_->run();
            QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->status().sim_time > 4.0, 60000);
            analyzer->refresh();
        };
        // A 2 Hz pulse crosses 2.5 V twice a period: triggered frames with the T marker.
        run_triggered("01_Analog_circuits/02_RC_filter_with_pulse.snx", 2.5);
        auto* scope = window_->analyzer()->scope();
        QVERIFY(scope->trigger_point().has_value());
        QVERIFY(*scope->trigger_point() >= scope->window_start() && *scope->trigger_point() <= scope->window_end());
        QVERIFY(scope->trigger_state().startsWith(QStringLiteral("Triggered at")));
        // It stays triggered: new crossings keep arriving (no alternation with free running).
        for (int i = 0; i < 10; ++i) {
            QTest::qWait(200);
            window_->analyzer()->refresh();
            QVERIFY2(scope->trigger_state().startsWith(QStringLiteral("Triggered at")), qPrintable(scope->trigger_state()));
        }
        window_->stop();
        // Steady voltages never cross 100 V: Auto runs free instead of standing still.
        run_triggered("01_Analog_circuits/03_Potentiometer_and_meters.snx", 100.0);
        QVERIFY(!scope->trigger_point().has_value());
        QVERIFY(scope->trigger_state().contains(QStringLiteral("running free")));
        // It moves on (a slow CI runner may need more than one display refresh).
        const double end = scope->window_end();
        QTRY_VERIFY_WITH_TIMEOUT((window_->analyzer()->refresh(), scope->window_end() > end), 5000);
        window_->stop();
#endif
    }

    void pause_button_shows_the_pause_and_live_values_scroll()
    {
        // Live values of a board (many pins) scroll inside the panel.
        auto* live = window_->properties()->findChild<QScrollArea*>(QStringLiteral("liveValuesScroll"));
        QVERIFY(live);
        QVERIFY(live->widget() && live->widget()->objectName() == QStringLiteral("liveValues"));
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/01_Analog_circuits/03_Potentiometer_and_meters.snx"), errors, warnings));
        auto* pause = window_->findChild<QAction*>(QStringLiteral("pauseAction"));
        QVERIFY(pause && pause->isCheckable());
        window_->run();
        QTRY_VERIFY(window_->run_controller()->state() == sim::RunState::Running);
        QVERIFY(!pause->isChecked());
        pause->trigger();
        QTRY_VERIFY(window_->run_controller()->state() == sim::RunState::Paused);
        QTRY_VERIFY(pause->isChecked()); // pressed while paused
        pause->trigger();
        QTRY_VERIFY(window_->run_controller()->state() == sim::RunState::Running);
        QTRY_VERIFY(!pause->isChecked());
        window_->stop();
        QVERIFY(!pause->isChecked());
#endif
    }

    void dark_theme_applies_at_once_and_is_remembered()
    {
        // View > Theme (SN-162): the colors change while the window is open.
        auto* dark = window_->findChild<QAction*>(QStringLiteral("theme_dark"));
        auto* light = window_->findChild<QAction*>(QStringLiteral("theme_light"));
        auto* system = window_->findChild<QAction*>(QStringLiteral("theme_system"));
        QVERIFY(dark && light && system);
        dark->trigger();
        QVERIFY(theme::dark());
        QCOMPARE(settings_->value(QStringLiteral("theme")).toString(), QStringLiteral("dark"));
        QVERIFY(theme::canvas_background.lightness() < 60);
        QVERIFY(theme::ink.lightness() > 180);
        QVERIFY(qApp->palette().color(QPalette::Window).lightness() < 80);
        // Drawing still works with the dark colors.
        place("resistor", {0, 0});
        QVERIFY(!view()->grab().isNull());
        light->trigger();
        QVERIFY(!theme::dark());
        QVERIFY(theme::canvas_background.lightness() > 200);
        QCOMPARE(settings_->value(QStringLiteral("theme")).toString(), QStringLiteral("light"));
        system->trigger();
        QVERIFY(!settings_->contains(QStringLiteral("theme")));
        theme::apply(*qApp); // the other tests expect the light colors
    }

    void language_choice_is_saved_and_the_translation_is_complete()
    {
        // Tools > Language keeps the choice for the next start (UI-16).
        QAction* portuguese = nullptr;
        QAction* system = nullptr;
        for (auto* action : window_->findChildren<QAction*>()) {
            if (action->isCheckable() && action->data().toString() == QStringLiteral("pt_BR")) {
                portuguese = action;
            }
            if (action->isCheckable() && action->data().isValid() && action->data().toString().isEmpty()
                && action->text().contains(QStringLiteral("System"))) {
                system = action;
            }
        }
        QVERIFY(portuguese && system);
        portuguese->trigger();
        QCOMPARE(settings_->value(QStringLiteral("language")).toString(), QStringLiteral("pt_BR"));
        system->trigger();
        QVERIFY(!settings_->contains(QStringLiteral("language")));
#ifdef SIMNODUS_TEST_TRANSLATIONS_DIR
        // The built translation loads and translates the interface and the library.
        QTranslator translator;
        QVERIFY(translator.load(QStringLiteral(SIMNODUS_TEST_TRANSLATIONS_DIR "/simnodus_pt_BR.qm")));
        QCOMPARE(translator.translate("MainWindow", "&File"), QStringLiteral("&Arquivo"));
        QCOMPARE(translator.translate("ComponentLibrary", "Resistor"), QStringLiteral("Resistor"));
        QCOMPARE(translator.translate("ComponentLibrary", "Potentiometer"), QStringLiteral("PotenciÃ´metro"));
#endif
    }

    void logic_lanes_show_the_pins_that_change()
    {
#if !defined(SIMNODUS_TEST_NGSPICE_LIBRARY)
        QSKIP("No ngspice configured for this build.");
#else
        QStringList errors;
        QStringList warnings;
        QVERIFY(doc().open_copy(QStringLiteral(SIMNODUS_TEST_EXAMPLES_DIR "/03_Blue_Pill_STM32F103/07_Blue_Pill_blink.snx"), errors, warnings));
        window_->show_analyzer();
        AnalyzerWindow* analyzer = window_->analyzer();
        analyzer->timebase()->setCurrentIndex(analyzer->timebase()->findData(0.5)); // 500 ms/div
        analyzer->tabs()->setCurrentIndex(1); // the lanes are read while the Logic tab is shown
        window_->run();
        // 32 pin lanes plus V(PA0); the blinking pins appear without being chosen.
        QTRY_VERIFY_WITH_TIMEOUT(analyzer->lane_list()->count() == 33, 150000);
        auto lane_index = [analyzer](const QString& title) {
            const auto& lanes = analyzer->logic()->lanes();
            for (std::size_t i = 0; i < lanes.size(); ++i) {
                if (lanes[i].title == title) {
                    return static_cast<int>(i);
                }
            }
            return -1;
        };
        QTRY_VERIFY_WITH_TIMEOUT(lane_index(QStringLiteral("U1.PC13")) >= 0 && lane_index(QStringLiteral("U1.PA3")) >= 0,
            60000); // PA3 first changes at 4 s of simulated time
        QCOMPARE(analyzer->lane_list()->item(0)->text(), QStringLiteral("U1.PA0")); // natural pin order
        QVERIFY(lane_index(QStringLiteral("U1.PB12")) < 0); // unused pins stay hidden
        const int pc13 = lane_index(QStringLiteral("U1.PC13"));
        QTRY_VERIFY_WITH_TIMEOUT(analyzer->logic()->visible_transitions(pc13).size() >= 2, 60000);
        // Below the lanes: only the cursors, their distance (period) and its inverse (frequency).
        QVERIFY(analyzer->transitions()->text().contains(QStringLiteral("Cursors")));
        analyzer->scope()->set_cursors_enabled(true);
        analyzer->scope()->set_cursor(0, 1.0);
        analyzer->scope()->set_cursor(1, 1.5);
        QTRY_VERIFY(analyzer->transitions()->text().contains(QStringLiteral("period")));
        QVERIFY(analyzer->transitions()->text().contains(QStringLiteral("(frequency) 2Hz")));
        // Only the checked lanes go to the VCD file (AN-10).
        const QString vcd = dir_.filePath(QStringLiteral("lanes.vcd"));
        QString error;
        QVERIFY2(analyzer->export_vcd(vcd, error), qPrintable(error));
        QFile exported(vcd);
        QVERIFY(exported.open(QIODevice::ReadOnly));
        const QString text = QString::fromUtf8(exported.readAll());
        QVERIFY(text.contains(QStringLiteral("$timescale 1 ns $end")));
        QVERIFY(text.contains(QStringLiteral(" U1_PC13 $end")));
        QVERIFY(text.contains(QStringLiteral(" U1_PA3 $end")));
        QVERIFY(!text.contains(QStringLiteral("U1_PB12")));
        QVERIFY(!text.contains(QStringLiteral("V_PA0")));
        QVERIFY(text.count(QLatin1Char('#')) >= 3); // dump start and at least two changes
        window_->stop();
#endif
    }

    void probes_are_dragged_to_another_wire_or_pin()
    {
        const model::Id r1 = place("resistor", {0, 0}); // pins at (0,-3) and (0,3)
        const model::Id r2 = place("resistor", {10, 0});
        model::Id wire = model::no_id;
        doc().apply(editing::add_wire(doc().id_source(), {{0, 3}, {0, 6}, {10, 6}, {10, 3}}, &wire));
        model::Probe voltage;
        voltage.kind = model::ProbeKind::Voltage;
        voltage.target = {r1, "1", {0, -3}};
        voltage.color = "#1f77b4";
        model::Id probe = model::no_id;
        doc().apply(editing::add_probe(doc().id_source(), voltage, &probe));
        model::Probe current = voltage;
        current.kind = model::ProbeKind::Current;
        current.target = {r2, "1", {10, -3}};
        model::Id current_probe = model::no_id;
        doc().apply(editing::add_probe(doc().id_source(), current, &current_probe));

        auto drag = [this](model::Id id, model::Point to) {
            const QPoint from = view()->mapFromScene(window_->scene()->item_of(id)->sceneBoundingRect().center());
            QTest::mousePress(view()->viewport(), Qt::LeftButton, Qt::NoModifier, from);
            move_to(to, Qt::LeftButton);
            QTest::mouseRelease(view()->viewport(), Qt::LeftButton, Qt::NoModifier, at(to));
        };
        // A voltage probe moves from R1's pin to a point on the wire.
        drag(probe, {5, 6});
        const auto* moved = doc().schematic().probe(probe);
        QVERIFY(moved);
        QCOMPARE(moved->target.item, wire);
        QVERIFY(moved->target.pin.empty());
        QCOMPARE(moved->kind, model::ProbeKind::Voltage);
        QCOMPARE(moved->color, std::string("#1f77b4"));
        doc().undo_stack()->undo();
        QCOMPARE(doc().schematic().probe(probe)->target.item, r1);

        // A current probe refuses a wire but moves to another pin.
        drag(current_probe, {5, 6});
        QCOMPARE(doc().schematic().probe(current_probe)->target.item, r2);
        drag(current_probe, {10, 3});
        QCOMPARE(doc().schematic().probe(current_probe)->target.pin, std::string("2"));
        QCOMPARE(doc().schematic().probe(current_probe)->kind, model::ProbeKind::Current);
    }

    void external_control_edits_the_document_with_undo()
    {
        const auto hello = control("hello");
        QVERIFY(hello.is_object());
        QCOMPARE(hello["window"].get<bool>(), true);
        control_rc();
        QCOMPARE(doc().schematic().components().size(), std::size_t{4});
        QCOMPARE(doc().undo_stack()->count(), 8); // one step per command
        QVERIFY(window_->isWindowModified());
        // The last change is selected on the canvas.
        const auto* r1 = doc().schematic().component_by_designator("R1");
        QVERIFY(control("component.set", {{"component", "R1"}, {"parameters", {{"R", "2k"}}}}).is_object());
        QCOMPARE(window_->scene()->selected_ids(), (std::set<model::Id>{r1->id}));
        QCOMPARE(doc().schematic().component(r1->id)->parameters.at("R"), std::string("2k"));
        QCOMPARE(control("edit.undo")["undone"].get<bool>(), true);
        QCOMPARE(doc().schematic().component(r1->id)->parameters.at("R"), std::string("1k"));
        // Unsaved changes are not dropped unless asked.
        QVERIFY(control("project.new").is_null());
        QCOMPARE(last_reply_["error"]["code"].get<std::string>(), std::string("blocked"));
        QCOMPARE(doc().schematic().components().size(), std::size_t{4});
        const QString file = dir_.filePath(QStringLiteral("controlled.snx"));
        QVERIFY(control("project.save", {{"path", file.toStdString()}}).is_object());
        QVERIFY(!window_->isWindowModified());
        QCOMPARE(doc().file_path(), file);
        QVERIFY(control("project.new").is_object());
        QVERIFY(doc().schematic().components().empty());
        QVERIFY(control("project.open", {{"path", file.toStdString()}}).is_object());
        QCOMPARE(doc().schematic().components().size(), std::size_t{4});
        // The window's own commands.
        QVERIFY(control("view.caption", {{"text", "Step 1: the source"}})["shown"].get<bool>());
        auto* caption = view()->viewport()->findChild<QLabel*>(QStringLiteral("controlCaption"));
        QVERIFY(caption && caption->isVisible());
        QCOMPARE(caption->text(), QStringLiteral("Step 1: the source"));
        QVERIFY(control("view.caption", {{"text", ""}}).is_object());
        QVERIFY(!caption->isVisible());
        QCOMPARE(control("view.pace", {{"ms", 50}})["ms"].get<int>(), 50);
        QElapsedTimer paced;
        paced.start();
        QVERIFY(control("items.move", {{"items", {"C1"}}, {"by", {2, 0}}}).is_object());
        QVERIFY(paced.elapsed() >= 40);
        QVERIFY(control("view.show", {{"items", {"V1"}}})["selected"].get<int>() == 1);
        QVERIFY(control("view.show", {{"items", {"X9"}}}).is_null());
        // A grid area framed in the left half of the canvas, before anything is placed there.
        QVERIFY(control("view.fit", {{"area", {40, 40, 60, 50}}, {"region", {0, 0, 0.5, 1}}})["zoom"].get<double>() > 0);
        const QRect canvas = view()->viewport()->rect();
        const QPoint middle = view()->mapFromScene(QPointF(50 * SchematicView::grid, 45 * SchematicView::grid));
        QVERIFY2(std::abs(middle.x() - canvas.width() / 4) <= 2, qPrintable(QString::number(middle.x())));
        QVERIFY(std::abs(middle.y() - canvas.height() / 2) <= 2);
        QVERIFY(control("view.fit", {{"region", {0.6, 0, 0.6, 1}}}).is_null());
        QCOMPARE(last_reply_["error"]["code"].get<std::string>(), std::string("invalid-argument"));
        QVERIFY(control("view.fit").is_object());
        const auto help = control("help");
        QVERIFY(std::any_of(help["commands"].begin(), help["commands"].end(),
            [](const automation::json& c) { return c["command"] == "view.caption"; }));
    }

    void external_control_shows_the_hand()
    {
        // SN-238: captions and key badges placed, a drawn pointer, outlines,
        // screen positions, and edits through the real widgets.
        control_rc();
        QVERIFY(control("view.caption", {{"text", "Top"}, {"position", "top"}, {"size", 2}})["shown"].get<bool>());
        auto* caption = view()->viewport()->findChild<QLabel*>(QStringLiteral("controlCaption"));
        QVERIFY(caption && caption->y() < view()->viewport()->height() / 3);
        QVERIFY(control("view.caption", {{"text", "x"}, {"position", "left"}}).is_null());
        QCOMPARE(last_reply_["error"]["code"].get<std::string>(), std::string("invalid-argument"));
        QVERIFY(control("view.keys", {{"keys", "Ctrl+R"}, {"position", "bottom-right"}})["shown"].get<bool>());
        auto* keys = view()->viewport()->findChild<QLabel*>(QStringLiteral("controlKeys"));
        QVERIFY(keys && keys->isVisible());
        QCOMPARE(keys->text(), QStringLiteral("Ctrl+R"));
        QVERIFY(keys->x() > view()->viewport()->width() / 2);

        auto state = control("view.pointer", {{"to", "R1.2"}, {"ms", 50}, {"click", 1}});
        QVERIFY2(state.is_object(), last_reply_.dump().c_str());
        QVERIFY(state["shown"].get<bool>());
        const auto located = control("view.locate", {{"targets", {"R1.2", "R1", {{"action", "Wire"}}, {{"part", "Resistor"}},
                                                                    {{"widget", "components"}}}}});
        QVERIFY2(located.is_object(), last_reply_.dump().c_str());
        QCOMPARE(located["targets"].size(), std::size_t{5});
        QVERIFY(state["point"] == located["targets"][0]["point"]);
        const auto& wire_button = located["targets"][2];
        const double scale = wire_button["scale"].get<double>();
        QVERIFY(std::abs(wire_button["physical_rect"][2].get<double>() - wire_button["rect"][2].get<double>() * scale) <= 1);
        QVERIFY(control("view.locate", {{"targets", {{{"widget", "nowhere"}}}}}).is_null());
        QVERIFY(control("view.highlight", {{"target", {{"widget", "components"}}}, {"seconds", 0}})["shown"].get<bool>());
        QVERIFY(control("view.highlight", {{"hide", true}}).is_object());
        QVERIFY(!control("view.pointer", {{"hide", true}})["shown"].get<bool>());

        // A resistor placed by hand: the R key, the part follows the pointer, a click drops it.
        const auto parts = doc().schematic().components().size();
        auto pressed = control("ui.key", {{"keys", "R"}});
        QVERIFY2(pressed.is_object(), last_reply_.dump().c_str());
        QCOMPARE(pressed["action"].get<std::string>(), std::string("Resistor"));
        QVERIFY(control("ui.move", {{"to", {30, 10}}, {"ms", 60}}).is_object());
        QVERIFY(control("ui.click", {{"target", {30, 10}}, {"ms", 30}}).is_object());
        QTRY_COMPARE(doc().schematic().components().size(), parts + 1);
        QVERIFY(control("ui.key", {{"keys", "Escape"}, {"show", false}}).is_object());
        // A wire from pin to pin with the Wire button.
        const auto wires = doc().schematic().wires().size();
        QVERIFY(control("ui.click", {{"target", {{"action", "Wire"}}}, {"ms", 30}}).is_object());
        QTRY_COMPARE(view()->tool(), Tool::Wire);
        const auto& placed = doc().schematic().components().back();
        QVERIFY(control("ui.click", {{"target", placed.designator + ".2"}, {"ms", 30}}).is_object());
        QVERIFY(control("ui.click", {{"target", "C1.1"}, {"ms", 30}}).is_object());
        QTRY_COMPARE(doc().schematic().wires().size(), wires + 1);
        QVERIFY(control("ui.key", {{"keys", "Escape"}, {"show", false}}).is_object());
        // Typing into the Components search filters the tree; a double-click on an entry starts placing it.
        QVERIFY(control("ui.type", {{"target", {{"widget", "search"}}}, {"text", "capac"}, {"ms", 5}}).is_object());
        QCOMPARE(window_->components()->search_field()->text(), QStringLiteral("capac"));
        QVERIFY(control("ui.click", {{"target", {{"part", "Capacitor"}}}, {"count", 2}, {"ms", 30}}).is_object());
        QTRY_VERIFY(view()->tool() != Tool::Select);
        QVERIFY(control("ui.key", {{"keys", "Escape"}, {"show", false}}).is_object());
        // A value typed into Properties and Enter.
        const auto* r1 = doc().schematic().component_by_designator("R1");
        window_->scene()->select_ids({r1->id});
        QTRY_VERIFY(window_->properties()->findChild<QLineEdit*>(QStringLiteral("parameter_R")));
        const auto typed = control("ui.type", {{"target", {{"field", "Resistance"}}}, {"text", "2k2"}, {"ms", 5}, {"enter", true}});
        QVERIFY2(typed.is_object(), last_reply_.dump().c_str());
        QTRY_COMPARE(doc().schematic().component(r1->id)->parameters.at("R"), std::string("2k2"));
        QVERIFY(control("ui.click", {{"target", {{"field", "Nothing"}}}}).is_null());
        QCOMPARE(last_reply_["error"]["code"].get<std::string>(), std::string("not-found"));
        QVERIFY(control("ui.key", {{"keys", ""}}).is_null());
        control("view.pointer", {{"hide", true}});
        control("view.caption", {{"text", ""}, {"position", "bottom"}});
    }

    void external_control_lays_out_the_window_for_recordings()
    {
        // SN-239: a smooth camera, panels, the interface's text size, read-only dialogs.
        control_rc();
        QVERIFY(control("view.fit").is_object());
        const double fitted = view()->zoom();
        QVERIFY(control("view.fit", {{"area", {40, 40, 60, 50}}}).is_object());
        const double near = view()->zoom();
        QElapsedTimer glide;
        glide.start();
        const auto fit = control("view.fit", {{"ms", 300}});
        QVERIFY2(fit.is_object(), last_reply_.dump().c_str());
        QVERIFY(glide.elapsed() >= 280); // the command waits for the camera
        QTRY_VERIFY(std::abs(view()->zoom() - fitted) < 1e-6);
        QVERIFY(std::abs(near - fitted) > 1e-3);
        QVERIFY(control("view.show", {{"items", {"C1"}}, {"ms", 100}})["selected"].get<int>() == 1);

        auto panels = control("view.panels", {{"components", false}, {"messages", true}});
        QVERIFY2(panels.is_object(), last_reply_.dump().c_str());
        QVERIFY(!panels["components"].get<bool>());
        QVERIFY(!window_->panel_visible(Panel::Components));
        QVERIFY(window_->panel_visible(Panel::Messages));
        panels = control("view.panels", {{"focus", true}});
        QVERIFY(panels["focus"].get<bool>());
        control("view.panels", {{"focus", false}, {"components", true}, {"messages", false}});
        QVERIFY(window_->panel_visible(Panel::Components));
        QVERIFY(control("view.panels", {{"messages", "yes"}}).is_null());

        const double points = QApplication::font().pointSizeF();
        QVERIFY(std::abs(control("view.font", {{"scale", 1.5}})["points"].get<double>() - points * 1.5) < 0.01);
        QVERIFY(std::abs(QApplication::font().pointSizeF() - points * 1.5) < 0.01);
        control("view.font", {{"scale", 1}});
        QVERIFY(std::abs(QApplication::font().pointSizeF() - points) < 0.01);

        QVERIFY(control("view.dialog", {{"name", "shortcuts"}})["shown"].get<bool>());
        QPointer<QDialog> dialog = window_->findChild<QDialog*>(QStringLiteral("controlDialog"));
        QVERIFY(dialog && dialog->isVisible() && dialog->findChild<QTableWidget*>(QStringLiteral("shortcutTable")));
        QVERIFY(control("view.dialog", {{"name", "about"}}).is_null()); // one at a time
        QVERIFY(control("view.dialog", {{"show", false}})["closed"].get<bool>());
        QTRY_VERIFY(!dialog); // deleted on close
        QVERIFY(control("view.dialog", {{"name", "settings"}}).is_null());

        // SN-240: an untitled project shows the name a recording gives it.
        QVERIFY(control("project.new", {{"discard", true}, {"name", "RC filter"}}).is_object());
        QVERIFY(window_->windowTitle().startsWith(QStringLiteral("RC filter")));
        QVERIFY(control("project.new", {{"discard", true}}).is_object());
        QVERIFY(!window_->windowTitle().startsWith(QStringLiteral("RC filter")));
    }

    void external_control_runs_show_in_the_window()
    {
        if (!engine_available()) {
            QSKIP("ngspice not available");
        }
        control_rc();
        const auto run = control("sim.run",
            {{"mode", "interactive"}, {"duration", "40m"}, {"speed", 0}, {"signals", {"V(OUT)"}}, {"keep", true}});
        QVERIFY2(run.is_object(), last_reply_.dump().c_str());
        QVERIFY(std::abs(run["signals"][0]["frequency"].get<double>() - 100.0) < 2.0);
        // The window's run controller ran it, so the canvas and the analyzer have it.
        QVERIFY(window_->run_controller()->active());
        QCOMPARE(window_->run_controller()->state(), sim::RunState::Paused);
        QVERIFY(window_->run_controller()->status().sim_time >= 0.04);
        QVERIFY(control("sim.read").is_object());
        // A run the user starts replaces the agent's.
        window_->stop();
        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(window_->run_controller()->active(), 5000);
        QVERIFY(control("sim.read").is_null());
        QCOMPARE(last_reply_["error"]["code"].get<std::string>(), std::string("not-running"));
        window_->stop();
        // A change of the circuit's structure stops a run, as in the window.
        QVERIFY(control("sim.start", {{"signals", {"V(OUT)"}}}).is_object());
        QVERIFY(window_->run_controller()->active());
        QVERIFY(control("component.add", {{"type", "resistor"}, {"at", {30, 0}}}).is_object());
        QVERIFY(!window_->run_controller()->active());
    }

    void external_control_sets_the_analyzer()
    {
        if (!engine_available()) {
            QSKIP("ngspice not available");
        }
        control_rc();
        QVERIFY(control("probe.add", {{"at", "C1.1"}}).is_object());
        QVERIFY(control("probe.add", {{"at", "V1.-"}}).is_object()); // ground: a channel without range
        QVERIFY(control("view.analyzer", {{"show", true}}).is_object());
        const auto run = control("sim.run",
            {{"mode", "interactive"}, {"duration", "40m"}, {"speed", 0}, {"signals", {"V(OUT)"}}, {"keep", true}});
        QVERIFY2(run.is_object(), last_reply_.dump().c_str());
        auto* analyzer = window_->analyzer();
        QTRY_VERIFY(analyzer->isVisible());
        auto state = control("analyzer.set");
        QVERIFY2(state.is_object(), last_reply_.dump().c_str());
        QCOMPARE(state["channels"].size(), std::size_t{2});
        const std::string out = state["channels"][0]["name"].get<std::string>();
        const std::string flat = state["channels"][1]["name"].get<std::string>();

        // A channel at 0 V takes its unit's scale instead of a tiny one.
        state = control("analyzer.autoscale");
        QVERIFY(state["channels"][1]["auto"].get<bool>());
        QCOMPARE(state["channels"][1]["scale"].get<double>(), state["channels"][0]["scale"].get<double>());

        state = control("analyzer.set",
            {{"tab", "logic"}, {"timebase", "2m"}, {"mode", "triggered"},
                {"trigger", {{"source", out}, {"level", "500m"}, {"slope", "falling"}, {"sweep", "normal"}}},
                {"channels", {{out, {{"scale", 0.5}, {"offset", 1}}}, {flat, {{"visible", false}}}}},
                {"select", flat}, {"lanes", {out}}, {"threshold", 0.4}, {"panel", false}});
        QVERIFY2(state.is_object(), last_reply_.dump().c_str());
        QCOMPARE(analyzer->tabs()->currentIndex(), 1);
        QCOMPARE(state["timebase"].get<double>(), 2e-3);
        QCOMPARE(state["mode"].get<std::string>(), std::string("triggered"));
        QCOMPARE(state["trigger"]["source"].get<std::string>(), out);
        QCOMPARE(state["trigger"]["level"].get<double>(), 0.5);
        QCOMPARE(state["trigger"]["slope"].get<std::string>(), std::string("falling"));
        QCOMPARE(state["trigger"]["sweep"].get<std::string>(), std::string("normal"));
        QCOMPARE(state["channels"][0]["scale"].get<double>(), 0.5);
        QVERIFY(!state["channels"][0]["auto"].get<bool>());
        QCOMPARE(state["channels"][0]["offset"].get<double>(), 1.0);
        QVERIFY(!state["channels"][1]["visible"].get<bool>());
        QCOMPARE(state["select"].get<std::string>(), flat);
        QVERIFY(state["lanes"] == automation::json::array({out})); // a probe in the Logic tab without a click
        QCOMPARE(state["threshold"].get<double>(), 0.4);
        QVERIFY(!state["panel"].get<bool>());
        QVERIFY(analyzer->findChild<QWidget*>(QStringLiteral("analyzerControls"))->isHidden());
        // Wrong arguments change nothing.
        QVERIFY(control("analyzer.set", {{"tab", "scope"}, {"channels", {{"V(NOPE)", {{"visible", true}}}}}}).is_null());
        QCOMPARE(last_reply_["error"]["code"].get<std::string>(), std::string("not-found"));
        QCOMPARE(analyzer->tabs()->currentIndex(), 1);
        QVERIFY(control("analyzer.set", {{"mode", "sideways"}}).is_null());
        QCOMPARE(last_reply_["error"]["code"].get<std::string>(), std::string("invalid-argument"));

        // The run is paused: the time axis zooms (a command, the wheel on the scope and on the lanes).
        QVERIFY(state["navigable"].get<bool>());
        state = control("analyzer.set", {{"tab", "scope"}, {"window", {0.010, 0.012}}, {"cursors", {0.0105, 0.011}}});
        QVERIFY2(state.is_object(), last_reply_.dump().c_str());
        QCOMPARE(state["window"][0].get<double>(), 0.010);
        QCOMPARE(state["window"][1].get<double>(), 0.012);
        QVERIFY(state["cursors"]["on"].get<bool>());
        QCOMPARE(state["cursors"]["a"].get<double>(), 0.0105);
        auto* scope = analyzer->scope();
        const QPointF middle = scope->plot_rect().center();
        QWheelEvent in(middle, scope->mapToGlobal(middle), {}, {0, 120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(scope, &in);
        QVERIFY(scope->window_end() - scope->window_start() < 0.0019);
        QVERIFY(scope->window_start() > 0.010 && scope->window_end() < 0.012);
        analyzer->set_tab(1);
        auto* lanes = analyzer->logic();
        const double before = scope->window_end() - scope->window_start();
        const QPointF lane_point(lanes->width() * 0.6, 20);
        QWheelEvent out_event(lane_point, lanes->mapToGlobal(lane_point), {}, {0, -120}, Qt::NoButton, Qt::NoModifier,
            Qt::NoScrollPhase, false);
        QApplication::sendEvent(lanes, &out_event);
        QVERIFY(scope->window_end() - scope->window_start() > before * 1.1);

        // Autoscale gives every channel back its automatic scale; the panel and the lanes come back.
        state = control("analyzer.autoscale");
        QVERIFY(state["channels"][0]["auto"].get<bool>());
        state = control("analyzer.set", {{"panel", true}, {"lanes", "auto"}, {"display", "stop"}});
        QVERIFY(state["panel"].get<bool>());
        QCOMPARE(state["display"].get<std::string>(), std::string("stop"));
        window_->stop();
        analyzer->set_display_stopped(false);
        QVERIFY(control("analyzer.set", {{"window", {0, 1}}}).is_null());
        QCOMPARE(last_reply_["error"]["code"].get<std::string>(), std::string("blocked"));
        analyzer->hide();
    }

    void external_control_listens_on_a_local_endpoint()
    {
        const QString name = QStringLiteral("simnodus-test-%1").arg(QCoreApplication::applicationPid());
        QString error;
        QVERIFY2(window_->control()->listen(error, name), qPrintable(error));
        QVERIFY(window_->control()->listening());
        // A second window cannot take the same endpoint.
        ControlServer other(*window_);
        QVERIFY(!other.listen(error, name));
        QVERIFY(!error.isEmpty());

        QLocalSocket socket;
        socket.connectToServer(name);
        QVERIFY(socket.waitForConnected(2000));
        QTRY_COMPARE(window_->control()->clients(), 1);
        auto* status = window_->statusBar()->findChild<QLabel*>(QStringLiteral("controlStatus"));
        QVERIFY(status && status->isVisible());
        socket.write("{\"id\": 7, \"command\": \"component.add\", \"args\": {\"type\": \"resistor\", \"at\": [0, 0]}}\n"
                     "not json\n");
        QByteArray received;
        QTRY_VERIFY_WITH_TIMEOUT((received += socket.readAll()).count('\n') >= 2, 5000);
        const auto lines = received.split('\n');
        const auto first = automation::json::parse(lines[0].toStdString());
        QCOMPARE(first["id"].get<int>(), 7);
        QVERIFY(first["ok"].get<bool>());
        QCOMPARE(doc().schematic().components().size(), std::size_t{1});
        const auto second = automation::json::parse(lines[1].toStdString());
        QCOMPARE(second["error"]["code"].get<std::string>(), std::string("bad-request"));
        socket.disconnectFromServer();
        QTRY_COMPARE(window_->control()->clients(), 0);
        QVERIFY(window_->set_external_control(false));
        QVERIFY(!window_->control()->listening());
        QVERIFY(!status->isVisible());
    }

    void closing_the_window_cancels_a_waiting_command()
    {
        const QString name = QStringLiteral("simnodus-test-close-%1").arg(QCoreApplication::applicationPid());
        QString error;
        QVERIFY2(window_->control()->listen(error, name), qPrintable(error));
        QLocalSocket socket;
        socket.connectToServer(name);
        QVERIFY(socket.waitForConnected(2000));
        socket.write("{\"command\": \"view.wait\", \"args\": {\"ms\": 30000}}\n");
        // The wait runs in a nested event loop, so the window is closed from inside it.
        QElapsedTimer elapsed;
        elapsed.start();
        bool waiting = false;
        QTimer::singleShot(300, window_, [this, &waiting] {
            waiting = window_->control()->busy();
            window_->close();
        });
        QByteArray received;
        QTRY_VERIFY_WITH_TIMEOUT((received += socket.readAll()).contains('\n'), 5000);
        QVERIFY(waiting);
        QVERIFY2(received.contains("\"cancelled\""), received.constData());
        QTRY_VERIFY(!window_->isVisible());
        QVERIFY(elapsed.elapsed() < 5000);
        QVERIFY(!window_->control()->listening());
    }

    void external_io_link_exchanges_signals_with_a_plant()
    {
        if (!engine_available()) {
            QSKIP("ngspice not available");
        }
        // A plant: a server that answers every line with its inputs (sensors).
        QTcpServer plant;
        QVERIFY(plant.listen(QHostAddress::LocalHost));
        auto options = window_->io_link()->options();
        options.port = plant.serverPort();
        window_->io_link()->set_options(options);

        auto* action = window_->findChild<QAction*>(QStringLiteral("externalIoAction"));
        QVERIFY(action && !action->isVisible()); // only in projects with external I/O parts
        QVERIFY(control("component.add", {{"type", "io_bit_in"}, {"at", {0, 0}}, {"parameters", {{"address", "%IX0.10"}}}}).is_object());
        QVERIFY(control("component.add", {{"type", "io_bit_out"}, {"at", {10, 0}}, {"mirrored", true},
            {"parameters", {{"address", "%QX1.0"}}}}).is_object());
        QVERIFY(control("wire.connect", {{"from", "IO1.1"}, {"to", "IO2.1"}}).is_object());
        QVERIFY(control("component.add", {{"type", "io_word_in"}, {"at", {0, 10}}, {"parameters", {{"address", "%IW3"}}}}).is_object());
        QVERIFY(control("component.add", {{"type", "io_word_out"}, {"at", {10, 10}}, {"mirrored", true},
            {"parameters", {{"address", "%QW4"}}}}).is_object());
        QVERIFY(control("wire.connect", {{"from", "IO3.1"}, {"to", "IO4.1"}}).is_object());
        QVERIFY(control("component.add", {{"type", "ground"}, {"at", {0, 20}}}).is_object());
        QVERIFY(action->isVisible());

        window_->run();
        QTRY_VERIFY_WITH_TIMEOUT(plant.hasPendingConnections(), 5000);
        QTcpSocket* socket = plant.nextPendingConnection();
        QByteArray buffer;
        automation::json last;
        // Answers each line with the inputs and keeps the last command (not {}) received.
        auto exchange = [&] {
            buffer += socket->readAll();
            for (qsizetype end = buffer.indexOf('\n'); end >= 0; end = buffer.indexOf('\n')) {
                const auto message = automation::json::parse(buffer.left(end).toStdString());
                if (!message.empty()) {
                    last = message; // {} only asks for the inputs (while paused)
                }
                buffer.remove(0, end + 1);
                socket->write("{\"%IX0.10\": true, \"%IW3\": 500, \"%IX9.9\": false}\n");
            }
            return last.is_object() && last.value("%QX1.0", false) && last.value("%QW4", -1) == 500;
        };
        QTRY_VERIFY_WITH_TIMEOUT(exchange(), 5000);
        auto* status = window_->statusBar()->findChild<QLabel*>(QStringLiteral("ioStatus"));
        QVERIFY(status && status->isVisible());

        // Pausing sends the safe values (the plant keeps the last command); resuming sends the circuit's again.
        auto safe = [&] { return last.value("%QX1.0", true) == false && last.value("%QW4", -1) == 0; };
        window_->pause_resume();
        QTRY_VERIFY_WITH_TIMEOUT((exchange(), safe()), 5000);
        window_->pause_resume();
        QTRY_VERIFY_WITH_TIMEOUT(exchange(), 5000);
        window_->stop();
        QTRY_VERIFY_WITH_TIMEOUT((exchange(), safe()), 5000);
        QTRY_VERIFY(!status->isVisible());
    }

    void alt_click_sets_a_differential_reference()
    {
        const model::Id r = place("resistor", {0, 0});
        view()->set_tool(Tool::Probe);
        QTest::mouseClick(view()->viewport(), Qt::LeftButton, Qt::ShiftModifier, at({0, -3})); // voltage at pin 1
        QTest::mouseClick(view()->viewport(), Qt::LeftButton, Qt::AltModifier, at({0, 3}));    // relative to pin 2
        QCOMPARE(doc().schematic().probes().size(), std::size_t{1});
        const auto& p = doc().schematic().probes()[0];
        QCOMPARE(p.kind, model::ProbeKind::Voltage);
        QVERIFY(p.reference.has_value());
        QCOMPARE(p.reference->item, r);
        QCOMPARE(p.reference->pin, std::string("2"));
    }

    void live_refresh_paints_only_parts_that_changed()
    {
        // SN-284: a refresh with the same state paints nothing; one with a new
        // brightness paints that LED and not the other.
        const model::Id a = place("led", {0, 0});
        const model::Id b = place("led", {30, 0});
        auto* scene = window_->scene();
        LiveState live;
        live.running = true;
        live.glow[a] = {0.5, "red"};
        live.glow[b] = {0.5, "red"};
        scene->set_live(live);
        QTest::qWait(50);
        QSignalSpy spy(scene, &QGraphicsScene::changed);
        scene->set_live(live);
        QTest::qWait(50);
        QCOMPARE(spy.count(), 0);
        live.glow[b].level = 0.9;
        scene->set_live(live);
        QTest::qWait(50);
        QVERIFY(spy.count() >= 1);
        bool painted_a = false;
        bool painted_b = false;
        for (const auto& call : spy) {
            for (const auto& region : call.at(0).value<QList<QRectF>>()) {
                painted_a = painted_a || region.intersects(scene->item_of(a)->sceneBoundingRect());
                painted_b = painted_b || region.intersects(scene->item_of(b)->sceneBoundingRect());
            }
        }
        QVERIFY(painted_b);
        QVERIFY(!painted_a);
        scene->clear_live();
    }
};

QTEST_MAIN(EditorTests)
#include "editor_tests.moc"
