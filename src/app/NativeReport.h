#pragma once
#include "Localization.h"
#include "../editor/CodeEditor.h"
#include <QMessageBox>
#include <QPushButton>
#include <QJsonArray>
#include <QPointer>

namespace studio::NativeReport {
inline QString ui(const char *ru,const char *en,const char *be,const char *kk,const char *zh) {
    const auto &l=Localization::language();
    return QString::fromUtf8(l=="en"?en:l=="be"?be:l=="kk"?kk:l=="zh-Hans"?zh:ru);
}
inline QString lineLabel(int n) {
    return ui("Строка %1","Line %1","Радок %1","%1-жол","第 %1 行").arg(n);
}
// Parse compiler coordinates only. Python frame numbers are never source positions.
inline QJsonArray parse(const QString &log,const QString &path,const QString &source) {
    static const QRegularExpression gcc(R"rx(^(.+?):(\d+):(?:(\d+):)?\s*(?:fatal )?(error|warning):\s*(.+)$)rx");
    static const QRegularExpression bare(R"rx(^\s*(?:static\s+)?(?:void|int|auto|float|double|long|bool|char)\s+(\w+)\s*\(\s*([a-zA-Z_]\w*)\s*\)\s*\{?\s*$)rx");
    static const QRegularExpression undeclared(R"rx(['‘]([^'’]+)['’] (?:was not declared|undeclared))rx");
    const auto lines=source.split('\n');
    QJsonArray errors,warnings;
    QSet<QString> seen;
    for(const auto &row:log.split('\n')){
        const auto m=gcc.match(row.trimmed());
        if(!m.hasMatch())continue;
        const auto file=QDir::fromNativeSeparators(m.captured(1));
        if(file!="<stdin>" && file!="program.c" && file!="program.cpp" && file!="rm_editor" &&
           file!=QDir::fromNativeSeparators(path) && file!=QFileInfo(path).fileName()) continue;
        const int n=m.captured(2).toInt();
        if(n<1 || n>lines.size())continue;
        const auto &line=lines[n-1];
        const bool warn=m.captured(4)=="warning";
        QString msg=m.captured(5);
        int start=qBound(0,m.captured(3).toInt()-1,int(line.size()));
        const auto decl=bare.match(line),missing=undeclared.match(msg);
        if(!warn && decl.hasMatch() && (msg.contains("declared void") ||
           (missing.hasMatch() && missing.captured(1)==decl.captured(2)))){
            start=decl.capturedStart(2);
            msg=ui("Ошибка объявления функции %1. Не указан тип параметра %2. Например, %3.",
                   "Invalid declaration of %1. Missing type for %2. Example: %3.",
                   "Памылка аб’явы функцыі %1. Не пазначаны тып %2. Напрыклад, %3.",
                   "%1 функциясында %2 параметрінің түрі жоқ. Мысалы, %3.",
                   "函数 %1 的参数 %2 缺少类型。示例：%3。")
                .arg(decl.captured(1),decl.captured(2),QString(line).insert(start,"int ").trimmed());
        } else if(!warn && missing.hasMatch()){
            msg=ui("Имя %1 не объявлено. Проверь написание и область видимости.",
                "%1 is undeclared. Check spelling and scope.","Імя %1 не аб’яўлена. Правер напісанне і вобласць бачнасці.",
                "%1 атауы жарияланбаған. Жазылуы мен ауқымын тексер.","%1 未声明。请检查拼写及作用域。").arg(missing.captured(1));
        }
        const auto key=QString::number(n)+"/"+QString::number(start)+"/"+msg;
        if(seen.contains(key))continue;
        seen.insert(key);
        int end=start;
        while(end<line.size() && (line[end].isLetterOrNumber() || line[end]=='_'))++end;
        if(start==end && start>0 && start==line.size())--start;
        (warn?warnings:errors).append(QJsonObject{{"line",n},{"start",start},{"end",qMax(end,start+1)},{"message",msg},{"warning",warn}});
    }
    for(const auto &w:warnings)errors.append(w);
    return errors;
}

inline QString show(QWidget *parent, QJsonObject report, std::function<void(int,QString)> jump={},QString source={}) {
    const auto phase=report["phase"].toString(),path=report["path"].toString(),log=report["log"].toString();
    if(source.isEmpty() && phase=="compile"){
        QFile f(path);
        if(f.open(QIODevice::ReadOnly))source=QString::fromUtf8(f.read(2097152));
    }
    int line=0;
    QString msg;
    if(phase=="compile"){
        QStringList items;
        for(const auto &value:parse(log,path,source)){
            auto d=value.toObject();
            if(d["warning"].toBool())continue;
            int n=d["line"].toInt();
            if(!line)line=n;
            items.append(lineLabel(n)+". "+d["message"].toString());
            if(items.size()==5)break;
        }
        msg=items.isEmpty()?ui("Не удалось собрать программу. Проверь подключённые библиотеки и выбранный контроллер.","Build failed. Check the included libraries and selected controller.","Зборка не ўдалася. Правер бібліятэкі і выбраны кантролер.","Бағдарлама жиналмады. Кітапханалар мен таңдалған контроллерді тексеріңіз.","编译失败。请检查引入的库和所选控制器。"):items.join("\n");
    } else if (phase=="memory") {
        msg=ui("GetData(%1) вызвана с неверным адресом. Выбери ячейку от 1 до %2.",
               "Invalid GetData(%1) address. Choose a cell from 1 to %2.",
               "Няправільны адрас GetData(%1). Выберы ячэйку ад 1 да %2.",
               "GetData(%1) мекенжайы қате. 1 мен %2 арасындағы ұяшықты таңдаңыз.",
               "GetData(%1) 地址无效。请选择 1 到 %2 之间的存储单元。")
               .arg(log,QString::number(report["number"].toInt()));
    } else if(phase=="initialization"){
        msg=ui("Команда %1 вызвана до начала программы. Перенеси вызов в task1().",
               "%1 called before startup. Move it into task1().","Выклік %1 да запуску. Перанясі яго ў task1().",
               "%1 іске қосылғанға дейін шақырылды. Оны task1() ішіне көшіріңіз.","启动前调用了 %1。请移至 task1()。").arg(log);
    } else if(phase=="load"){
        msg=ui("Модель не смогла загрузить библиотеку программы. task1() ещё не запускалась.",
               "The simulator could not load the program library. task1() has not started.",
               "Мадэль не загрузіла бібліятэку. task1() яшчэ не запускалася.",
               "Бағдарлама кітапханасы жүктелмеді. task1() іске қосылмады.","模拟器无法加载程序库。task1() 尚未运行。");
        if(report["number"].toInt())msg+=" (WinError "+QString::number(report["number"].toInt())+")";
    } else if(phase=="runtime"){
        msg=ui("Ошибка выполнения","Runtime error","Памылка выканання","Орындау қатесі","运行错误")+" · "+log.left(300);
    } else msg=ui("Не удалось запустить модель. Проверь настройки контроллера и включи одну задачу task1().",
        "Could not start the simulator. Check the controller settings and enable only task1().",
        "Не ўдалося запусціць мадэль. Правер налады кантролера і ўключы толькі task1().",
        "Модель іске қосылмады. Контроллер баптауларын тексеріп, тек task1() қосыңыз.",
        "模拟器启动失败。请检查控制器设置并仅启用 task1()。");
    auto *box=new QMessageBox(QMessageBox::Warning,"RoboMost · C/C++",QString(),QMessageBox::Close,parent);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setTextFormat(Qt::PlainText);
    box->setText(msg);
    if(line && jump){
        auto *button=box->addButton(lineLabel(line),QMessageBox::ActionRole);
        QObject::connect(button,&QPushButton::clicked,box,[=]{jump(line,msg.section('\n',0,0));});
    }
    box->open();
    return msg;
}
}
