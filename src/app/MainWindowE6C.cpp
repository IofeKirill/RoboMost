#include "NativeReport.h"
#include "MainWindow.h"
#include "E6CProgram.h"
#include "ControllerProfile.h"
#include <QElapsedTimer>
#include <QProcess>
#include <QTimer>
#include "../editor/CodeEditor.h"
#include "Localization.h"
#include "UserPaths.h"
#include "../blocks/BlocksEditor.h"
#include "../device/ZMROBOConnection.h"
#include <QActionGroup>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QSaveFile>
#include <QSettings>
#include <QStackedWidget>
#include <QTabWidget>

namespace studio {

BlocksEditor *MainWindow::activeE6Visual() const {
    if (!m_workspace || m_workspace->currentWidget() != m_codeWorkspace) return nullptr;
    auto *visual = robotBlocksPageActive() ? m_blocks : qobject_cast<BlocksEditor *>(m_editors->currentWidget());
    return visual && ControllerProfile::zmDevice(visual->project().value("controller").toString()) ? visual : nullptr;
}

QString MainWindow::e6VisualUploadLanguage() const {
    const auto *visual = activeE6Visual();
    if (!visual) return "python";
    const auto id = visual->project().value("controller").toString();
    const auto lang = QSettings().value(id.toLower() + "/visualUploadLanguage").toString();
    return ControllerProfile::zmNative(id, lang) ? lang : QStringLiteral("python");
}

QMenu *MainWindow::e6VisualUploadMenu() {
    if (auto *existing = findChild<QMenu *>("e6VisualUploadLanguages")) return existing;
    auto *menu = new QMenu(this);
    menu->setObjectName("e6VisualUploadLanguages");
    auto *group = new QActionGroup(menu);
    for (const auto &language : {QStringLiteral("python"), QStringLiteral("c"), QStringLiteral("cpp")}) {
        auto *choice = menu->addAction(language == "cpp" ? QStringLiteral("C++") : language == "c" ? QStringLiteral("C") : QStringLiteral("Python"));
        choice->setData(language);
        choice->setCheckable(true);
        group->addAction(choice);
    }
    connect(menu, &QMenu::aboutToShow, this, [this, group] {
        const auto current = e6VisualUploadLanguage();
        for (auto *choice : group->actions()) choice->setChecked(choice->data().toString() == current);
    });
    connect(group, &QActionGroup::triggered, this, [this](QAction *choice) {
        if (auto *visual = activeE6Visual())
            QSettings().setValue(visual->project().value("controller").toString().toLower() + "/visualUploadLanguage", choice->data());
        syncWorkspaceLanguage();
    });
    return menu;
}

void MainWindow::buildE6C(bool uploading, BlocksEditor *visual, const QString &disk, const QString &volumeId, const QString &requestedLanguage) {
    if (buildBusy() || (uploading && (m_zmDevice->busy() || !m_zmPendingProgram.path.isEmpty()))) return;
    QString error;
    const auto board = (visual ? visual->project() : editorRobotProfile(editor())).value("controller").toString();
    const auto language = visual ? (uploading ? (requestedLanguage.isEmpty() ? e6VisualUploadLanguage() : requestedLanguage) : visual->project().value("codeLanguage").toString()) : activeLanguage();
    if (!ControllerProfile::zmNative(board, language)) return;
    QElapsedTimer elapsed;
    elapsed.start();
    const auto fail = [this, board](const QString &message) {
        log(message);
        QMessageBox::warning(this, "ZMROBO · " + board, message);
    };
    if (visual && (!visual->isReady() || !visual->flush(&error))) {
        fail(error.isEmpty() ? Localization::text("Блочный редактор ещё открывается. Дождись появления рабочего поля.") : error);
        return;
    }
    if (!saveSources()) return;
    const auto active = activeProgramPath();
    const auto path = active.isEmpty() ? m_programs.value(m_contextRobot, m_entry) : active;
    auto name = QFileInfo(path.isEmpty() ? m_projectPath : path).completeBaseName();
    if (name.isEmpty()) name = QStringLiteral("program");
    const auto root = m_projectDir.isEmpty() ? QFileInfo(path).absolutePath() : m_projectDir;
    const auto directory = QDir(root).filePath(".build/" + board + "-" + language + "/" + name);
    QDir().mkpath(directory);
    auto sourcePath = path;
    if (visual) {
        const auto generated = visual->e6CSource(&error);
        if (generated.isEmpty()) { fail(error); return; }
        sourcePath = QDir(directory).filePath(name + "." + language);
        QSaveFile file(sourcePath);
        const auto bytes = generated.toUtf8();
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
            fail(file.errorString());
            return;
        }
    }
    const auto output = QDir(directory).filePath(name + ".bin");
    auto *process = new QProcess(this);
    if (!E6CProgram::prepareBuild(*process, sourcePath, output, &error, board)) {
        process->deleteLater();
        fail(error);
        return;
    }
    const QPointer<CodeEditor> code = visual ? nullptr : editor();
    const QPointer<BlocksEditor> blocks = visual;
    const auto originalText = code ? code->toPlainText() : QString();
    const auto originalBlocks = blocks ? blocks->project() : QJsonObject{};
    const auto project = m_projectDir;
    const auto robotId = m_contextRobot;
    const auto start = "ZMROBO " + board + " · " + (language == "cpp" ? "C++" : "C") +
                       " · " + Localization::text("Компиляция…");
    m_zmBuilder = process;
    log(start);
    m_stateLabel->setText(start);
    syncWorkspaceLanguage();
    auto *timeout = new QTimer(process);
    timeout->setSingleShot(true);
    connect(timeout, &QTimer::timeout, process, [process] {
        process->setProperty("timedOut", true);
        process->kill();
    });
    const auto finish = [this, process, timeout, board, disk, volumeId, language, uploading, elapsed, name, output, path,
                         sourcePath, code, blocks, originalText, originalBlocks, active, project, robotId, fail](QString problem) {
        if (m_zmBuilder != process) return;
        timeout->stop();
        m_zmBuilder.clear();
        process->deleteLater();
        syncWorkspaceLanguage();
        if (process->property("cancelled").toBool()) {
            m_stateLabel->setText(Localization::text("Остановлено"));
            return;
        }
        QByteArray image;
        if (problem.isEmpty()) {
            QFile file(output);
            if (file.open(QIODevice::ReadOnly)) image = file.readAll();
            if (file.error() != QFileDevice::NoError) problem = file.errorString();
            else if (image.isEmpty()) problem = Localization::text("Ошибка компиляции C/C++ для ZMROBO.");
        }
        // Never attach diagnostic locations or send a binary to a different editor/robot.
        const bool current = activeProgramPath() == active && m_projectDir == project && m_contextRobot == robotId &&
            (code ? editor() == code && code->toPlainText() == originalText :
                    blocks && activeE6Visual() == blocks && blocks->project() == originalBlocks) &&
            editorRobotProfile(editor()).value("controller").toString() == board;
        if (!problem.isEmpty()) {
            m_stateLabel->setText(Localization::text("Ошибка сборки"));
            if (current && code && !NativeReport::parse(problem, path, originalText).isEmpty()) {
                log(NativeReport::show(this, {{"phase","compile"},{"path",path},{"log",problem}},
                    [this, code](int n, const QString &message) {
                        if (!code) return;
                        m_editors->setCurrentWidget(code);
                        code->setDiagnostic(n, message);
                        code->goToLine(n);
                    }, originalText));
            } else if (current) fail(problem);
            else log(problem);
            return;
        }
        const auto status = Localization::text("Программа для %1 собрана за %2 мс").arg(board).arg(elapsed.elapsed());
        m_stateLabel->setText(status);
        log(status);
        if (!uploading) return;
        if (!current || m_zmDevice->busy() || !m_zmPendingProgram.path.isEmpty()) {
            log(Localization::text("Загрузка отменена."));
            return;
        }
        const auto destination = name + ".bin";
        if (const auto validation = ZMROBOConnection::validFileName(destination, true); !validation.isEmpty()) {
            fail(validation);
            return;
        }
        if (!disk.isEmpty()) {
            if (!m_zmDevice->uploadToUsb(destination, {}, board, disk, volumeId, path, image))
                fail(Localization::text("Выбранный USB-диск изменился или отключён. Повтори загрузку."));
            return;
        }
        m_zmPendingProgram = {path.isEmpty() ? sourcePath : path, {}, board, false, {}, destination, image, blocks ? language : QString()};
        connectZMROBO();
    };
    connect(process, &QProcess::errorOccurred, this, [process, finish](QProcess::ProcessError reason) {
        if (reason == QProcess::FailedToStart) finish(process->errorString());
    });
    connect(process, &QProcess::finished, this, [process, finish](int exitCode, QProcess::ExitStatus status) {
        if (process->property("timedOut").toBool()) {
            finish(Localization::text("Компиляция C/C++ для ZMROBO заняла слишком много времени."));
        } else if (exitCode != 0 || status != QProcess::NormalExit || process->readAllStandardOutput().isEmpty()) {
            const auto details = QString::fromUtf8(process->readAllStandardError()).trimmed();
            finish(details.isEmpty() ? Localization::text("Ошибка компиляции C/C++ для ZMROBO.") : details);
        } else finish({});
    });
    timeout->start(120000);
    process->start();
    process->closeWriteChannel();
}

}
