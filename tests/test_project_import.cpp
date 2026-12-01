// Real project loading, portable persistence and one mixed-controller launch.
#include <QtWidgets>
#include <QtNetwork>
#define private public
#include "app/MainWindow.h"
#undef private
#include "app/ProjectImport.h"
#include "app/ProjectBundle.h"
#include "app/PythonRunner.h"
#include "blocks/BlocksEditor.h"
#include "editor/CodeEditor.h"
#include "sim/World.h"
#include "sim/Canvas.h"
#include "sim/ZMRobotData.h"
#include <functional>
#include <iostream>
#include <stdexcept>

namespace {
int checks = 0;
void check(bool good, const char *text) { ++checks; if (!good) throw std::runtime_error(text); }
void write(const QString &path, const QByteArray &bytes) {
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path); check(file.open(QIODevice::WriteOnly), "Fixture opens");
    check(file.write(bytes) == bytes.size(), "Fixture writes fully");
}
QByteArray read(const QString &path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray(); }
bool until(const std::function<bool()> &condition, int ms=5000) {
    QElapsedTimer timer; timer.start();
    while (!condition() && timer.elapsed()<ms) { QApplication::processEvents(QEventLoop::AllEvents,10); QThread::msleep(2); }
    return condition();
}
QJsonObject robot(const QString &controller, int id) {
    auto value = studio::World::defaultScene("empty")["robots"].toArray().first().toObject();
    if (controller == "E6") value = studio::ZMRobotData::defaults("E6");
    value["controller"] = controller; value["id"] = id; value["name"] = controller + " participant";
    value["x"] = 400+id*500; value["y"] = 500;
    if (controller == "SPIKE" || controller == "NXT") {
        value["sensors"] = QJsonArray{};
        value.remove("motorDevices"); value.remove("motorTypes");
    }
    return value;
}
QString fixture(const QString &folder, const QStringList &controllers, int helperValue, const QString &name) {
    QJsonArray robots, programs, files;
    for (int i=0; i<controllers.size(); ++i) {
        const auto controller=controllers[i]; auto value=robot(controller,i); robots.append(value);
        const auto file=controller=="EV3" ? "main.cpp" : controller=="NXT" ? "main.nxc" : controller=="SPIKE" ? "spike.py" : "main.py";
        QByteArray code;
        if (controller=="EV3") code="#include \"common.h\"\nint main(){ Print(\"EV3-import:\"+std::to_string(ImportedValue())+\":\"+ReadTextFile(\"data.txt\")); Wait(40);return 0;}\n";
        else if (controller=="NXT") code="task main(){ TextOut(0,LCD_LINE1,\"NXT-import-ok\"); Wait(50); Off(OUT_BC); }\n";
        else if (controller=="SPIKE") code="from hub import port\nimport motor_pair\nimport runloop\nasync def main():\n    motor_pair.pair(motor_pair.PAIR_1,port.B,port.C)\n    await motor_pair.move_for_time(motor_pair.PAIR_1,50,0,velocity=100)\n    print('SPIKE-import-ok')\nrunloop.run(main())\n";
        else code="import rcu\nimport settings\nprint('ZM-import-ok:'+settings.STAMP+':'+open('data.txt').read())\nrcu.SetWaitForTime(.05)\n";
        write(QDir(folder).filePath(file),code); files.append(file);
        programs.append(QJsonObject{{"robot",i},{"file",file},{"kind",controller=="EV3" ? "cpp" : controller=="NXT" ? "nxc" : "python"}});
    }
    if (controllers.contains("EV3")) {
        write(QDir(folder).filePath("common.h"),"int ImportedValue();\n");
        write(QDir(folder).filePath("common.cpp"),QByteArray("#include \"common.h\"\nint ImportedValue(){ return ")+QByteArray::number(helperValue)+"; }\n");
        files.append("common.cpp");
    }
    if (controllers.contains("E6")) write(QDir(folder).filePath("settings.py"),"STAMP='local-helper'\n");
    write(QDir(folder).filePath("data.txt"),QByteArray::number(helperValue));
    auto scene=studio::World::defaultScene("empty"); scene["width"]=6000;scene["height"]=3000;scene["robots"]=robots;
    QJsonObject manifest{{"format","ev3-studio-project"},{"version",2},{"scene",scene},{"language","cpp"},{"entry",programs.first().toObject()["file"]},{"activeRobot",0},{"files",files},{"assets",QJsonArray{"data.txt"}},{"programs",programs}};
    QStringList entries;
    QDirIterator walk(folder,QDir::Files,QDirIterator::Subdirectories);
    while(walk.hasNext()) entries.append(QDir(folder).relativeFilePath(walk.next()));
    const auto bundle=QDir(QFileInfo(folder).absolutePath()).filePath(name+".robomost");
    QString error;
    check(studio::ProjectBundle::save(bundle,manifest,folder,entries,&error),qPrintable(error));
    return bundle;
}
}

