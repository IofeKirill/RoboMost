#pragma once
#include <QtWidgets>
#include <QProcess>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include "../app/ApplicationPaths.h"
#include "../app/NXCCompiler.h"
namespace studio {
// USB provisioning is deliberately a separate dialog/process. It never shares
// the EV3 connection or treats an RXE as an ARM executable.
class NXTSetupDialog final : public QDialog {
    QProcess process;
    QPlainTextEdit *output;
    QLineEdit *resource;
    QList<QPushButton*> actions;
    QString folder,backup,operationDirectory,toolProgram;
    QStringList toolArguments;
    QTemporaryDir transportDirectory;
    QStringList queue;
    bool flashing=false;
    QString commandOutput,currentCommand;
    QTimer deadline;
    static bool hasError(const QString &text){
        static const QRegularExpression pattern("(?:^|\\n)\\s*(?:error\\b|failed\\b|unable\\b|cannot\\b|could\\s+not\\b)|(?:firmware|download|upload|transfer|connection)[^\\r\\n]{0,80}\\bfailed\\b",QRegularExpression::CaseInsensitiveOption);
        return pattern.match(text).hasMatch();
    }
    QPushButton *button(const QString &name,const std::function<void()> &fn) {
        auto *b=new QPushButton(name,this);actions.append(b);layout()->addWidget(b);
        connect(b,&QPushButton::clicked,this,fn);return b;
    }
    void next(){
        if(queue.isEmpty()){for(auto *b:actions)b->setEnabled(true);resource->setEnabled(true);flashing=false;return;}
        auto command=queue.takeFirst();currentCommand=command;output->appendPlainText(command.section('=',0,0)+QStringLiteral("…"));
        process.setWorkingDirectory(operationDirectory);
        commandOutput.clear();resource->setEnabled(false);
        process.start(toolProgram,toolArguments+QStringList{"/COM="+resource->text().trimmed(),command});deadline.start(flashing?180000:30000);
    }
    void run(const QStringList &commands,bool firmware=false,const QString &directory={}){
        if(process.state()!=QProcess::NotRunning)return;
        operationDirectory=directory.isEmpty()?transportDirectory.path():directory;
        if(operationDirectory.isEmpty()){output->appendPlainText("Не удалось создать временную папку для USB-операции.");return;}
        flashing=firmware;queue=commands;for(auto *b:actions)b->setEnabled(false);next();
    }
    void transfer(const QString &file,const QString &action,bool firmware=false) {
        const auto name=firmware?QString("firmware.rfw"):QFileInfo(file).fileName();
        const auto target=transportDirectory.filePath(name);QFile::remove(target);
        if(!QFile::copy(file,target)){QMessageBox::warning(this,"NXT","Не удалось подготовить файл для передачи.");return;}
        run(firmware?QStringList{action+name,"-versions","-deviceinfo"}:QStringList{action+name},firmware);
    }
protected:
    void reject() override {if(process.state()!=QProcess::NotRunning){QMessageBox::information(this,"NXT","Дождись завершения операции с блоком.");return;}QDialog::reject();}
    void closeEvent(QCloseEvent *event) override {if(process.state()!=QProcess::NotRunning)event->ignore();else QDialog::closeEvent(event);}
public:
    bool verifiedEnhanced=false,firmwareChecked=false;
    explicit NXTSetupDialog(QWidget *parent=nullptr,const QString &program={},const QString &toolRoot={}):QDialog(parent){
        setObjectName("nxtSetupDialog");setWindowTitle("NXT — подключение, программы и прошивка");resize(740,650);setLayout(new QVBoxLayout);
        folder=toolRoot.isEmpty()?NXCCompiler::runtimeDirectory()+"/nxt":toolRoot;
#ifdef Q_OS_MACOS
        const auto data=ApplicationPaths::dataDirectory();
        if(toolRoot.isEmpty()){
            toolProgram=data+"/python/bin/python3";
            toolArguments=QStringList{"-I","-B",data+"/toolchains/nxt/NeXTTool.py"};
        }else{
            toolProgram=folder+"/tools/NeXTTool.exe";
        }
        const auto connectionHint=QStringLiteral("Проверь USB-кабель и разрешение macOS на подключение аксессуара.");
#else
        toolProgram=folder+"/tools/NeXTTool.exe";
        const auto connectionHint=QStringLiteral("Проверь USB и драйвер Fantom.");
#endif
        auto *intro=new QLabel("Подключи один NXT или NXT 2.0 по USB. Закрой другие программы, работающие с блоком. Для расширенного NXC используется прошивка 1.32 из комплекта RoboMost. Перепрошивка стирает файлы блока.");intro->setWordWrap(true);layout()->addWidget(intro);
        auto *advanced=new QCheckBox("Указать USB-адрес вручную",this);layout()->addWidget(advanced);
        resource=new QLineEdit("usb",this);resource->setVisible(false);connect(advanced,&QCheckBox::toggled,resource,&QWidget::setVisible);resource->setObjectName("nxtResource");resource->setPlaceholderText("usb или выбранный USB resource из списка найденных блоков");layout()->addWidget(resource);
#ifdef Q_OS_MACOS
        resource->setPlaceholderText("usb или usb:шина:адрес из списка найденных блоков");
#endif
        output=new QPlainTextEdit(this);output->setReadOnly(true);output->setObjectName("nxtDeviceOutput");layout()->addWidget(output);
        process.setProcessChannelMode(QProcess::MergedChannels);
        connect(&process,&QProcess::readyReadStandardOutput,this,[this]{auto text=QString::fromLocal8Bit(process.readAllStandardOutput());commandOutput+=text;output->appendPlainText(text);});
        connect(&process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this,connectionHint](int code,QProcess::ExitStatus status){
            deadline.stop();
            if(code||status!=QProcess::NormalExit||hasError(commandOutput)){
                queue.clear();output->appendPlainText("Операция не завершена успешно. "+connectionHint);
            }else if(currentCommand=="-versions"&&commandOutput.contains("firmware",Qt::CaseInsensitive)){
                firmwareChecked=true;
                verifiedEnhanced=QRegularExpression("(?:^|[^0-9])1\\.32(?:[^0-9]|$)").match(commandOutput).hasMatch();
                output->appendPlainText(verifiedEnhanced?"Подтверждена Enhanced NXC 1.32. Профиль компилятора будет обновлён после закрытия окна.":"Прошивка 1.32 не подтверждена. Для полного справочника установи Enhanced NXC 1.32.");
            }
#ifdef Q_OS_MACOS
            else if(currentCommand.startsWith("-firmware=")){
                // USB re-enumerates the same brick after firmware startup.
                resource->setText("usb");
            }
#endif
            next();
        });
        connect(&process,&QProcess::errorOccurred,this,[this,connectionHint](QProcess::ProcessError error){if(error==QProcess::FailedToStart){deadline.stop();queue.clear();output->appendPlainText("Не удалось запустить инструмент NXT. "+connectionHint);next();}});
        deadline.setSingleShot(true);connect(&deadline,&QTimer::timeout,this,[this]{queue.clear();process.kill();output->appendPlainText("Превышено время ожидания. Если прошивка прервана, используй режим восстановления NXT и повтори установку.");});
        button("Найти USB-блоки",[this]{run({"-listbricks=0"});});
        button("Проверить блок и версию прошивки",[this]{run({"-versions","-deviceinfo","-battery"});});
        button("Сохранить файлы блока…",[this]{auto d=QFileDialog::getExistingDirectory(this,"Папка резервной копии NXT");if(d.isEmpty())return;backup=d;run({"-listfiles=*.*","-upload=*.*"},false,backup);});
        button("Установить Enhanced NXC 1.32…",[this]{
            const auto file=folder+"/firmware/lms_arm_nbcnxc_132.rfw";QFile manifest(folder+"/firmware/manifest.json"),image(file);
            if(!manifest.open(QIODevice::ReadOnly)||!image.open(QIODevice::ReadOnly)){QMessageBox::warning(this,"NXT","Прошивка отсутствует в комплекте RoboMost.");return;}
            const auto expected=QJsonDocument::fromJson(manifest.readAll()).object()["files"].toObject()[QFileInfo(file).fileName()].toString();
            if(expected.isEmpty()||QString::fromLatin1(QCryptographicHash::hash(image.readAll(),QCryptographicHash::Sha256).toHex())!=expected){QMessageBox::warning(this,"NXT","Контрольная сумма прошивки не совпадает. Установка отменена.");return;}
            if(QMessageBox::warning(this,"Перепрошивка NXT","Все файлы NXT будут стёрты. Сохрани резервную копию. Обеспечь питание блока и не отключай USB. Подтверждаешь установку на единственный подключённый NXT?",QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
            transfer(file,"-firmware=",true);
        });
        button("Восстановление не загружающегося NXT",[this,connectionHint]{QMessageBox::information(this,"Восстановление NXT","Подключи USB и обеспечь питание. Удерживай аппаратную кнопку Reset на задней стороне NXT около 5 секунд: в режиме загрузчика блок может щёлкать. Затем выбери установку Enhanced NXC 1.32. "+connectionHint);});
#ifdef Q_OS_WIN
        button("Драйвер USB NXT…",[this]{const auto installer=folder+"/drivers/LegoMindstormsNXTdriver64.msi";if(QFileInfo::exists(installer))QDesktopServices::openUrl(QUrl::fromLocalFile(installer));else QDesktopServices::openUrl(QUrl("https://www.robotc.net/"));output->appendPlainText("Заверши установку LEGO NXT Driver в системном окне Windows, затем повтори поиск USB-блоков.");});
#endif
        button("Загрузить программу RXE…",[this,program]{auto file=program;if(file.isEmpty())file=QFileDialog::getOpenFileName(this,"Программа NXT",{},"NXT (*.rxe)");if(file.isEmpty())return;QFile rx(file);if(!rx.open(QIODevice::ReadOnly)||!rx.read(16).startsWith("MindstormsNXT")){QMessageBox::warning(this,"NXT","Файл не является программой RXE.");return;}if(QFileInfo(file).fileName().toLatin1()!=QFileInfo(file).fileName().toUtf8()||QFileInfo(file).fileName().size()>19){QMessageBox::warning(this,"NXT","Для блока нужно латинское имя файла не длиннее 19 символов.");return;}transfer(file,"-download=");});
        button("Загрузить файл ресурса…",[this]{const auto file=QFileDialog::getOpenFileName(this,"Ресурс NXT",{},"Ресурсы NXT (*.rso *.ric *.txt *.dat)");if(file.isEmpty())return;const auto name=QFileInfo(file).fileName();if(!QRegularExpression("^[A-Za-z0-9_.-]{1,19}$").match(name).hasMatch()||QFileInfo(file).size()>60000){QMessageBox::warning(this,"NXT","Ресурс: латинское имя до 19 символов и размер не более 60000 байтов.");return;}transfer(file,"-download=");});
        button("Запустить программу на NXT…",[this]{bool ok=false;auto name=QInputDialog::getText(this,"NXT","Имя программы на блоке (*.rxe)",QLineEdit::Normal,{},&ok);if(ok&&!name.isEmpty()&&!name.contains('/')&&!name.contains('\\'))run({"-run="+name});});
        button("Остановить программу NXT",[this]{run({"-stop"});});
        auto *close=new QDialogButtonBox(QDialogButtonBox::Close,this);connect(close,&QDialogButtonBox::rejected,this,&NXTSetupDialog::reject);layout()->addWidget(close);
#if defined(Q_OS_MACOS)
        if(!QFileInfo(toolProgram).isExecutable()||(!toolArguments.isEmpty()&&!QFileInfo::exists(toolArguments.last()))){
            for(auto *b:actions)b->setEnabled(false);
            output->appendPlainText("В этой сборке отсутствуют USB-инструменты NXT.");
        }
#elif !defined(Q_OS_WIN)
        for(auto *b:actions)b->setEnabled(false);output->appendPlainText("В этом комплекте USB-инструмент NXT отсутствует. Виртуальный NXT доступен на Linux.");
#endif
    }
};
}
