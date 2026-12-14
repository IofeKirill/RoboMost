#include "MainWindow.h"
#include "ApplicationPaths.h"
#include "ControllerProfile.h"
#include "Localization.h"
#include "ProgramDevices.h"
#include "PythonRunner.h"
#include "../blocks/BlocksEditor.h"
#include "../editor/CodeEditor.h"
#include "../sim/Canvas.h"
#include "../sim/World.h"
#include "../ui/MotorRoles.h"
#include "../ui/PortMapWidget.h"

#include <QCheckBox>
#include <QActionGroup>
#include <QComboBox>
#include <QDialog>
#include <QDesktopServices>
#include <QGridLayout>
#include <QLabel>
#include <array>
#include <QDialogButtonBox>
#include <QDir>
#include <QEventLoop>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QJsonDocument>
#include <QMenu>
#include <QMessageBox>
#include <QProcess>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollArea>
#include <QSettings>
#include <QStatusBar>
#include <QTimer>
#include <QTextCursor>
#include <QUrl>
#include <QVBoxLayout>

namespace studio {
namespace {
QString sdkDirectory() {
    return QSettings().value("vex/sdk", qEnvironmentVariable("VEX_SDK_PATH")).toString();
}
QString toolsDirectory() {
    return QSettings().value("vex/tools", qEnvironmentVariable("ROBOMOST_VEX_TOOLCHAIN")).toString();
}
QString vexcomPath() {
    const auto configured = QSettings().value("vex/vexcom", qEnvironmentVariable("ROBOMOST_VEXCOM")).toString();
    return QFileInfo(configured).isFile() ? configured : QString();
}

QString vexBuildScript() {
    const auto installed = QDir(ApplicationPaths::dataDirectory()).filePath("runtime/vex/build.py");
    return QFileInfo::exists(installed) ? installed : QStringLiteral(STUDIO_SOURCE_DIR "/runtime/vex/build.py");
}

void addVexDeviceArguments(QStringList &args, const QJsonObject &device) {
    const auto port = device.value("port").toString();
    if (!port.isEmpty()) args << "--serial" << port;
    if (device.value("radio").toBool()) args << "--controller-radio";
}
}

void MainWindow::compileVexSceneBlocks(const QJsonObject &project, const QJsonObject &robot, QJsonValue *result) {
    QString error;
    if (!VexIQ::matches(robot) || project.value("controller") != robot.value("controller") ||
        VisualProgram::kind(project) != "blocks" || !BlocksEditor::validateProject(project, &error)) {
        *result = QJsonObject{{"error", error.isEmpty() ? tr("Выбери программу из блоков для этого робота VEX IQ.") : error}};
        return;
    }

    BlocksEditor compiler(this);
    compiler.hide();
    compiler.setActive(false);
    compiler.setRobotConfiguration(robot);
    compiler.setProject(project);
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(&compiler, &BlocksEditor::readyChanged, &loop, [&](bool ready) { if (ready) loop.quit(); });
    connect(&compiler, &BlocksEditor::errorOccurred, &loop, [&](const QString &message) {
        error = message;
        loop.quit();
    });
    compiler.setActive(true);
    compiler.reload();
    if (!compiler.isReady() && error.isEmpty()) {
        timeout.start(30000);
        loop.exec(QEventLoop::ExcludeUserInputEvents);
        timeout.stop();
    }
    if (error.isEmpty()) {
        if (!compiler.isReady()) error = tr("Не удалось открыть блоки робота VEX IQ.");
        else if (compiler.flush(&error) && !compiler.errors().isEmpty()) error = compiler.errors().join('\n');
    }
    *result = error.isEmpty()
        ? QJsonObject{{"source", compiler.cppSource()}} : QJsonObject{{"error", error}};
}

void MainWindow::connectVex(const QString &controller) {
    if (buildBusy()) return;
    if (controller == "IQ1") {
        QMessageBox::information(this, Localization::text("Подключение"),
            Localization::text("Для IQ 1 подключи Brain по USB и открой программу в VEXcode IQ. Экспорт проекта доступен по F6."));
        return;
    }
    m_vexSelectedDevice = {};
    QStringList args{vexBuildScript(), "--controller", "IQ2", "--probe"};
    const auto uploader = vexcomPath();
    if (!uploader.isEmpty()) args << "--vexcom" << uploader;
    runVexOperation(args, Localization::text("VEX IQ 2 подключён."), true);
}

QString MainWindow::vexConnectionName() const {
    const auto name = m_vexConnection.value("name").toString();
    if (name.isEmpty()) return {};
    return name + QStringLiteral(" · ") +
        (m_vexConnection.value("radio").toBool() ? Localization::text("Пульт") : QStringLiteral("USB"));
}

QMenu *MainWindow::vexUploadMenu() {
    if (auto *existing = findChild<QMenu *>("vexUploadSlots")) return existing;
    auto *menu = new QMenu(this);
    menu->setObjectName("vexUploadSlots");
    auto *slotMenu = menu->addMenu(Localization::text("Слот программы IQ2"));
    auto *choices = new QActionGroup(slotMenu);
    for (int slot = 1; slot <= 8; ++slot) {
        auto *action = slotMenu->addAction(QString::number(slot));
        action->setCheckable(true);
        action->setData(slot);
        choices->addAction(action);
    }
    connect(menu, &QMenu::aboutToShow, this, [slotMenu, choices] {
        slotMenu->setTitle(Localization::text("Слот программы IQ2"));
        const int selected = qBound(1, QSettings().value("vex/slot", 1).toInt(), 8);
        for (auto *action : choices->actions()) action->setChecked(action->data().toInt() == selected);
    });
    connect(choices, &QActionGroup::triggered, this, [](QAction *action) {
        QSettings().setValue("vex/slot", action->data());
    });
    return menu;
}

void MainWindow::configureVexPorts(int id, BlocksEditor *visual, CodeEditor *code) {
    auto config = m_world->robotConfig(id);
    if (m_canvas->selectedRobot() == id && m_canvas->selectedSensorPort() > 0)
        config["portMapSelection"] = "smart:" + QString::number(m_canvas->selectedSensorPort());
    editVexPorts(config, visual, [this,id](const QJsonObject &robot) {
        return m_canvas->applyRobotConfiguration(id,robot);
    }, code);
}

void MainWindow::editVexPorts(QJsonObject robot, BlocksEditor *visual,
                              const std::function<bool(const QJsonObject &)> &apply, CodeEditor *code) {
    if (m_running || buildBusy()) return;
    if (!VexIQ::matches(robot)) return;
    QDialog dialog(this);
    dialog.setWindowTitle(Localization::text("Устройства и порты VEX IQ"));
    dialog.resize(700, 530);
    auto *layout = new QVBoxLayout(&dialog);
    auto *detailPane = new QScrollArea(&dialog);
    detailPane->setWidgetResizable(true);
    auto *detail = new QWidget(detailPane);
    detailPane->setWidget(detail);
    auto *details = new QVBoxLayout(detail);
    QComboBox *inertialDirection=nullptr;
    if (robot.value("controller")=="IQ2") {
        details->addWidget(new QLabel(Localization::text("Brain · встроенный гироскоп и акселерометр")));
        inertialDirection=new QComboBox;
        inertialDirection->addItem(Localization::text("Положительный поворот вправо"),"right");
        inertialDirection->addItem(Localization::text("Положительный поворот влево"),"left");
        inertialDirection->setCurrentIndex(robot.value("vexInertialDirection")=="left"?1:0);
        details->addWidget(inertialDirection);
    }
    auto *grid = new QGridLayout;
    details->addLayout(grid);
    grid->addWidget(new QLabel(Localization::text("Порт")), 0, 0);
    grid->addWidget(new QLabel(Localization::text("Устройство")), 0, 1);
    grid->addWidget(new QLabel(Localization::text("Назначение")), 0, 2);
    grid->addWidget(new QLabel(Localization::text("Реверс")), 0, 3);
    grid->addWidget(new QLabel(Localization::text("Имя в программе")), 0, 4);
    const auto motors = robot.value("motorTypes").toObject();
    const auto names = robot.value("motorNames").toObject();
    const auto reverse = robot.value("vexMotorReverse").toObject();
    const auto left = VexIQ::drivePorts(robot,true), right = VexIQ::drivePorts(robot,false);
    const auto groups = robot.value("vexMotorGroups").toObject();
    const auto mechanismPorts = robot.value("vexMechanismPorts").toObject();
    const auto controller = robot.value("controller").toString();
    QMap<int, QJsonObject> mounts;
    for (const auto &sensor : robot.value("sensors").toArray()) {
        const auto mount = sensor.toObject();
        mounts.insert(mount.value("port").toInt(), mount);
    }
    struct Port { QComboBox *device; QComboBox *role; QCheckBox *reverse; QLineEdit *name; };
    std::array<Port, 12> rows;
    QList<QComboBox *> roles;
    const bool threeD = robot.value("simulation3D").toBool();
    for (int port = 1; port <= 12; ++port) {
        const QString label(QChar('A' + port - 1));
        const auto number = QString::number(port);
        auto &row = rows[port - 1];
        row = {new QComboBox, new QComboBox, new QCheckBox, new QLineEdit};
        const auto add = [](QComboBox *box, const QString &name, const QString &data) {
            box->addItem(Localization::displayText(name), data);
        };
        add(row.device, "Не подключён", "");
        for (const auto &entry : VexIQ::hardware()) {
            const auto part=entry.toObject();
            const auto id=part.value("id").toString();
            if (!VexIQ::compatibleDevice(part, controller) ||
                (id!="motor" && part.value("sensor").toString().isEmpty())) continue;
            const QIcon icon(QStringLiteral(":/vex/device/%1.png").arg(id));
            row.device->addItem(icon,Localization::text(part.value("title").toString()),id);
        }
        add(row.role, "Другой", "");
        add(row.role, "Левое колесо", "left");
        add(row.role, "Правое колесо", "right");
        if (mechanismPorts.contains("grip")) add(row.role, "Захват", "grip");
        if (mechanismPorts.contains("lift")) add(row.role, "Подъём стрелы", "lift");
        if (!threeD) {
            add(row.role, "Второй мотор слева", "left2");
            add(row.role, "Второй мотор справа", "right2");
        }
        for (int group=1; group<=4; ++group)
            add(row.role, Localization::text("Группа %1").arg(group), QString::number(group));
        const auto type = motors.value(label) == "large" ? QStringLiteral("motor") : VexIQ::sensorDevice(mounts.value(port));
        row.device->setCurrentIndex(qMax(0, row.device->findData(type)));
        row.device->setObjectName(QStringLiteral("vexPortDevice%1").arg(port));
        auto role = left.contains(port) ? (left.at(0) == port ? "left" : "left2")
            : right.contains(port) ? (right.at(0) == port ? "right" : "right2") : QString();
        if (role.isEmpty())
            for (auto mechanism = mechanismPorts.constBegin(); mechanism != mechanismPorts.constEnd(); ++mechanism)
                if (mechanism.value() == port) role = mechanism.key();
        if (role.isEmpty())
            for (auto group=groups.constBegin(); group!=groups.constEnd(); ++group)
                if (group.value().toArray().contains(port)) role=group.key();
        row.role->setCurrentIndex(qMax(0,row.role->findData(role)));
        row.reverse->setChecked(reverse.value(number).toBool(right.contains(port)));
        row.name->setText(type=="motor" ? names.value(label).toString() : mounts.value(port).value("name").toString());
        row.name->setObjectName(QStringLiteral("vexPortName%1").arg(port));
        const auto update = [row, number] {
            const auto device = row.device->currentData().toString();
            const bool motor = device == "motor";
            row.role->setEnabled(motor);
            row.reverse->setEnabled(motor);
            row.name->setEnabled(!device.isEmpty());
            row.name->setPlaceholderText(device.isEmpty() ? QString() : device + '_' + number);
            if (!motor) row.role->setCurrentIndex(0);
        };
        connect(row.device, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, update);
        update();
        roles.append(row.role);
        grid->addWidget(new QLabel(number), port, 0);
        grid->addWidget(row.device, port, 1);
        grid->addWidget(row.role, port, 2);
        grid->addWidget(row.reverse, port, 3);
        grid->addWidget(row.name, port, 4);
    }
    const auto refreshRoles = [roles] {
        MotorRoles::update(roles, {"left", "right", "left2", "right2", "grip", "lift"}, QString());
    };
    for (const auto &row : rows) {
        connect(row.role, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, refreshRoles);
        connect(row.device, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, refreshRoles);
    }
    refreshRoles();
    QList<PortMapWidget::Binding> bindings;
    for (int port = 1; port <= 12; ++port) {
        const auto row = rows[port - 1];
        const auto number = QString::number(port);
        bindings.append({{"smart:" + number, number, QStringLiteral("Smart Port")},
            [row, port, &mounts] {
                const auto kind = row.device->currentData().toString();
                const auto role = row.role->currentData().toString();
                auto title = row.name->text().trimmed();
                if (!kind.isEmpty() && title.isEmpty()) {
                    title = kind == "motor" && !role.isEmpty() ? row.role->currentText() : row.device->currentText();
                    const auto mount = mounts.value(port);
                    if (mount.value("direction") == "down" && qAbs(mount.value("y").toDouble()) > 1)
                        title += mount.value("y").toDouble() < 0 ? Localization::text(" · левый") : Localization::text(" · правый");
                }
                return QJsonObject{{"title", kind.isEmpty() ? QString() : title}, {"type", kind}, {"role", role},
                                   {"reverse", row.reverse->isChecked()}, {"name", row.name->text()}, {"mount", mounts.value(port)}};
            },
            [row, port, &mounts](const QJsonObject &state) {
                mounts[port] = state.value("mount").toObject();
                row.device->setCurrentIndex(row.device->findData(state.value("type").toString()));
                row.role->setCurrentIndex(row.role->findData(state.value("role").toString()));
                row.reverse->setChecked(state.value("reverse").toBool());
                row.name->setText(state.value("name").toString());
            },
            [row](const QJsonObject &state) { return row.device->findData(state.value("type").toString()) >= 0; }});
    }
    PortMapWidget::addTab(*layout, detailPane, bindings, robot.value("portMapSelection").toString());
    auto *hint = new QLabel(Localization::text(code && code->language() != "python"
        ? "Устройства подключаются при сборке программы."
        : "Команды движения базы требуют моторы с обеих сторон."));
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Apply | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Apply)->setText(Localization::text("Применить"));
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    connect(buttons->button(QDialogButtonBox::Apply), &QPushButton::clicked, &dialog, [&] {
        QJsonObject types, reversed, motorNames, sensorNames, groupPorts, assignedMechanisms;
        QJsonArray sensors;
        QMap<QString, int> drive;
        for (int i = 0; i < int(rows.size()); ++i) {
            const auto &row = rows[i];
            const auto device = row.device->currentData().toString();
            const auto role = row.role->currentData().toString();
            const int port = i + 1;
            const QString label(QChar('A' + i));
            const auto name=row.name->text().trimmed();
            types[label] = device == "motor" ? "large" : "none";
            if (device == "motor") {
                reversed[QString::number(port)] = row.reverse->isChecked();
                if (!name.isEmpty()) motorNames[label]=name;
                if (role.startsWith("left") || role.startsWith("right")) drive[role] = port;
                else if (mechanismPorts.contains(role)) assignedMechanisms[role] = port;
                else if (!role.isEmpty()) {
                    auto ports=groupPorts.value(role).toArray();
                    ports.append(port);
                    groupPorts[role]=ports;
                }
            } else if (!device.isEmpty()) {
                const auto kind=VexIQ::hardware(device).value("sensor").toString();
                auto sensor = mounts.value(port);
                if (sensor.isEmpty()) {
                    sensor = {{"port", port}, {"x", 96}, {"y", double((port-6)*15)}, {"angle", 0}};
                    if (robot.value("simulation3D").toBool())
                        sensor["height"] = kind == "color" ? 10 : kind == "touch" ? 27 : 65;
                }
                if (VexIQ::sensorDevice(sensor)!=device) {
                    sensor["direction"]=kind=="color" ? "down" : "forward";
                    sensor.remove("settings");
                    sensor.remove("mode");
                }
                sensor["port"] = port;
                sensor["type"]=kind;
                sensor["vexDevice"]=device;
                if (name.isEmpty()) sensor.remove("name");
                else {
                    sensor["name"]=name;
                    sensorNames[QString::number(port)]=name;
                }
                sensors.append(sensor);
            }
        }
        const auto storeSide = [&](const QString &role, const char *name, const char *vexFirst, const char *vexPorts) {
            QJsonArray ports;
            for (const auto &slot : {role, role + '2'})
                if (drive.contains(slot)) ports.append(drive.value(slot));
            const auto first = ports.isEmpty() ? 0 : ports.first().toInt();
            robot[name] = first ? QString(QChar('A' + first - 1)) : QString();
            if (first) robot[vexFirst] = first;
            else robot.remove(vexFirst);
            robot[vexPorts] = ports;
        };
        storeSide("left", "leftPort", "vexLeftPort", "vexLeftPorts");
        storeSide("right", "rightPort", "vexRightPort", "vexRightPorts");
        if (assignedMechanisms.size() != mechanismPorts.size()) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), Localization::text("Назначь порт каждого механизма."));
            return;
        }
        if (!assignedMechanisms.isEmpty()) robot["vexMechanismPorts"] = assignedMechanisms;
        robot.remove("portMapSelection");
        robot["vexMotorGroups"]=groupPorts;
        if (inertialDirection) robot["vexInertialDirection"]=inertialDirection->currentData().toString();
        robot["vexMotorReverse"] = reversed;
        robot["motorTypes"] = types;
        robot["motorNames"]=motorNames;
        robot["sensorNames"]=sensorNames;
        robot["sensors"] = sensors;
        const auto update = VexIQ::synchronizeDeclarations(code ? code->source() : QString(), robot,
                                                          code && code->language() == "python");
        if (!update.error.isEmpty()) {
            QMessageBox::warning(&dialog, dialog.windowTitle(), Localization::displayText(update.error));
            return;
        }
        if (apply(robot)) {
            if (visual) visual->setRobotConfiguration(robot);
            if (code) {
                QTextCursor transaction(code->document());
                transaction.beginEditBlock();
                if (code->language() == "python") applyPortDeclarationText(code, update.text);
                code->setDeviceConfiguration(robot);
                transaction.endEditBlock();
            }
            m_dirty = true;
            if (!robot.value("simulation3D").toBool()) captureSharedScene();
            refreshPortAliases();
            refreshPlatformCommands();
            dialog.accept();
        }
    });
    dialog.exec();
}

