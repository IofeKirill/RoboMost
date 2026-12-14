#pragma once
#include "NativeReport.h"
#include "ControllerProfile.h"
#include "BuildManager.h"
#include "TaskSyntax.h"
#include "PortDeclarations.h"
#include <QProcess>
#include <QTimer>
#include <QTemporaryDir>
#include <memory>

namespace studio::NativeCheck {
inline void start(CodeEditor *e, quint64 revision, QString path, QString source, QJsonObject robot,
                  QString board={}, const QMap<QString,QString> &files={}) {
    if(source.size()>512*1024 || path.isEmpty())return;
    if(auto *old=e->findChild<QProcess*>("nativeCheck")){
        old->setObjectName("obsolete");
        old->kill();
    }
    const auto root=ApplicationPaths::dataDirectory();
    const auto runtime=root+"/runtime";
    const auto id=robot["controller"].toString("EV3");
    const auto lang=ControllerProfile::sourceKind(path);
    QString exe=root+"/toolchains/desktop/bin/g++.exe";
    QStringList args{"-fsyntax-only","-Wall","-Wextra","-fmax-errors=16","-fdiagnostics-color=never","-ftabstop=1"};
    QString prefix;
    auto tmp=std::make_shared<QTemporaryDir>();
    if(!tmp->isValid())return;
    if(!board.isEmpty() || lang=="ino"){
        const auto sdk=root+"/arduino-sdk";
        const auto hw=sdk+"/data/packages/arduino";
        const auto avr=hw+"/hardware/avr/1.8.8";
        exe=hw+"/tools/avr-gcc/7.3.0-atmel3.6.1-arduino7/bin/avr-g++.exe";
        bool mega=board=="mega", nano=board=="nano";
        args<<"-x"<<"c++"<<"-std=gnu++11"<<"-fpermissive"<<"-fno-exceptions"
            <<(mega?"-mmcu=atmega2560":"-mmcu=atmega328p")<<"-DARDUINO=10819"<<"-DARDUINO_ARCH_AVR"
            <<(mega?"-DARDUINO_AVR_MEGA2560":nano?"-DARDUINO_AVR_NANO":"-DARDUINO_AVR_UNO")
            <<"-I"+avr+"/cores/arduino"<<"-I"+avr+"/variants/"+(mega?"mega":nano?"eightanaloginputs":"standard");
        if(!source.contains(QRegularExpression(R"((?:^|\n)\s*#\s*define\s+F_CPU\b)")))args<<"-DF_CPU=16000000L";
        for(auto it=files.begin();it!=files.end();++it){
            if(QFileInfo(it.key()).fileName()!=it.key() || !it.key().endsWith(".h",Qt::CaseInsensitive))continue;
            QFile header(tmp->filePath(it.key()));
            if(header.open(QIODevice::WriteOnly))header.write(it.value().toUtf8());
        }
        for(const auto &base:{avr+"/libraries",sdk+"/user/libraries"}){
            for(const auto &dir:QDir(base).entryInfoList(QDir::Dirs|QDir::NoDotAndDotDot)){
                const auto folder=dir.absoluteFilePath();
                args<<"-I"+(QFileInfo(folder+"/src").isDir()?folder+"/src":folder);
            }
        }
        if(lang=="ino")prefix="#include <Arduino.h>\n";
    } else if(ControllerProfile::zmNative(id,lang)){
        const auto sdk=runtime+"/zmrobo/e6c/boards/"+id;
        exe=root+"/toolchains/e6/bin/arm-none-eabi-gcc.exe";
        if(!QFileInfo(exe).isFile())exe=root+"/toolchains/desktop/bin/g++.exe";
        args<<"-x"<<(lang=="cpp"?"c++":"c")<<(lang=="cpp"?"-std=gnu++17":"-std=gnu99")
            <<"-fsigned-char"<<"-I"+sdk<<"-include"<<sdk+"/zmrobo.h";
        if(lang=="cpp")args<<"-fno-exceptions"<<"-fno-rtti";
        else args<<"-Werror=implicit-function-declaration";
    } else if(VexIQ::matches(robot)){
        const auto generated=VexIQ::synchronizeDeclarations(source,robot,false);
        const auto match=VexIQ::generatedDeclarations(generated.text,false);
        if(match.hasMatch())prefix="#include <vex.h>\n"+match.captured()+"\n";
        args<<"-x"<<"c++"<<"-std=c++17"<<"-I"+runtime+"/vex/host"<<"-I"+runtime;
    } else if(id=="EV3" || id.isEmpty()){
        QString reason;
        source=TaskSyntax::prepareText(source,"rm_editor",&reason);
        if(source.isNull())return;
        prefix=PortDeclarations::guardedDeclarations(PortDeclarations::programConfiguration(source,robot))+"\n#define main ev3_user_main\n";
        args<<"-x"<<"c++"<<"-std=c++17"<<"-I"+runtime;
    } else return;
#ifndef Q_OS_WIN
    exe=board.isEmpty()?QStringLiteral("g++"):QStringLiteral("avr-g++");
#else
    if(!QFileInfo(exe).isFile())return;
#endif
    args<<"-I"+QFileInfo(path).absolutePath()<<"-";
    auto *p=new QProcess(e);
    p->setObjectName("nativeCheck");
    p->setWorkingDirectory(tmp->path());
    auto env=QProcessEnvironment::systemEnvironment();
    env.insert("LC_ALL","C");
    env.insert("PATH",QFileInfo(exe).absolutePath()+QDir::listSeparator()+env.value("PATH"));
    p->setProcessEnvironment(env);
    const auto visible=e->toPlainText();
    QObject::connect(p,&QProcess::finished,e,[e,p,revision,path,visible,tmp](int,QProcess::ExitStatus status){
        if(status==QProcess::NormalExit && p->objectName()=="nativeCheck" && e->toPlainText()==visible)
            e->setPythonDiagnostics(revision,NativeReport::parse(QString::fromUtf8(p->readAllStandardError()),path,visible));
        p->deleteLater();
    });
    QObject::connect(p,&QProcess::errorOccurred,p,[p](QProcess::ProcessError err){if(err==QProcess::FailedToStart)p->deleteLater();});
    QTimer::singleShot(10000,p,[p]{if(p->state()!=QProcess::NotRunning)p->kill();});
    p->start(exe,args);
    p->write((prefix+"#line 1 \"rm_editor\"\n"+source+"\n").toUtf8());
    p->closeWriteChannel();
}
}