int main(int argc,char **argv) {
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication app(argc,argv);
    QTemporaryDir temp;
    QCoreApplication::setOrganizationName("RoboMostImportTests");
    QCoreApplication::setApplicationName("ProjectImport");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
    QSettings().setValue("ui/theme","dark");
    QStandardPaths::setTestModeEnabled(true);
    int unexpectedDialogs=0;
    QTimer dialogGuard;
    QObject::connect(&dialogGuard,&QTimer::timeout,&app,[&] {
        if (auto *box=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
            ++unexpectedDialogs; std::cerr<<box->text().toStdString()<<'\n';box->done(QMessageBox::Cancel);
        }
    });
    dialogGuard.start(20);
    try {
        const auto mixed=fixture(temp.filePath("mixed-files"),{"EV3","E6","SPIKE","NXT"},111,"Mixed");
        const auto second=fixture(temp.filePath("second-files"),{"EV3"},222,"Same source names");
        auto current=studio::World::defaultScene("empty");current["width"]=6000;current["height"]=3000;
        current["description"]="keep current field";
        const auto originalCurrent=current;
        studio::ProjectImport::Prepared first;
        QString error;
        const auto destination=temp.filePath("combined"); QDir().mkpath(destination);
        check(studio::ProjectImport::prepare(mixed,destination,current,&first,&error),qPrintable(error));
        check(current==originalCurrent&&first.scene["description"]==current["description"]&&first.scene["items"]==current["items"],"Import leaves source/current field unchanged");
        check(first.addedRobots.size()==4&&first.programs.size()==4&&first.scene["robots"].toArray().size()==5,"All source participants and programs receive unique identities");
        QSet<int> ids;
        for(const auto &value:first.scene["robots"].toArray()) { const int id=value.toObject()["id"].toInt();check(!ids.contains(id),"Robot IDs are unique");ids.insert(id); }
        check(QFileInfo::exists(QDir(first.directory).filePath("common.h"))&&QFileInfo::exists(QDir(first.directory).filePath("settings.py")),"Unopened headers and Python helper modules copied");
        check(read(QDir(first.directory).filePath("data.txt"))=="111","Asset copied independently");
        studio::ProjectImport::Prepared another;
        check(studio::ProjectImport::prepare(second,destination,first.scene,&another,&error),qPrintable(error));
        check(another.directory!=first.directory&&read(QDir(another.directory).filePath("data.txt"))=="222"&&read(QDir(first.directory).filePath("data.txt"))=="111","Duplicate source/asset names remain independent between imports");
        auto full=first.scene;auto many=full["robots"].toArray();
        for(int i=5;i<8;++i){auto r=robot("EV3",i);many.append(r);}full["robots"]=many;
        studio::ProjectImport::Prepared rejected;rejected.title="untouched";
        check(!studio::ProjectImport::prepare(second,destination,full,&rejected,&error)&&rejected.title=="untouched","Ninth participant fails without partial state commit");
        const auto unsafe=temp.filePath("bad.ev3project");
        auto unsafeManifest=QJsonObject{{"format","ev3-studio-project"},{"scene",current},{"files",QJsonArray{"../outside.cpp"}},{"entry","../outside.cpp"}};
        write(unsafe,QJsonDocument(unsafeManifest).toJson());
        check(!studio::ProjectImport::prepare(unsafe,destination,current,&rejected,&error),"Escaping source reference rejected atomically");
        const auto mismatch=temp.filePath("mismatch.ev3project");
        const auto wrongBlocks=QJsonObject{{"format","ev3-studio-project"},{"scene",current},{"programs",QJsonArray{QJsonObject{{"robot",0},{"kind","blocks"},{"blockProject",studio::BlocksEditor::emptyProject("E6")}}}}};
        write(mismatch,QJsonDocument(wrongBlocks).toJson());
        check(!studio::ProjectImport::prepare(mismatch,destination,current,&rejected,&error)&&rejected.title=="untouched"&&current==originalCurrent,"Mismatched block controller rejected before any state commit");
        const auto caseFolder=temp.filePath("case-files");
        write(QDir(caseFolder).filePath("Case.cpp"),"void UpperCase(){}\n");
        write(QDir(caseFolder).filePath("case.cpp"),"void LowerCase(){}\n");
        write(QDir(caseFolder).filePath("main.cpp"),"int main(){return 0;}\n");
        const auto caseManifest=QJsonObject{{"format","ev3-studio-project"},{"scene",current},{"files",QJsonArray{"main.cpp","Case.cpp","case.cpp"}},{"entry","main.cpp"}};
        const auto caseProject=QDir(caseFolder).filePath("case.ev3project");write(caseProject,QJsonDocument(caseManifest).toJson());
        check(!studio::ProjectImport::prepare(caseProject,destination,current,&rejected,&error),"Case-colliding legacy files cannot overwrite each other on Windows");
        const auto raw=temp.filePath("raw-files/raw.py");write(raw,"from hub import port\nprint('raw-spike')\n");
        studio::ProjectImport::Prepared standalone;
        check(studio::ProjectImport::prepare(raw,destination,current,&standalone,&error),qPrintable(error));
        check(standalone.scene["robots"].toArray().last().toObject()["controller"]=="SPIKE","Plain SPIKE source recognized independently");

        // Exercise the same native import action, source bookkeeping and bundle
        // saving that a selected workspace project uses.
        studio::MainWindow window;window.show();QApplication::processEvents();
        window.m_builder->setDeveloperCompilerOverride(true);
        window.m_loading=true;window.m_world->loadScene(current);window.m_projectDir=temp.filePath("native-current");QDir().mkpath(window.m_projectDir);
        window.m_projectPath.clear();window.m_programs.clear();window.m_programKinds.clear();window.m_programScopes.clear();window.m_pendingImportedBlocks.clear();window.m_sourceFiles.clear();window.m_assetFiles.clear();window.clearEditors();
        const auto baseSource=QDir(window.m_projectDir).filePath("base.cpp");
        write(baseSource,"int main(){ Print(\"base-import-ok\"); Wait(40);return 0;}\n");
        window.m_contextRobot=0;window.m_kind="cpp";window.m_entry=baseSource;window.m_programs[0]=baseSource;window.m_programKinds[0]="cpp";
        window.openSource(baseSource);window.m_stack->setCurrentIndex(1);window.m_workspace->setCurrentIndex(0);window.refreshRobots();window.m_loading=false;
        window.editor()->appendPlainText("// unsaved base work");const auto edited=window.editor()->source();
        window.addProjectToScene(mixed);window.addProjectToScene(second);
        check(unexpectedDialogs==0,"Valid native imports show no dialog or save prompt");
        check(window.m_world->scene()["robots"].toArray().size()==6&&window.m_programs.size()==6&&window.m_programScopes.size()==5,"Native action merges all four controller families and a second EV3");
        check(window.editor()->source()==edited&&window.editor()->isModified(),"Import preserves unsaved current program buffer");
        check(window.m_world->scene()["items"]==current["items"]&&window.m_world->scene()["description"]==current["description"],"Native import keeps active field");
        QMap<int,QString> kindsByController;
        int firstCpp=-1,secondCpp=-1,nxt=-1;
        for(const auto &value:window.m_world->scene()["robots"].toArray()) {
            const auto r=value.toObject();const int id=r["id"].toInt();const auto controller=r["controller"].toString();
            if(id&&controller=="EV3"){if(firstCpp<0)firstCpp=id;else secondCpp=id;}
            if(controller=="NXT")nxt=id;
        }
        check(firstCpp>=0&&secondCpp>=0&&window.helperSources(firstCpp).size()==1&&window.helperSources(secondCpp).size()==1&&window.helperSources(0).isEmpty(),"Each imported C++ program receives only its own helpers");
        check(window.helperSources(firstCpp).first()!=window.helperSources(secondCpp).first(),"Equal helper filenames resolve to distinct scoped files");
        window.configureBuild(firstCpp);
        check(window.m_builder->m_projectDirectory==window.m_programScopes[firstCpp]&&window.m_builder->m_assets.contains("data.txt"),"Compiler assets keep original relative names inside participant scope");
        const auto portable=temp.filePath("Combined.robomost");
        check(window.saveSources()&&window.writeProject(portable),"Combined project saves as one portable file");
        window.m_dirty=false;window.openProject(portable);
        if(window.m_world->scene()["robots"].toArray().size()!=6||window.m_programScopes.size()!=6)
            std::cerr<<"Reopened actors="<<window.m_world->scene()["robots"].toArray().size()<<" scopes="<<window.m_programScopes.size()<<'\n';
        check(window.m_world->scene()["robots"].toArray().size()==6&&window.m_programScopes.size()==6,"Shared field and every participant's explicit source root reopen from one portable project");
        check(window.helperSources(0).isEmpty(),"Reopened base actor never compiles copied helpers belonging to retained participant scopes");
        check(window.m_programs.size()==6&&window.helperSources(firstCpp).size()==1&&window.helperSources(secondCpp).size()==1,"Portable reopen preserves program ownership and isolated helpers");
        window.m_output->clear();window.runSimulation();
        const bool finished=until([&] {
            const auto text=window.m_output->toPlainText();
            return text.contains("base-import-ok")&&text.contains("EV3-import:111:111")&&text.contains("EV3-import:222:222")&&text.contains("ZM-import-ok:local-helper:111")&&text.contains("SPIKE-import-ok")&&!window.m_running&&!window.m_builder->busy();
        },180000);
        if(!finished)std::cerr<<window.m_output->toPlainText().toStdString()<<'\n';
        check(finished&&unexpectedDialogs==0,"One Start executes EV3/NXT/SPIKE/ZMROBO imported projects with local helpers/assets");
        check(QJsonDocument(window.m_world->snapshot(nxt)["screen"].toArray()).toJson().contains("NXT-import-ok"),"Imported NXC reaches its own native robot screen");
        check(!window.m_output->toPlainText().contains("Traceback")&&!window.m_python->running()&&window.m_processes.isEmpty(),"All participant processes finish cleanly");
#ifdef ROBOMOST_WEBENGINE
        const auto ev3Blocks=temp.filePath("EV3 blocks.zmblocks"), zmBlocks=temp.filePath("ZM blocks.zmblocks");
        write(ev3Blocks,QJsonDocument(studio::BlocksEditor::emptyProject("EV3")).toJson());
        write(zmBlocks,QJsonDocument(studio::BlocksEditor::emptyProject("E6")).toJson());
        {
            studio::MainWindow emptyWindow;
            emptyWindow.m_loading=true;
            auto empty=current;empty["robots"]=QJsonArray{};emptyWindow.m_world->loadScene(empty);
            emptyWindow.m_contextRobot=-1;emptyWindow.m_projectDir=temp.filePath("empty-current");
            emptyWindow.m_programs.clear();emptyWindow.m_programKinds.clear();emptyWindow.m_blockProjects.clear();
            emptyWindow.m_loading=false;emptyWindow.addProjectToScene(zmBlocks);
            check(emptyWindow.m_contextRobot>=0&&emptyWindow.m_kind=="blocks"&&emptyWindow.m_blocks->project()["controller"]=="E6", "Importing the first robot into an empty field activates its own block workspace");
            emptyWindow.m_dirty=false;
        }
        window.addProjectToScene(ev3Blocks);window.addProjectToScene(zmBlocks);
        check(window.m_pendingImportedBlocks.size()==2&&window.m_world->scene()["robots"].toArray().size()==8,"Two projects with uncached blocks remain explicitly pending");
        const auto originalKind=window.m_kind,originalEntry=window.m_entry;
        const int originalRobot=window.m_contextRobot;
        window.m_output->clear();window.runSimulation();
        const bool blocksFinished=until([&]{return window.m_pendingImportedBlocks.isEmpty()&&!window.m_running&&!window.m_builder->busy()&&window.m_output->toPlainText().contains("base-import-ok");},180000);
        if(!blocksFinished)std::cerr<<window.m_output->toPlainText().toStdString()<<'\n';
        check(blocksFinished&&unexpectedDialogs==0,"One Start automatically compiles both imported block projects before launching all participants");
        check(window.m_contextRobot==originalRobot&&window.m_kind==originalKind&&window.m_entry==originalEntry,"Automatic block preparation restores the original program context");
        check(window.m_programs.size()==8,"Each imported block participant receives its own generated program");
        check(window.saveSources()&&window.writeProject(portable),"Mixed text and block participants save into the same project");
        window.m_dirty=false;window.openProject(portable);
        int restoredBlocks=0;
        for(auto it=window.m_programKinds.cbegin();it!=window.m_programKinds.cend();++it)
            if(it.value()=="blocks") { ++restoredBlocks;check(!window.m_blockProjects.value(it.key()).isEmpty(),"Reopened block actor retains its workspace"); }
        check(restoredBlocks==2&&window.m_programs.size()==8&&window.m_programScopes.size()==8,"Portable reopen preserves both block workspaces, programs and every explicit source scope");
#endif
        const auto screenshotFolder=qEnvironmentVariable("ROBOMOST_UI_SCREENSHOT_DIR");
        if(!screenshotFolder.isEmpty()) {
            QDir().mkpath(screenshotFolder);window.resize(1460,940);window.m_workspace->setCurrentIndex(1);
            if(window.m_canvas)window.m_canvas->fitToView();QApplication::processEvents();
            check(window.grab().save(QDir(screenshotFolder).filePath("v08-mixed-scene.png")),"Actual shared eight-robot field screenshot saves");
        }
        window.m_dirty=false;
        std::cout<<checks<<" project import checks passed\n";
    } catch(const std::exception &failure) {
        std::cerr<<"FAIL after "<<checks<<" checks: "<<failure.what()<<'\n';return 1;
    }
    return 0;
}
