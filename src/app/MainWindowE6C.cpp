#include "NativeReport.h"
#include "MainWindow.h"
#include "E6CProgram.h"
#include "ControllerProfile.h"
#include <QElapsedTimer>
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

void MainWindow::buildE6C(bool uploading, BlocksEditor *visual) {
    if (buildBusy() || (uploading && (m_zmDevice->busy() || !m_zmPendingProgram.path.isEmpty()))) return;
    QString error;
    const auto board = (visual ? visual->project() : editorRobotProfile(editor())).value("controller").toString();
    const auto language = visual ? (uploading ? e6VisualUploadLanguage() : visual->project().value("codeLanguage").toString()) : activeLanguage();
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
    const auto image = E6CProgram::build(sourcePath, QDir(directory).filePath(name + ".bin"), &error, board);
    if (image.isEmpty()) {
        QPointer<CodeEditor> code=editor();
        if(!visual && code && !NativeReport::parse(error,path,code->toPlainText()).isEmpty()){
            log(NativeReport::show(this,{{"phase","compile"},{"path",path},{"log",error}},
                [this,code](int n,const QString &message){
                    if(!code)return;
                    m_editors->setCurrentWidget(code);
                    code->setDiagnostic(n,message);
                    code->goToLine(n);
                },code->toPlainText()));
        } else fail(error);
        return;
    }
    const auto status = Localization::text("Программа для %1 собрана за %2 мс").arg(board).arg(elapsed.elapsed());
    m_stateLabel->setText(status);
    log(status);
    if (!uploading) return;
    const auto destination = name + ".bin";
    if (const auto validation = ZMROBOConnection::validFileName(destination, true); !validation.isEmpty()) {
        fail(validation);
        return;
    }
    m_zmPendingProgram = {path.isEmpty() ? sourcePath : path, {}, board, false, {}, destination, image};
    connectZMROBO();
}

}
