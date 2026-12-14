#include "Localization.h"
#include "BuildManager.h"
#include "MainWindow.h"
#include "EV3BasicCompiler.h"
#include "EV3VisualCode.h"
#include "InstalledComponents.h"
#include "EV3VmCompiler.h"
#include "EV3PythonCompiler.h"
#include "ProgramDevices.h"
#include "PythonRunner.h"
#include "UserPaths.h"
#include "editor/CodeEditor.h"
#include "PortDeclarations.h"
#include "device/EV3Connection.h"
#include "blocks/BlocksEditor.h"

#include <QActionGroup>
#include <QCursor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QStackedWidget>
#include <QTabWidget>
#include <QThread>

namespace studio {
namespace {

struct Ev3ConnectionAttempt {
    QStringList usbDevices;
    std::unique_ptr<EV3Connection> connection;
    QString error;
    qint64 searchTime = 0;
    qint64 connectionTime = 0;
};

class Ev3ConnectionWorker final : public QThread {
public:
    explicit Ev3ConnectionWorker(std::function<void()> probe) : m_probe(std::move(probe)) {}

private:
    void run() override { m_probe(); }
    std::function<void()> m_probe;
};

}

BlocksEditor *MainWindow::activeEv3Visual() const {
    if (!m_workspace || m_workspace->currentWidget() != m_codeWorkspace) return nullptr;
    auto *visual = robotBlocksPageActive() ? m_blocks : qobject_cast<BlocksEditor *>(m_editors->currentWidget());
    return visual && visual->project().value("controller") == "EV3" ? visual : nullptr;
}

QString MainWindow::ev3VisualUploadLanguage() const {
    const auto language = QSettings().value("ev3/visualUploadLanguage").toString();
    return language == "python" || language == "basic" ? language : QStringLiteral("cpp");
}

QMenu *MainWindow::ev3VisualUploadMenu() {
    if (auto *existing = findChild<QMenu *>("ev3VisualUploadLanguages")) return existing;
    auto *menu = new QMenu(this);
    menu->setObjectName("ev3VisualUploadLanguages");
    auto *group = new QActionGroup(menu);
    for (const auto *language : {"cpp", "python", "basic"}) {
        const auto key = QString::fromLatin1(language);
        auto *choice = menu->addAction(EV3VisualCode::languageName(key));
        choice->setData(key);
        choice->setCheckable(true);
        group->addAction(choice);
    }
    connect(menu, &QMenu::aboutToShow, this, [this, group] {
        const auto selected = ev3VisualUploadLanguage();
        for (auto *choice : group->actions()) choice->setChecked(choice->data().toString() == selected);
    });
    connect(group, &QActionGroup::triggered, this, [this](QAction *choice) {
        QSettings().setValue("ev3/visualUploadLanguage", choice->data());
        syncWorkspaceLanguage();
    });
    return menu;
}

void MainWindow::showEv3VisualUploadMenu() {
    if (activeEv3Visual()) ev3VisualUploadMenu()->popup(QCursor::pos());
    else if (activeE6Visual()) e6VisualUploadMenu()->popup(QCursor::pos());
}

void MainWindow::uploadEv3Visual(BlocksEditor *visual) {
    if (!visual || visual != activeEv3Visual() || buildBusy()) return;
    if (!InstalledComponents::available(InstalledComponents::forController("EV3"))) {
        QMessageBox::information(this, "EV3", InstalledComponents::unavailableReason(InstalledComponents::forController("EV3")));
        return;
    }
    QString error;
    if (!visual->isReady() || !visual->flush(&error)) {
        log(error.isEmpty() ? Localization::text("Блочный редактор ещё открывается. Дождись появления рабочего поля.") : error);
        return;
    }
    if (!saveSources()) return;
    const auto language = ev3VisualUploadLanguage();
    if (language == "cpp") return;
    const auto source = visual->ev3Source(language, &error);
    if (source.trimmed().isEmpty()) {
        log(error);
        QMessageBox::warning(this, "EV3", error.isEmpty() ? Localization::text("В программе нет исполняемых блоков.") : error);
        return;
    }
    const auto path = activeProgramPath();
    auto name = QFileInfo(path.isEmpty() ? m_projectPath : path).completeBaseName();
    if (name.isEmpty()) name = QStringLiteral("program");
    const auto root = m_projectDir.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
                                            : m_projectDir;
    const auto directory = QDir(root).filePath(".build/ev3-visual/" + name + '/' + language);
    QDir().mkpath(directory);
    const bool python = language == "python";
    const auto generatedPath = QDir(directory).filePath(name + (python ? ".py" : ".bas"));
    QSaveFile output(generatedPath);
    const auto bytes = source.toUtf8();
    if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) {
        QMessageBox::warning(this, "EV3", output.errorString());
        return;
    }

