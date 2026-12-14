#include "MainWindow.h"
#include "ControllerProfile.h"
#include "EV3BasicCompiler.h"
#include "Localization.h"
#include "NXCCompiler.h"
#include "PortDeclarations.h"
#include "ProgramPortNames.h"
#include "ProgramDevices.h"
#include "PythonPortDeclarations.h"
#include "../arduino/CircuitWorkspace.h"
#include "../blocks/BlocksEditor.h"
#include "../device/SensorCatalog.h"
#include "../editor/CodeEditor.h"
#include "../sim/ZMRobotData.h"
#include "../sim/World.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace studio {
namespace {
struct PortRow { QString group, key, label; };

class PortNamesTable final : public QTableWidget {
public:
    using QTableWidget::QTableWidget;

protected:
    QModelIndex moveCursor(CursorAction action, Qt::KeyboardModifiers modifiers) override {
        if (rowCount() == 0 || (action != MoveNext && action != MovePrevious))
            return QTableWidget::moveCursor(action, modifiers);
        const int current = currentIndex().row();
        const int row = current < 0 ? 0 : (current + (action == MoveNext ? 1 : rowCount() - 1)) % rowCount();
        return model()->index(row, 1);
    }
};
const QString arduinoBegin = QStringLiteral("// <RoboMost:Arduino pins>");
const QString arduinoEnd = QStringLiteral("// </RoboMost:Arduino pins>");

QList<PortRow> rowsForController(const QString &controller, const QJsonObject &profile, const QString &arduinoBoard) {
    QList<PortRow> rows;
    if (!arduinoBoard.isEmpty()) {
        const int digital = arduinoBoard == "mega" ? 54 : 14;
        const int analog = arduinoBoard == "mega" ? 16 : arduinoBoard.startsWith("nano") ? 8 : 6;
        for (int pin = 0; pin < digital; ++pin) {
            const auto key = QString::number(pin);
            rows.append({"pins", key, 'D' + key});
        }
        for (int pin = 0; pin < analog; ++pin) {
            const auto key = "A" + QString::number(pin);
            rows.append({"pins", key, key});
        }
        return rows;
    }
    const bool zm = ZMRobotData::supportedController(controller);
    const bool spike = controller == "SPIKE";
    const int motors = zm ? ZMRobotData::motorCount(profile) : spike ? 0 : controller == "NXT" ? 3 : 4;
    const int sensors = zm ? ZMRobotData::sensorCount(profile) : spike ? 6 : 4;
    for (int port = 0; port < motors; ++port) {
        const auto key = ZMRobotData::portName(port);
        rows.append({"motorNames", key, zm ? "M" + QString::number(port + 1) : Localization::text("Мотор %1").arg(key)});
    }
    for (int port = 1; port <= sensors; ++port) {
        const auto key = QString::number(port);
        rows.append({"sensorNames", key, spike ? ZMRobotData::portName(port - 1) : (zm ? "P" : "S") + key});
    }
    return rows;
}

QJsonObject namesFromProfile(const QJsonObject &profile) {
    auto sensors = profile.value("sensorNames").toObject();
    for (const auto &value : profile.value("sensors").toArray()) {
        const auto sensor = value.toObject();
        const auto key = QString::number(sensor.value("port").toInt());
        if (!sensors.contains(key)) sensors[key] = sensor.value("name");
    }
    if (profile.value("controller") == "SPIKE") {
        const auto motors = profile.value("motorNames").toObject();
        for (int port = 1; port <= 6; ++port) {
            const auto key = QString::number(port);
            const auto name = motors.value(ZMRobotData::portName(port - 1)).toString();
            if (sensors.value(key).toString().isEmpty() && !name.isEmpty()) sensors[key] = name;
        }
    }
    return {{"motorNames", profile.value("motorNames").toObject()}, {"sensorNames", sensors}};
}

const QString e6Begin = QStringLiteral("// <RoboMost:E6 ports>");
const QString e6End = QStringLiteral("// </RoboMost:E6 ports>");

QJsonObject e6PortNames(const QString &source) {
    const int first = source.indexOf(e6Begin);
    const int last = source.indexOf(e6End, first + e6Begin.size());
    if (first < 0 || last < 0) return {};
    QJsonObject motors, sensors;
    static const QRegularExpression row(R"(^[ \t]*#define[ \t]+([A-Za-z_]\w*)[ \t]+([1-8])[ \t]+//[ \t]*([MP])\2[ \t]*$)", QRegularExpression::MultilineOption);
    const auto block = source.mid(first + e6Begin.size(), last - first - e6Begin.size());
    auto matches = row.globalMatch(block);
    while (matches.hasNext()) {
        const auto match = matches.next();
        const auto port = match.captured(2);
        const bool motor = match.captured(3) == "M";
        auto &names = motor ? motors : sensors;
        const auto key = motor ? ZMRobotData::portName(port.toInt() - 1) : port;
        const auto old = names.value(key).toString();
        names[key] = old.isEmpty() ? match.captured(1) : old + ", " + match.captured(1);
    }
    return {{"motorNames", motors}, {"sensorNames", sensors}};
}

PortDeclarationUpdate updateE6Ports(const QString &source, const QJsonObject &names, const QString &id) {
    const int first = source.indexOf(e6Begin);
    const int last = source.indexOf(e6End);
    if ((first < 0) != (last < 0) || (first >= 0 && last <= first))
        return {source, QObject::tr("Проверь начало и конец блока имён портов C."), false};
    const int length = first < 0 ? 0 : last + e6End.size() - first;
    auto outside = source;
    if (length) outside.remove(first, length);
    QStringList lines, identifiers;
    const QRegularExpression valid(R"(^[A-Za-z_]\w*$)");
    for (const auto &row : rowsForController(id, {{"controller", id}, {"platform", "zmrobo"}}, {})) {
        for (auto alias : names.value(row.group).toObject().value(row.key).toString().split(',', Qt::SkipEmptyParts)) {
            alias = alias.trimmed();
            if (!valid.match(alias).hasMatch()) return {source, QObject::tr("Укажи допустимое имя порта C: %1").arg(alias), false};
            const auto used = QStringLiteral(R"(^[ \t]*#[ \t]*define[ \t]+%1\b)").arg(QRegularExpression::escape(alias));
            if (QRegularExpression(used, QRegularExpression::MultilineOption).match(outside).hasMatch())
                return {source, QObject::tr("Имя %1 уже объявлено в программе.").arg(alias), false};
            identifiers.append(alias);
            lines.append("#define " + alias + ' ' + row.label.mid(1) + "  // " + row.label);
        }
    }
    const auto error = SensorCatalog::aliasError(identifiers);
    if (!error.isEmpty()) return {source, error, false};
    auto result = outside;
    if (!lines.isEmpty()) {
        const auto block = e6Begin + '\n' + lines.join('\n') + '\n' + e6End;
        if (first >= 0) result.insert(first, block);
        else result.prepend(block + "\n\n");
    }
    return {result, {}, result != source};
}

QJsonObject namesFromDefines(const QString &source, bool arduino) {
    const auto begin = arduino ? arduinoBegin : QStringLiteral("// <RoboMost:NXT ports>");
    const auto end = arduino ? arduinoEnd : QStringLiteral("// </RoboMost:NXT ports>");
    const int first = source.indexOf(begin);
    const int last = first < 0 ? -1 : source.indexOf(end, first + begin.size());
    if (last < 0) return {};
    const auto block = source.mid(first + begin.size(), last - first - begin.size());
    static const QRegularExpression arduinoRow(R"(^\s*const int ([A-Za-z]\w*) = (A?\d+);\s*$)", QRegularExpression::MultilineOption);
    static const QRegularExpression nxtRow(R"(^\s*#define\s+([A-Za-z_]\w*)\s+(OUT_[ABC]|IN_[1-4])\s*(?://[^\n]*)?$)", QRegularExpression::MultilineOption);
    auto matches = (arduino ? arduinoRow : nxtRow).globalMatch(block);
    QJsonObject pins, motors, sensors;
    while (matches.hasNext()) {
        const auto match = matches.next();
        const auto name = match.captured(1), port = match.captured(2);
        if (arduino) { pins[port] = name; continue; }
        const auto key = port.section('_', 1);
        auto &names = port.startsWith("OUT_") ? motors : sensors;
        const auto existing = names.value(key).toString();
        names[key] = existing.isEmpty() ? name : existing + ", " + name;
    }
    if (arduino) return {{"pins", pins}};
    return {{"motorNames", motors}, {"sensorNames", sensors}};
}

QJsonObject programConfiguration(QJsonObject profile, const QJsonObject &names) {
    profile["motorNames"] = names.value("motorNames").toObject();
    const auto sensors = names.value("sensorNames").toObject();
    QJsonArray sensorRows;
    for (auto it = sensors.begin(); it != sensors.end(); ++it)
        sensorRows.append(QJsonObject{{"port", it.key().toInt()}, {"name", it.value()}});
    profile["sensorNames"] = sensors;
    profile["sensors"] = sensorRows;
    return profile;
}

PortDeclarationUpdate updateArduino(const QString &source, const QJsonObject &names) {
    const int first = source.indexOf(arduinoBegin), last = source.indexOf(arduinoEnd);
    if ((first < 0) != (last < 0) || (first >= 0 && last <= first))
        return {source, QObject::tr("Проверь начало и конец блока имён пинов Arduino."), false};
    auto outside = source;
    int length = 0;
    if (first >= 0) {
        length = last + arduinoEnd.size() - first;
        while (first + length < source.size() && source[first + length] == '\n' && length <= last + arduinoEnd.size() - first + 1) ++length;
        outside.remove(first, length);
    }
    const auto pins = names.value("pins").toObject();
    QStringList identifiers, lines;
    for (auto it = pins.begin(); it != pins.end(); ++it) {
        const auto name = it.value().toString();
        if (name.isEmpty()) continue;
        identifiers << name;
        lines << "const int " + name + " = " + it.key() + ';';
    }
    const auto error = SensorCatalog::aliasError(identifiers);
    if (!error.isEmpty()) return {source, error, false};
    for (const auto &name : identifiers) {
        const auto pattern = QStringLiteral(R"((?:^\s*#\s*define\s+|\b(?:int|byte|char|bool|short|long|float|double|auto|uint8_t|uint16_t|uint32_t)\s+)%1\b)").arg(QRegularExpression::escape(name));
        if (QRegularExpression(pattern, QRegularExpression::MultilineOption).match(outside).hasMatch())
            return {source, QObject::tr("Имя %1 уже объявлено в программе.").arg(name), false};
    }
    auto result = source;
    const auto block = lines.isEmpty() ? QString() : arduinoBegin + '\n' + lines.join('\n') + '\n' + arduinoEnd + "\n\n";
    result.replace(first < 0 ? 0 : first, length, block);
    return {result, {}, result != source};
}

void replaceManagedText(QPlainTextEdit *editor, const QString &before, const QString &after) {
    int prefix = 0, suffix = 0;
    while (prefix < before.size() && prefix < after.size() && before[prefix] == after[prefix]) ++prefix;
    while (suffix < before.size() - prefix && suffix < after.size() - prefix &&
           before[before.size() - suffix - 1] == after[after.size() - suffix - 1]) ++suffix;
    QTextCursor cursor(editor->document());
    cursor.setPosition(prefix);
    cursor.setPosition(before.size() - suffix, QTextCursor::KeepAnchor);
    cursor.beginEditBlock();
    cursor.insertText(after.mid(prefix, after.size() - prefix - suffix));
    cursor.endEditBlock();
}
}