void MainWindow::buildVex(bool upload, BlocksEditor *visual) {
    if (buildBusy()) return;
    if (!visual) {
        visual = activeDiagramEditor();
        if (!visual && robotBlocksPageActive()) visual = m_blocks;
        if (visual) { if (upload) visual->requestUpload(); else visual->requestCompile(); return; }
    }
    const auto robot = visual ? QJsonObject{} : editorRobotProfile(editor());
    const auto controller = visual ? visual->project().value("controller").toString()
                                   : robot.value("controller").toString();
    if (!VexIQ::isController(controller)) return;
    const bool exportIq1 = upload && controller == "IQ1";
    const bool python = controller == "IQ2" && (visual ? visual->project().value("codeLanguage") == "python"
                                                        : activeLanguage() == "python");
    if (!saveSources()) return;
    const auto original = visual && visual != m_blocks ? visual->property("path").toString()
                    : visual ? robotProgramFile(m_contextRobot) : activeProgramPath();
    if (original.isEmpty()) return;
    const QFileInfo program(original);
    QString prepared;
    if (visual) {
        prepared = visual->cppSource();
    } else if (!python) {
        QFile file(original);
        if (!file.open(QIODevice::ReadOnly)) { log(file.errorString()); return; }
        auto source = QString::fromUtf8(file.readAll());
        ProgramDevices::takeVexCppRecord(source);
        const auto update = VexIQ::synchronizeDeclarations(source, robot, false);
        if (!update.error.isEmpty()) { log(update.error); return; }
        prepared = update.text;
    }
    if (exportIq1) {
        auto text = prepared;
        if (text.trimmed().isEmpty()) return;
        const auto output = QFileDialog::getSaveFileName(this, Localization::text("Экспорт в VEXcode IQ"),
            program.absoluteDir().filePath(program.completeBaseName() + ".iqcpp"), "VEXcode IQ C++ (*.iqcpp)");
        if (output.isEmpty()) return;
        // The VEXcode container already supplies its own Brain instance.
        text.prepend("#define Brain robomostBrain\n");
        text.append("\n#undef Brain\n");
        const QJsonObject vexProject{{"mode", "Text"}, {"textLanguage", "cpp"}, {"textContent", text},
            {"rconfig", QJsonArray{}}, {"slot", 0}, {"platform", "IQ"}, {"targetBrainGen", "First"},
            {"target", "Physical"}, {"sdkVersion", "20220726.10.00.00"}, {"appVersion", "2.4.5"},
            {"minVersion", "2.4.0"}, {"fileFormat", "1.2.0"}, {"icon", ""}};
        const auto bytes = QJsonDocument(vexProject).toJson();
        QSaveFile file(output);
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            log(file.errorString());
            return;
        }
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(output)))
            statusBar()->showMessage(Localization::text("Открой сохранённый проект в VEXcode IQ для загрузки на Brain."), 8000);
        return;
    }
    QDir directory(program.absolutePath());
    if (!directory.mkpath(".build/vex")) {
        log(Localization::text("Не удалось создать папку сборки VEX IQ."));
        return;
    }
    const auto buildDirectory = directory.filePath(".build/vex");
    auto source = original;
    if (visual || !python) {
        source = QDir(buildDirectory).filePath(program.completeBaseName() + (python ? ".py" : ".cpp"));
        const auto code = prepared.toUtf8();
        QSaveFile file(source);
        if (code.isEmpty() || !file.open(QIODevice::WriteOnly) || file.write(code) != code.size() || !file.commit()) {
            log(Localization::text("Не удалось сохранить сгенерированный код VEX IQ."));
            return;
        }
    }
    const auto binary = QDir(buildDirectory).filePath(program.completeBaseName() + ".bin");
    QStringList args{vexBuildScript(), "--controller", controller, "--language", python ? "python" : "cpp", "--source", source};
    if (!python) {
        args << "--output" << binary << "--include-directory" << program.absolutePath();
        const auto sdk = sdkDirectory(), tools = toolsDirectory();
        if (!sdk.isEmpty()) args << "--sdk" << sdk;
        if (!tools.isEmpty()) args << "--tools" << tools;
    }
    if (upload) {
        const auto uploader = vexcomPath();
        args << "--upload" << "--slot" << QString::number(qBound(1, QSettings().value("vex/slot", 1).toInt(), 8));
        if (!uploader.isEmpty()) args << "--vexcom" << uploader;
        addVexDeviceArguments(args, m_vexSelectedDevice);
    }
    runVexOperation(args, Localization::text(upload ? "Программа отправлена на VEX IQ2." :
                        python ? "Синтаксис Python проверен." : "Программа VEX IQ скомпилирована."), upload);
}