    auto robot = visual->ev3Configuration();
    QByteArray image;
    QString nativeSource, nativeFile = generatedPath;
    if (python) {
        const auto result = EV3PythonCompiler::compile(source, robot, PythonRunner::executable());
        image = result.program;
        if (!result.nativeSource.isEmpty())
            nativeSource = EV3PythonCompiler::sourceForPath(result.nativeSource, generatedPath);
        if (!result.robotConfiguration.isEmpty()) robot = result.robotConfiguration;
        error = result.line > 0 && !result.error.isEmpty()
            ? Localization::text("Строка %1: %2").arg(result.line).arg(result.error) : result.error;
    } else {
        const bool direct = !QSettings().value("compiler/advancedCustom").toBool();
        const auto result = EV3BasicCompiler::prepareBrick(generatedPath, directory, robot, direct, &error);
        image = result.bytecode;
        nativeFile = result.nativePath;
        if (!result.robot.isEmpty()) robot = result.robot;
    }
    if (!error.isEmpty()) {
        log(error);
        QMessageBox::warning(this, "EV3", error);
        return;
    }
    if (!image.isEmpty()) {
        if (saveEv3Vm(image, QDir(directory).filePath(name + ".rbf"))) uploadEv3Vm(image, name);
        return;
    }
    if (nativeFile.isEmpty() || (python && nativeSource.isEmpty())) return;

    m_builder->setAdditionalSources({});
    const auto boundRobot = robotBoundToProgram2D(path);
    configureBuild(boundRobot >= 0 ? boundRobot : m_contextRobot);
    m_builder->setRobotConfiguration(robot);
    m_visualBrickProjectName = name;
    m_uploadAfterBrickBuild = true;
    m_compileAction->setEnabled(false);
    m_uploadAction->setEnabled(false);
    m_stateLabel->setText(Localization::text("Компиляция программы для EV3"));
    if (python) m_builder->build(nativeFile, directory, BuildManager::Brick, nativeSource);
    else m_builder->build(nativeFile, directory, BuildManager::Brick);
    syncWorkspaceLanguage();
}