QJsonObject ProgramPortNames::read(const CodeEditor *code, const QJsonObject &robot) {
    const auto source = code->toPlainText();
    const auto language = ControllerProfile::sourceKind(code->property("path").toString());
    if (ControllerProfile::zmNative(robot.value("controller").toString(), language)) return e6PortNames(source);
    if (language == "basic") {
        auto names = namesFromProfile(robot);
        const auto stored = ProgramDevices::readBasicText(code->source());
        for (const auto *key : {"motorNames", "sensorNames"})
            if (stored.contains(key)) names[key] = stored.value(key);
        return names;
    }
    auto names = language == "python" ? PythonPortDeclarations::readNames(source, robot)
               : language == "nxc" ? namesFromDefines(source, false) : PortDeclarations::readNames(source);
    if (names.isEmpty()) names = namesFromProfile(robot);
    return names;
}

PortDeclarationUpdate ProgramPortNames::prepare(const CodeEditor *code, const QJsonObject &robot, const QJsonObject &names) {
    const auto source = code->toPlainText();
    const auto language = ControllerProfile::sourceKind(code->property("path").toString());
    const auto config = programConfiguration(robot, names);
    if (ControllerProfile::zmNative(robot.value("controller").toString(), language)) return updateE6Ports(source, names, robot.value("controller").toString());
    if (language == "python") return PythonPortDeclarations::synchronize(source, config, true);
    if (language == "nxc") return NXCCompiler::synchronizeAliases(source, config, true);
    if (language == "basic") return {source, EV3BasicCompiler::validatePortNames(names), false};
    return PortDeclarations::synchronize(source, config, true);
}

