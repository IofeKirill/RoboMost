#include "app/TaskSyntax.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QTemporaryDir>
#include <iostream>

namespace {
int checks = 0, failures = 0;
void check(bool value, const char *message) {
    ++checks;
    if (!value) { ++failures; std::cerr << "FAIL " << message << '\n'; }
}
bool write(const QString &path, const QString &text) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(text.toUtf8()) == text.toUtf8().size();
}
}

int main(int argc, char **argv) {
    QCoreApplication application(argc, argv);
    if (argc == 4 && QString::fromUtf8(argv[1]) == "--prepare") {
        QFile input(QString::fromUtf8(argv[2]));
        if (!input.open(QIODevice::ReadOnly)) return 2;
        QString error;
        const auto text = studio::TaskSyntax::prepareText(QString::fromUtf8(input.readAll()),
                                                         input.fileName(), &error);
        if (text.isNull()) { std::cerr << error.toStdString() << '\n'; return 3; }
        return write(QString::fromUtf8(argv[3]), text) ? 0 : 4;
    }
    QString error;
    const auto prepare = [&](const QString &source) {
        return studio::TaskSyntax::prepareText(source, "student.cpp", &error);
    };
    const QString ordinary = "int task=1; struct Object { int startTask(int); }; int main(){for(;;)break;return 1'000==1000?0:1;}";
    check(prepare(ordinary) == ordinary, "ordinary C++ is unchanged without task extension syntax");
    const QString source = R"source(#include <string>
// task Fake(){while(true){}}
const auto text = u8R"delim(task Fake(){while(true){}} startTask(Fake);)delim";
const char quote = '\'';
#define LOOP while(true)
#define TEXT \
    "task Hidden(){while(true){}}"
void before(){startTask(Worker);}
task Worker(){while(true){}}
int main(){stopTask(Worker);}
)source";
    const QString prepared = prepare(source);
    check(!prepared.isNull(), qPrintable(error));
    check(prepared.startsWith("void Worker(); \n#line 1 \"student.cpp\"\n#include"), "tasks are declared before first use and original diagnostics are restored");
    check(prepared.contains("// task Fake(){while(true){}}"), "comments stay unchanged");
    check(prepared.contains("u8R\"delim(task Fake(){while(true){}} startTask(Fake);)delim\""), "prefixed raw literals stay unchanged");
    check(prepared.contains("#define LOOP while(true)"), "macro definitions stay unchanged");
    check(prepared.count("CheckCancelled()") == 1, "literals/comments/directives do not acquire checks");
    check(prepare("task Worker(int x){}").isNull() && error.contains("без параметров"), "task parameters have a clear diagnostic");
    check(prepare("task Worker();").isNull() && error.contains("прототипы"), "task prototypes have a clear diagnostic");
    check(prepare("namespace n {task Worker(){}}").isNull() && error.contains("уровне файла"), "namespaced tasks are explicitly unsupported");
    check(prepare("void f(){task Worker(){}}").isNull() && error.contains("уровне файла"), "nested tasks are explicitly unsupported");
    check(prepare("task Worker(){\n while(true) {\n}").isNull() && error.contains("student.cpp:1:1:"), "frontend errors refer to the original student file");
    check(prepare("task main(){}").contains("int main(){ return 0; }"), "task main receives an explicit return for the wrapped entry");
    check(prepare("void helper(){for(;;){}} int main(){startTask(helper);}").contains("for(;;){::ev3studio::detail::CheckCancelled();}"), "named API calls enable cancellation in ordinary helper functions");

    // Compile and execute real C++ after transformation. This checks statement
    // boundaries, dangling else, ranges, do/while and pure CPU cancellation.
    if (argc >= 2) {
        QTemporaryDir directory;
        const QString program = R"source(#include <atomic>
#include <stdexcept>
std::atomic<int> checks{0};
namespace ev3studio { namespace detail { void CheckCancelled(){if(++checks>10000)throw 7;} }}
void startTask(void(*)()){}
task CPU(){while(true) ;}
void helper(){int x=0; for(int i=0;i<3;++i) if(i==1) ++x; else x+=2;
 if(x!=5)throw std::runtime_error("dangling else");
 for(int i=0;i<3;++i) while(x<8) ++x;
 do if(x<10) ++x; else break; while(true);
 int values[]={1,2,3};for(int value:values) x+=value;
 for(int i=0;i<1;++i) try {++x;}catch(...){--x;}
 if(x!=17)throw std::runtime_error("statement semantics");}
int main(){helper();try{CPU();}catch(int value){return value==7&&checks>10000?0:2;}return 3;}
)source";
        const QString cpp = directory.filePath("program.cpp"), binary = directory.filePath("program");
        check(write(cpp, prepare(program)), "prepared behavioral program is written");
        QProcess compiler;
        compiler.start(QString::fromUtf8(argv[1]), {"-std=c++17", cpp, "-o", binary});
        const bool compiled = compiler.waitForFinished(30000) && compiler.exitStatus() == QProcess::NormalExit && compiler.exitCode() == 0;
        check(compiled, qPrintable(QString::fromUtf8(compiler.readAllStandardError())));
        if (compiled) {
            QProcess process;
            process.start(binary, QStringList{});
            const bool finished = process.waitForFinished(5000);
            if (!finished) { process.kill(); process.waitForFinished(); }
            check(finished && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
                  qPrintable("prepared loops preserve behavior and pure CPU loop cancels: " + QString::fromUtf8(process.readAllStandardError())));
        }
        const QString bad = directory.filePath("bad.cpp");
        check(write(bad, prepare("task Worker(){}\nint main(){\nunknownStudentSymbol();\n}")), "diagnostic example is written");
        compiler.start(QString::fromUtf8(argv[1]), {"-std=c++17", "-c", bad, "-o", directory.filePath("bad.o")});
        compiler.waitForFinished(30000);
        const QString diagnostics = QString::fromUtf8(compiler.readAllStandardError());
        check(compiler.exitCode() != 0 && diagnostics.contains("student.cpp:3:"), "native compiler diagnostic points at the original line after generated declarations");
    }
    std::cout << checks << " task syntax checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