void MainWindow::runVexOperation(QStringList args, const QString &success, bool checkConnection) {
    QString pythonError;
    const auto python = PythonRunner::executable(&pythonError);
    if (python.isEmpty()) {
        log(pythonError);
        statusBar()->showMessage(pythonError, 8000);
        return;
    }
    auto *process = new QProcess(this);
    m_vexBuilder = process;
    process->setProcessChannelMode(QProcess::MergedChannels);
    const auto finish = [this, process, args, success, checkConnection](bool ok, const QString &failure = {}) {
        if (m_vexBuilder != process) return;
        m_vexBuilder = nullptr;
        QJsonObject device, issue;
        QStringList output;
        const auto prefix = QLatin1String("ROBOMOST_VEX:");
        for (const auto &line : QString::fromUtf8(process->readAll()).split('\n')) {
            if (line.startsWith(prefix)) {
                const auto event = QJsonDocument::fromJson(line.mid(prefix.size()).toUtf8()).object();
                if (event.contains("device")) device = event.value("device").toObject();
                if (event.contains("error")) issue = event;
            } else if (!line.trimmed().isEmpty()) output << line;
        }
        process->deleteLater();
        if (checkConnection) m_vexConnection = device;
        if (!output.isEmpty()) log(output.join('\n'));
        syncWorkspaceLanguage();
        const auto reason = issue.value("error").toString();
        if (reason == "choose") {
            const auto devices = issue.value("devices").toArray();
            QStringList names;
            for (const auto &entry : devices) {
                const auto object = entry.toObject();
                names << QStringLiteral("%1 (%2)").arg(object.value("name").toString(), object.value("port").toString());
            }
            bool accepted = false;
            const auto choice = QInputDialog::getItem(this, Localization::text("Подключение"),
                Localization::text("Выбери Brain VEX IQ 2"), names, 0, false, &accepted);
            const int index = names.indexOf(choice);
            if (accepted && index >= 0) {
                m_vexSelectedDevice = devices.at(index).toObject();
                auto retry = args;
                addVexDeviceArguments(retry, m_vexSelectedDevice);
                runVexOperation(retry, success, true);
            }
            return;
        }
        QString message = success;
        if (!ok) {
            if (reason == "pair") message = Localization::text("Включи Brain и убедись, что он сопряжён с подключённым пультом.");
            else if (reason == "disconnected") {
                m_vexSelectedDevice = {};
                message = Localization::text("Подключи включённый Brain или сопряжённый пульт VEX IQ 2 по USB.");
            } else if (reason == "uploader") message = Localization::text("Не найдена утилита загрузки VEX IQ. Восстанови файлы RoboMost из архива обновления.");
            else if (reason == "transfer") message = Localization::text("Не удалось отправить программу на VEX IQ 2. Проверь USB и повтори загрузку.");
            else message = failure.isEmpty() ? Localization::text("Ошибка сборки VEX IQ.") : failure;
        }
        log(message);
        statusBar()->showMessage(message, ok ? 3500 : 9000);
        if (!ok && !reason.isEmpty()) QMessageBox::information(this, "VEX IQ 2", message);
    };
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
        [finish](int code, QProcess::ExitStatus status) {
            finish(code == 0 && status == QProcess::NormalExit);
        });
    connect(process, &QProcess::errorOccurred, this, [finish, process](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) finish(false, process->errorString());
    });
    process->setProcessEnvironment(PythonRunner::environment());
    process->start(python, args);
    syncWorkspaceLanguage();
}

}