QStringList ProgramPortNames::identifiers(const QJsonObject &names) {
    QStringList aliases;
    for (const auto &group : names) {
        for (const auto &value : group.toObject()) {
            for (const auto &name : value.toString().split(',', Qt::SkipEmptyParts)) {
                if (!name.trimmed().isEmpty()) aliases.append(name.trimmed());
            }
        }
    }
    return aliases;
}

PortDeclarationUpdate ProgramPortNames::prepareDevices(const CodeEditor *code, const QJsonObject &robot,
                                                        const QJsonObject &names, bool namesChanged) {
    const auto original = code->toPlainText();
    auto update = namesChanged ? prepare(code, robot, names) : PortDeclarationUpdate{original, {}, false};
    if (!update.error.isEmpty()) return update;
    if (code->language() != "python" && code->language() != "basic" &&
        !ControllerProfile::zmNative(robot.value("controller").toString(), code->language()))
        update.text = ProgramDevices::writeText(update.text, code->property("path").toString(), robot);
    update.changed = update.text != original;
    return update;
}

void ProgramPortNames::apply(CodeEditor *code, const PortDeclarationUpdate &update, const QJsonObject &names,
                            const QJsonObject &configuration) {
    if (!update.error.isEmpty()) return;
    if (update.changed) replaceManagedText(code, code->toPlainText(), update.text);
    if (code->language() == "basic" && !configuration.isEmpty()) {
        auto stored = configuration;
        stored["motorNames"] = names.value("motorNames").toObject();
        stored["sensorNames"] = names.value("sensorNames").toObject();
        code->setDeviceConfiguration(stored);
    } else if (!configuration.isEmpty() && (code->language() == "python" ||
               ControllerProfile::zmNative(configuration.value("controller").toString(), code->language()))) {
        code->setDeviceConfiguration(configuration);
    }
    code->setPortAliases(identifiers(names));
}