void MainWindow::continueWithEv3(std::function<void()> operation) {
    if (m_device->isConnected()) {
        if (operation) operation();
        return;
    }
    if (m_ev3Connecting) return;

    const QSettings settings;
    const bool usb = settings.value("ev3/transport").toString() != "bluetooth";
    const auto rememberedPort = settings.value("ev3/bluetoothPort").toString();
    const auto result = std::make_shared<Ev3ConnectionAttempt>();
    const auto uiThread = thread();
    const auto request = ++m_ev3ConnectionRequest;
    m_ev3Connecting = true;
    m_stateLabel->setText(studio::Localization::text("Подключение EV3…"));
    syncWorkspaceLanguage();

    auto *worker = new Ev3ConnectionWorker([usb, rememberedPort, result, uiThread] {
        QElapsedTimer timer;
        timer.start();
        if (usb) result->usbDevices = EV3Connection::discoverUSB();
        result->searchTime = timer.restart();
        const auto endpoint = usb ? (result->usbDevices.size() == 1 ? result->usbDevices.first() : QString{})
                                  : rememberedPort;
        if (endpoint.isEmpty()) return;

        auto connection = std::make_unique<EV3Connection>();
        connection->setTimeout(usb ? 900 : 2500);
        if (!(usb ? connection->connectUSB(endpoint) : connection->connectBluetooth(endpoint)) ||
            connection->readBattery() < 0) {
            result->error = connection->lastError();
            return;
        }
        result->connectionTime = timer.elapsed();
        connection->moveToThread(uiThread);
        result->connection = std::move(connection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    connect(worker, &QThread::finished, this, [this, usb, result, request, operation = std::move(operation)] {
        m_ev3Connecting = false;
        if (request != m_ev3ConnectionRequest) {
            syncWorkspaceLanguage();
            return;
        }
        if (result->connection && !m_device->isConnected()) {
            m_device->takeConnection(*result->connection);
            log(usb ? studio::Localization::text("EV3 USB: поиск %1 мс, подключение %2 мс.")
                          .arg(result->searchTime).arg(result->connectionTime)
                    : studio::Localization::text("EV3 Bluetooth: подключение %1 мс.").arg(result->connectionTime));
        }
        syncWorkspaceLanguage();
        if (!m_device->isConnected()) {
            if (!result->error.isEmpty()) log(result->error);
            showEv3ConnectionDialog(usb ? &result->usbDevices : nullptr);
            if (!m_device->isConnected()) {
                m_stateLabel->setText(studio::Localization::text("EV3 не подключён"));
                return;
            }
        }
        if (operation) operation();
    });
    worker->start();
}

bool MainWindow::buildEv3Vm(const QString &source, const QString &projectName, int robotId,
                            bool uploadAfterBuild) {
    if (QSettings().value("compiler/advancedCustom").toBool()) return false;
    const auto sourceDirectory = QFileInfo(source).dir();
    if (sourceDirectory.exists("ev3.h") || sourceDirectory.exists("blocks_runtime.h")) return false;
    QFile input(source);
    if (input.size() > 1024 * 1024 || !input.open(QIODevice::ReadOnly)) return false;
    const auto text = QString::fromUtf8(input.readAll());
    input.close();
    const auto config = PortDeclarations::programConfiguration(text, robotConfigurationForBuild(robotId));
    auto result = EV3VmCompiler::compile(text, config);
    if (result.program.isEmpty()) {
        if (!result.nativeReason.isEmpty())
            log(studio::Localization::text("Сборка EV3 через ARM/C++: %1").arg(result.nativeReason));
        return false;
    }
    m_stateLabel->setText(studio::Localization::text("Программа для EV3 собрана"));
    if (uploadAfterBuild)
        uploadEv3Vm(result.program, projectName);
    else
        saveEv3Vm(result.program, QDir(m_projectDir).filePath(".build/brick/program.rbf"));
    return true;
}

bool MainWindow::saveEv3Vm(const QByteArray &program, const QString &filePath) {
    QDir().mkpath(QFileInfo(filePath).absolutePath());
    QSaveFile output(filePath);
    if (!output.open(QIODevice::WriteOnly) || output.write(program) != program.size() || !output.commit()) {
        m_stateLabel->setText(Localization::text("Ошибка сохранения программы EV3"));
        QMessageBox::warning(this, "EV3", output.errorString());
        return false;
    }
    log(Localization::text("Программа для EV3 собрана"));
    return true;
}

void MainWindow::buildEv3Python(const QString &source, bool uploadAfterBuild) {
    if (source.isEmpty()) return;
    auto path = source;
    QString text;
    if (!readPythonUploadSource(path, text)) return;

    CodeEditor *code = editor();
    if (code && QFileInfo(code->property("path").toString()) != QFileInfo(path)) code = nullptr;
    if (code) code->clearDiagnostics();

    const auto robotId = robotBoundToProgram2D(path);
    auto config = robotConfigurationForBuild(robotId);
    if (config.isEmpty()) config = editorRobotProfile(code);
    config = ProgramDevices::apply(config, ProgramDevices::readText(text, true));
    const auto result = EV3PythonCompiler::compile(text, config, PythonRunner::executable());
    const QFileInfo file(path);
    const QDir root(m_projectDir.isEmpty() ? file.absolutePath() : m_projectDir);
    const auto name = m_projectPath.isEmpty() || UserPaths::isDraftProject(m_projectPath)
        ? file.completeBaseName() : QFileInfo(m_projectPath).completeBaseName();
    if (!result.nativeSource.isEmpty()) {
        const auto translatedSource = EV3PythonCompiler::sourceForPath(result.nativeSource, path);
        log(Localization::text("Строка %1: «%2» использует рантайм RoboMost для EV3.").arg(result.line).arg(result.nativeCommand));
        m_builder->setAdditionalSources({});
        configureBuild(robotId);
        m_builder->setRobotConfiguration(result.robotConfiguration);
        m_pythonBrickProjectName = name;
        m_uploadAfterBrickBuild = uploadAfterBuild;
        m_compileAction->setEnabled(false);
        m_uploadAction->setEnabled(false);
        m_stateLabel->setText(Localization::text("Компиляция программы для EV3"));
        const auto output = root.filePath(".build/brick-python/" + file.completeBaseName());
        m_builder->build(path, output, BuildManager::Brick, translatedSource);
        syncWorkspaceLanguage();
        return;
    }
    if (result.program.isEmpty()) {
        const auto error = result.line > 0
            ? Localization::text("Строка %1: %2").arg(result.line).arg(result.error)
            : result.error;
        if (code && result.line > 0) code->setDiagnostic(result.line, result.error);
        log(error);
        m_stateLabel->setText(Localization::text("Ошибка сборки Python для EV3"));
        QMessageBox dialog(QMessageBox::Warning, Localization::text("Python для EV3"),
                           error, QMessageBox::Ok, this);
        dialog.setTextFormat(Qt::PlainText);
        dialog.exec();
        return;
    }

    const auto output = root.filePath(".build/brick/" + file.completeBaseName() + ".rbf");
    if (!saveEv3Vm(result.program, output)) return;
    m_stateLabel->setText(Localization::text("Программа для EV3 собрана"));
    if (uploadAfterBuild)
        uploadEv3Vm(result.program, name);
}

void MainWindow::uploadEv3Vm(const QByteArray &program, const QString &projectName) {
    continueWithEv3([this, projectName, program] {
        if (!m_device->uploadVmProgram(program, projectName)) {
            m_stateLabel->setText(studio::Localization::text("Ошибка загрузки на EV3"));
            QMessageBox::warning(this, "EV3", m_device->lastError());
            return;
        }
        log(Localization::text("Программа загружена на EV3"));
        m_stateLabel->setText(studio::Localization::text("Программа загружена на EV3"));
        showUploadToast();
        refreshHardwareControls();
    });
}

}