void MainWindow::configureProgramPorts(bool namesOnly) {
    if (!namesOnly) {
        auto *native = m_workspace->currentWidget() == m_codeWorkspace &&
                       m_codeWorkspace->currentWidget() == m_textCodePage ? editor() : nullptr;
        const auto path = native ? native->property("path").toString() : QString();
        const bool text = native && ControllerProfile::sourceKind(path) != "ino";
        const bool visual = activeDiagramEditor() || (m_workspace->currentWidget() == m_codeWorkspace &&
            (robotBlocksPageActive() || qobject_cast<BlocksEditor *>(m_editors->currentWidget())));
        if (text || visual) {
            configurePorts();
            return;
        }
    }
    auto *code = static_cast<QPlainTextEdit *>(editor());
    auto *blocks = qobject_cast<BlocksEditor *>(m_editors->currentWidget());
    if (robotBlocksPageActive()) { blocks = m_blocks; code = nullptr; }
    QString board, name, language;
    auto profile = editorRobotProfile(editor());
    const bool arduinoCode = m_arduino && m_stack->currentWidget() == m_arduino && m_arduino->isCodePage();
    if (arduinoCode) {
        auto *sources = m_arduino->findChild<QTabWidget *>("arduinoSources");
        code = sources ? qobject_cast<QPlainTextEdit *>(sources->currentWidget()) : nullptr;
        blocks = nullptr;
        board = m_arduino->document().boardId;
        name = sources ? sources->tabText(sources->currentIndex()).remove('*').trimmed() : QString();
        language = "ino";
    } else if (blocks) {
        const auto project = blocks->project();
        if (VisualProgram::kind(project) == "diagram") {
            if (!robotBlocksPageActive() && !editing3DProgram())
                profile = m_world->robotConfig(robotBoundToProgram2D(blocks->property("path").toString()));
            profile["platform"] = project.value("platform");
        }
        profile["controller"] = project.value("controller");
        name = QFileInfo(blocks->property("path").toString()).fileName();
        if (name.isEmpty()) name = QFileInfo(activeProgramPath()).fileName();
    } else if (code) {
        name = QFileInfo(code->property("path").toString()).fileName();
        language = ControllerProfile::sourceKind(name);
        if (language == "ino") board = "uno";
        if (language == "nxc") profile["controller"] = "NXT";
        if (language == "python" && !ControllerProfile::python(profile) && profile.value("controller") != "EV3")
            profile = {{"controller", "E6"}, {"platform", "zmrobo"}};
    }
    if ((!code && !blocks) || (!arduinoCode && m_workspace->currentWidget() != m_codeWorkspace)) return;
    if (blocks && blocks->isReady()) {
        QString error;
        if (!blocks->flush(&error)) {
            QMessageBox::warning(this, tr("Настроить порты"), Localization::displayText(error));
            return;
        }
    }
    const auto controller = profile.value("controller").toString("EV3");
    const auto rows = rowsForController(controller, profile, board);
    const auto original = code ? code->toPlainText() : QString();
    auto initial = blocks ? blocks->project().value("portNames").toObject()
                  : ControllerProfile::zmNative(controller, language) ? e6PortNames(original)
                  : language == "basic" ? ProgramPortNames::read(qobject_cast<CodeEditor *>(code), profile)
                  : language == "python" ? PythonPortDeclarations::readNames(original, profile)
                  : language == "nxc" || language == "ino" ? namesFromDefines(original, language == "ino")
                  : PortDeclarations::readNames(original);
    if (initial.isEmpty() && language != "ino" && (!blocks || !blocks->project().contains("portNames")))
        initial = namesFromProfile(profile);
    if (controller == "SPIKE") initial = namesFromProfile({{"controller", controller}, {"motorNames", initial.value("motorNames")}, {"sensorNames", initial.value("sensorNames")}});

    QDialog dialog(this);
    dialog.setObjectName("programPortsDialog");
    const auto title = namesOnly ? tr("Устройства и порты") : tr("Настроить порты");
    dialog.setWindowTitle(name.isEmpty() ? title : tr("%1 — %2").arg(title, name));
    dialog.resize(540, 500);
    auto *layout = new QVBoxLayout(&dialog);
    auto *table = new PortNamesTable(rows.size(), 2, &dialog);
    table->setObjectName("programPortsTable");
    // Preserve room below the text baseline while an alias is edited inside a row.
    table->setStyleSheet(QStringLiteral("QLineEdit { padding: 0 5px; }"));
    table->setHorizontalHeaderLabels({tr("Порт"), tr("Имя устройства")});
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->verticalHeader()->hide();
    for (int i = 0; i < rows.size(); ++i) {
        const auto &row = rows[i];
        auto *port = new QTableWidgetItem(row.label);
        port->setFlags(Qt::ItemIsEnabled);
        table->setItem(i, 0, port);
        table->setItem(i, 1, new QTableWidgetItem(initial.value(row.group).toObject().value(row.key).toString()));
    }
    if (table->rowCount()) table->setCurrentCell(0, 1);
    layout->addWidget(table);
    auto *status = new QLabel(&dialog);
    status->setWordWrap(true);
    layout->addWidget(status);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Save)->setText(tr("Сохранить"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("Отмена"));
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        QJsonObject names;
        for (int i = 0; i < rows.size(); ++i) {
            const auto &row = rows[i];
            auto group = names.value(row.group).toObject();
            group[row.key] = table->item(i, 1)->text().trimmed();
            names[row.group] = group;
        }
        const auto config = programConfiguration(profile, names);
        if (blocks) {
            const bool python = ControllerProfile::python(config);
            QString error = python ? PythonPortDeclarations::validatePortNames(config)
                                   : SensorCatalog::validatePortNames(config);
            if (error.isEmpty() && !python && controller == "NXT") error = NXCCompiler::synchronizeAliases({}, config, true).error;
            // Block menu values refer to one name per physical port.
            for (const auto &row : rows)
                if (names.value(row.group).toObject().value(row.key).toString().contains(','))
                    error = tr("Для блоков укажи одно имя на порт.");
            if (!error.isEmpty()) { status->setText(Localization::displayText(error)); return; }
            blocks->setProgramPortNames(names);
        } else if (language == "basic") {
            auto *native = qobject_cast<CodeEditor *>(code);
            const auto update = ProgramPortNames::prepare(native, profile, names);
            if (!update.error.isEmpty()) { status->setText(update.error); return; }
            const auto stored = ProgramDevices::readBasicText(native->source());
            ProgramPortNames::apply(native, update, names, ProgramDevices::apply(profile, stored));
        } else {
            const auto update = ControllerProfile::zmNative(controller, language) ? updateE6Ports(original, names, controller)
                               : language == "python" ? PythonPortDeclarations::synchronize(original, config, true)
                               : language == "nxc" ? NXCCompiler::synchronizeAliases(original, config, true)
                               : language == "ino" ? updateArduino(original, names)
                               : PortDeclarations::synchronize(original, config, true);
            if (!update.error.isEmpty()) { status->setText(Localization::displayText(update.error)); return; }
            if (update.changed) replaceManagedText(code, original, update.text);
            if (auto *nativeEditor = qobject_cast<CodeEditor *>(code)) {
                QStringList aliases;
                for (const auto &group : names) {
                    for (const auto &value : group.toObject()) {
                        for (const auto &name : value.toString().split(',', Qt::SkipEmptyParts))
                            if (!name.trimmed().isEmpty()) aliases.append(name.trimmed());
                    }
                }
                nativeEditor->setPortAliases(aliases);
            }
        }
        dialog.accept();
    });
    dialog.exec();
}

} // namespace studio
