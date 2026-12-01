#include "ApplicationPaths.h"
#include "NXCCompiler.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMap>
#include <QProcess>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QStandardPaths>
#include <algorithm>
#include <functional>

namespace studio {
namespace {
constexpr int MaxSource = 2 * 1024 * 1024;
const QString Begin = "// <RoboMost:NXT ports>", End = "// </RoboMost:NXT ports>";
const QString ProgramPortsMarker = "// RoboMost: program ports";
struct Token { QString text; int at=0, length=0, line=1; bool word=false; };
struct Edit { int at, length; QString text; };
struct Scan { QVector<Token> tokens; QString masked; QList<QPair<int,QString>> comments; QString error; };
bool identStart(QChar c) { return c.isLetter() || c == '_'; }
bool identPart(QChar c) { return c.isLetterOrNumber() || c == '_'; }
bool fail(QString *error,const QString &message){if(error)*error=message;return false;}
QString location(const QString &file,int line,const QString &text){return QString("%1:%2:1: error: %3").arg(file).arg(line).arg(text);}
Scan scan(const QString &text) {
    Scan out;out.masked=text;int line=1;
    auto blank=[&](int a,int b){for(int j=a;j<b;++j)if(out.masked[j]!='\n'&&out.masked[j]!='\r')out.masked[j]=' ';};
    for(int i=0;i<text.size();) {
        const int start=i, firstLine=line;const auto c=text[i];
        if(c=='\n'){++line;++i;continue;}
        if(c.isSpace()){++i;continue;}
        if(c=='#'&&text.mid(text.lastIndexOf('\n',i)+1,i-text.lastIndexOf('\n',i)-1).trimmed().isEmpty()){
            int end=text.indexOf('\n',i);if(end<0)end=text.size();const auto directive=QRegularExpression("^#[ \t]*line[ \t]+([0-9]+)").match(text.mid(i,end-i));
            if(directive.hasMatch()){bool ok=false;const int target=directive.captured(1).toInt(&ok);if(ok&&target>0){line=target-1;i=end;continue;}}
        }
        if(text.mid(i,2)=="//") {i=text.indexOf('\n',i);if(i<0)i=text.size();out.comments.append({start,text.mid(start,i-start).trimmed()});blank(start,i);continue;}
        if(text.mid(i,2)=="/*") {const int end=text.indexOf("*/",i+2);if(end<0){out.error=QString("Незакрытый комментарий, строка %1.").arg(line);return out;}i=end+2;for(int j=start;j<i;++j)if(text[j]=='\n')++line;blank(start,i);continue;}
        if(c=='"'||c=='\'') {const QChar quote=c;++i;bool closed=false;while(i<text.size()){if(text[i]=='\\'){i=std::min(i+2,int(text.size()));continue;}if(text[i]=='\n')++line;if(text[i++]==quote){closed=true;break;}}if(!closed){out.error=QString("Незакрытая строка, строка %1.").arg(firstLine);return out;}blank(start,i);continue;}
        if(identStart(c)) {while(i<text.size()&&identPart(text[i]))++i;out.tokens.append({text.mid(start,i-start),start,i-start,line,true});continue;}
        ++i;out.tokens.append({QString(c),start,1,line,false});
        if(out.tokens.size()>200000){out.error="Слишком много элементов в программе NXC.";return out;}
    }
    return out;
}
QString quoted(QString value){value=QDir::fromNativeSeparators(value);value.replace('\\',"\\\\");value.replace('"',"\\\"");return '"'+value+'"';}
bool writeChanged(const QString &path,const QString &text,QString *error){
    QFile old(path);const auto bytes=text.toUtf8();if(old.open(QIODevice::ReadOnly)&&old.readAll()==bytes)return true;
    QDir().mkpath(QFileInfo(path).absolutePath());QSaveFile out(path);if(!out.open(QIODevice::WriteOnly)||out.write(bytes)!=bytes.size()||!out.commit())return fail(error,out.errorString());return true;
}
QSet<QString> wordSet(const QString &text) { const auto parts=text.split(' ',Qt::SkipEmptyParts);return QSet<QString>(parts.begin(),parts.end()); }
const QSet<QString> &functions(){
    static const QSet<QString> names=wordSet(QString("OnFwd OnFwdEx OnRev OnRevEx Off OffEx Float Coast CoastEx OnFwdReg OnFwdRegEx OnRevReg OnRevRegEx OnFwdSync OnFwdSyncEx OnRevSync OnRevSyncEx RotateMotor RotateMotorEx MotorTachoCount MotorRotationCount MotorBlockTachoCount MotorPower MotorActualSpeed MotorRunState ResetTachoCount ResetRotationCount ResetBlockTachoCount ResetAllTachoCounts SetSensor SetSensorType SetSensorMode SetSensorTouch SetSensorLight SetSensorSound SetSensorLowspeed SetSensorUltrasonic SetSensorColorFull SetSensorColorRed SetSensorColorGreen SetSensorColorBlue SetSensorColorNone Sensor SensorUS SensorRaw SensorNormalized SensorScaled SensorType SensorMode ResetSensor ButtonPressed BatteryLevel Wait Yield CurrentTick FirstTick StartTask StopTask StopAllTasks Stop Acquire Release ClearScreen TextOut NumOut PointOut LineOut RectOut CircleOut PlayTone PlayToneEx StopSound NumToStr StrToNum StrLen SubStr StrCat Random abs sqrt sin cos tan asin acos atan log log10 exp floor ceil trunc pow sign ArrayLen ArrayBuild ArrayInit ArraySubset SetNXTServoPosition SetNXTServoQuickPosition SetNXTServoSpeed NXTServoPosition NXTServoSpeed PlayFile PlayFileEx SoundState SoundFlags LogOpen LogText LogNumber LogValueAtTime LogClose ButtonCount ButtonPressCount ButtonReleaseCount ButtonState ResetSleepTimer SetSleepTimeout SleepTimeout SetSleepTime SleepTime SleepTimer PowerDown SetVolume Volume SetSoundVolume SoundVolume MidStr LeftStr RightStr strlen strcat strcpy strcmp toupper tolower isdigit isalpha isalnum isspace isupper islower ArraySum ArrayMean ArraySumSqr ArrayMin ArrayMax ArraySort I2CWrite I2CRead I2CCheckStatus I2CStatus I2CBytesReady LowspeedWrite LowspeedRead LowspeedCheckStatus LowspeedStatus LowspeedBytesReady ReadI2CRegister WriteI2CRegister UseRS485 RS485Initialize RS485Enable RS485Disable RS485DataAvailable RS485SendingData RS485Status RS485Write RS485Read SendRS485String SendRS485Number SendRS485Bool ConnectRobot DisconnectRobot RoundNumber WriteBytes WriteBytesEx ReadBytes Write Read SendMessage ReceiveMessage SendRemoteString SendRemoteNumber SendRemoteBool RemoteMessageWrite ReceiveRemoteString ReceiveRemoteNumber ReceiveRemoteBool atan2 sinh cosh tanh sind cosd tand asind acosd atand atan2d Pos StrIndex StrReplace atoi atol ByteArrayToStr ByteArrayToStrEx StrToByteArray EllipseOut FreeMemory CreateFile OpenFileRead OpenFileAppend CloseFile DeleteFile RenameFile WriteString WriteLnString ReadLnString"));
    return names;
}
const QSet<QString> &constants(){
    static const QSet<QString> names=wordSet(QString("OUT_A OUT_B OUT_C OUT_AB OUT_AC OUT_BC OUT_ABC IN_1 IN_2 IN_3 IN_4 S1 S2 S3 S4 BTNEXIT BTNRIGHT BTNLEFT BTNCENTER BTN1 BTN2 BTN3 BTN4 LCD_LINE1 LCD_LINE2 LCD_LINE3 LCD_LINE4 LCD_LINE5 LCD_LINE6 LCD_LINE7 LCD_LINE8 SENSOR_TYPE_NONE SENSOR_TYPE_TOUCH SENSOR_TYPE_LIGHT SENSOR_TYPE_LIGHT_ACTIVE SENSOR_TYPE_LIGHT_INACTIVE SENSOR_TYPE_SOUND_DB SENSOR_TYPE_SOUND_DBA SENSOR_TYPE_LOWSPEED SENSOR_TYPE_LOWSPEED_9V SENSOR_TYPE_COLORFULL SENSOR_TYPE_COLORRED SENSOR_TYPE_COLORGREEN SENSOR_TYPE_COLORBLUE SENSOR_TYPE_COLORNONE SENSOR_TOUCH SENSOR_LIGHT SENSOR_NXTLIGHT SENSOR_SOUND SENSOR_LOWSPEED SENSOR_LOWSPEED_9V SENSOR_COLORFULL SENSOR_COLORRED SENSOR_COLORGREEN SENSOR_COLORBLUE SENSOR_COLORNONE SENSOR_MODE_RAW SENSOR_MODE_BOOL SENSOR_MODE_EDGE SENSOR_MODE_PULSE SENSOR_MODE_PERCENT SENSOR_MODE_CELSIUS SENSOR_MODE_FAHRENHEIT SENSOR_MODE_ROTATION OUT_REGMODE_IDLE OUT_REGMODE_SPEED OUT_REGMODE_SYNC RESET_NONE RESET_COUNT RESET_BLOCK_COUNT RESET_ROTATION_COUNT RESET_ALL OUT_RUNSTATE_IDLE OUT_RUNSTATE_RAMPUP OUT_RUNSTATE_RUNNING OUT_RUNSTATE_RAMPDOWN DRAW_OPT_NORMAL DRAW_OPT_CLEAR_WHOLE_SCREEN DRAW_OPT_CLEAR_EXCEPT_STATUS DRAW_OPT_INVERT DRAW_OPT_LOGICAL_COPY DRAW_OPT_FILL_SHAPE NO_ERR TRUE FALSE INPUT_BLACKCOLOR INPUT_BLUECOLOR INPUT_GREENCOLOR INPUT_YELLOWCOLOR INPUT_REDCOLOR INPUT_WHITECOLOR PI MS_ADDR_NXTSERVO NXTSERVO_POS_CENTER NXTSERVO_POS_MIN NXTSERVO_POS_MAX NXTSERVO_SERVO_1 NXTSERVO_SERVO_2 NXTSERVO_SERVO_3 NXTSERVO_SERVO_4 NXTSERVO_SERVO_5 NXTSERVO_SERVO_6 NXTSERVO_SERVO_7 NXTSERVO_SERVO_8 NA BTNSTATE_PRESSED_STATE LDR_SUCCESS LDR_NOMOREHANDLES LDR_NOSPACE LDR_EOF LDR_FILENOTFOUND LDR_FILEISBUSY LDR_FILEISFULL LDR_FILEEXISTS LDR_ILLEGALFILENAME LDR_ILLEGALHANDLE"));
    return names;
}
QMap<QString,QString> aliases(const QJsonObject &robot,QString *error) {
    QMap<QString,QString> out;
    auto add=[&](const QString &text,const QString &port){
        for(const auto &name:text.split(QRegularExpression("[,;\\s]+"),Qt::SkipEmptyParts)) {
            if(!QRegularExpression("^[A-Za-z_][A-Za-z_0-9]*$").match(name).hasMatch()||name.startsWith("rm_nxc_")||functions().contains(name)||constants().contains(name)||QStringList{"main","task","int","float","bool","string","byte","long","short","char","unsigned","signed","mutex","void","if","else","for","while","return","break","continue","switch","case","default","struct","typedef","const","true","false"}.contains(name)){fail(error,"Недопустимое или зарезервированное имя порта NXC: "+name);return false;}
            if(out.contains(name)){fail(error,"Повторяется имя устройства: "+name);return false;}out[name]=port;
        }return true;
    };
    const auto motors=robot["motorNames"].toObject();
    for(auto it=motors.begin();it!=motors.end();++it){if(it.key().size()!=1||it.key()[0]<'A'||it.key()[0]>'C'){if(!it.value().toString().trimmed().isEmpty())fail(error,"У NXT моторные порты только A, B и C.");continue;}if(!add(it.value().toString(),"OUT_"+it.key()))return {};}
    for(const auto &v:robot["sensors"].toArray()){const auto s=v.toObject();const int port=s["port"].toInt();if(port<1||port>4){fail(error,"У NXT четыре входа датчиков.");return {};}if(!add(s["name"].toString(),"IN_"+QString::number(port)))return {};}
    return out;
}
struct Translator {
    QString directory, runtime, error;
    QMap<QString,QString> headers;
    QSet<QString> active;
    QMap<QString,QString> allTasks;
    QSet<QString> allFunctions, allMacros;
    QMap<QString,QSet<QString>> calls;
    int files=0;
    bool translate(QString text,const QString &filename,QString *result,bool entry,int depth=0) {
        if(depth>32||++files>128||text.toUtf8().size()>MaxSource){error="Программа NXC или цепочка заголовков слишком большая.";return false;}
        auto lexical=scan(text);if(!lexical.error.isEmpty()){error=filename+": "+lexical.error;return false;}
        QVector<Edit> edits;QVector<QPair<int,int>> replaced;
        auto add=[&](int at,int length,const QString &value){edits.append({at,length,value});if(length>0)replaced.append({at,at+length});};
        QRegularExpression includes("^[ \\t]*#[ \\t]*include[ \\t]*([<\"])([^>\"\\r\\n]+)[>\"]",QRegularExpression::MultilineOption);
        auto inc=includes.globalMatch(text);
        while(inc.hasNext()){
            const auto m=inc.next();if(lexical.masked.mid(m.capturedStart(),m.captured(0).indexOf('#')+1).trimmed().isEmpty())continue;
            const auto name=m.captured(2);
            if(name=="NXCDefs.h"||name=="NBCCommon.h"||name=="RoboMostNXT.h"){add(m.capturedStart(),m.capturedLength(),QString());continue;}
            if(m.captured(1)!="\""){error=location(filename,text.left(m.capturedStart()).count('\n')+1,"В 2D доступны NXCDefs.h и локальные заголовки NXC; библиотека "+name+" не поддерживается.");return false;}
            const auto path=QFileInfo(QDir(QFileInfo(filename).absolutePath()).filePath(name)).canonicalFilePath();
            if(path.isEmpty()){error="Не найден заголовок NXC: "+name;return false;}
            if(active.contains(path)){error="Циклическое включение заголовка NXC: "+path;return false;}
            if(!headers.contains(path)){
                QFile file(path);if(file.size()>MaxSource||!file.open(QIODevice::ReadOnly)){error="Не удалось прочитать заголовок NXC: "+path;return false;}
                const auto destination=QDir(directory).filePath("include-"+QString::fromLatin1(QCryptographicHash::hash(path.toUtf8(),QCryptographicHash::Sha256).toHex().left(16))+".hpp");
                active.insert(path);QString body;if(!translate(QString::fromUtf8(file.readAll()),path,&body,false,depth+1))return false;active.remove(path);
                if(!writeChanged(destination,"#pragma once\n#line 1 "+quoted(path)+"\n"+body,&error))return false;headers[path]=destination;
            }
            add(m.capturedStart(),m.capturedLength(),"#include "+quoted(headers[path]));
        }
        auto covered=[&](int at){for(const auto &range:replaced)if(at>=range.first&&at<range.second)return true;return false;};
        const auto &tokens=lexical.tokens;
        QMap<QString,QString> tasksMap;
        const QSet<QString> unsupported=wordSet(QString("asm asminclude namespace class template new delete throw try catch public private protected using std nullptr auto constexpr operator virtual dynamic_cast reinterpret_cast static_cast const_cast sizeof wchar_t thread_local union safecall compchktype compchkvalue syscall exitto priority Precedes Follows"));
        for(int i=0;i<tokens.size();++i){
            const auto &t=tokens[i];if(covered(t.at))continue;
            if(unsupported.contains(t.text)){error=location(filename,t.line,"Конструкция "+t.text+" пока не поддерживается адаптером NXC для 2D. Для сборки программы NXT используй NBC.");return false;}
            if(t.text=="task"){
                if(i+3>=tokens.size()||!tokens[i+1].word||tokens[i+2].text!="("||tokens[i+3].text!=")"){error=location(filename,t.line,"Задача NXC объявляется как task имя().");return false;}
                const auto name=tokens[i+1].text;if(tasksMap.contains(name)){error=location(filename,t.line,"Задача объявлена дважды: "+name);return false;}
                if(allTasks.contains(name)){error=location(filename,t.line,"Задача объявлена в нескольких файлах: "+name);return false;}
                tasksMap[name]="rm_nxc_task_"+name;allTasks[name]=tasksMap[name];add(t.at,t.length,"void");
            }
            if(t.text==":"&&i+1<tokens.size()&&tokens[i+1].text==":"){error=location(filename,t.line,"Пространства имён C++ не являются синтаксисом NXC.");return false;}
        }
        if(entry&&!tasksMap.contains("main")){error=location(filename,1,"В программе NXC нужна задача task main().");return false;}
        for(auto it=allTasks.begin();it!=allTasks.end();++it)tasksMap[it.key()]=it.value();
        QSet<QString> userFunctions,macros;
        const QSet<QString> types={"int","float","bool","byte","long","short","char","string","void"};
        auto macroMatches=QRegularExpression("^[ \\t]*#[ \\t]*define[ \\t]+([A-Za-z_][A-Za-z_0-9]*)",QRegularExpression::MultilineOption).globalMatch(lexical.masked);
        while(macroMatches.hasNext())macros.insert(macroMatches.next().captured(1));
        macros.unite(allMacros);allMacros.unite(macros);
        for(int i=1;i+1<tokens.size();++i)if(types.contains(tokens[i-1].text)&&tokens[i].word&&tokens[i+1].text=="(")userFunctions.insert(tokens[i].text);
        userFunctions.unite(allFunctions);allFunctions.unite(userFunctions);
        for(int i=0;i+1<tokens.size();++i){
            const auto &token=tokens[i];if(covered(token.at)||!token.word||tokens[i+1].text!="(")continue;
            if(tasksMap.contains(token.text)&&(i==0||tokens[i-1].text!="task")){error=location(filename,token.line,"Задача NXC запускается через StartTask, а не вызовом функции.");return false;}
            if(functions().contains(token.text)||tasksMap.contains(token.text)||userFunctions.contains(token.text)||macros.contains(token.text)||types.contains(token.text)||QStringList{"if","while","for","switch","until","repeat","defined","return"}.contains(token.text))continue;
            error=location(filename,token.line,"Функция "+token.text+" не входит в поддерживаемый API NXC для 2D.");return false;
        }
        // NXC does not support recursive functions. Reject a cycle before the
        // host compiler could accidentally grant C++ recursion semantics.
        for(int i=1;i+1<tokens.size();++i){
            if(!types.contains(tokens[i-1].text)||!tokens[i].word||tokens[i+1].text!="("||covered(tokens[i].at))continue;
            int depth=1,j=i+2;for(;j<tokens.size()&&depth;++j){if(tokens[j].text=="(")++depth;else if(tokens[j].text==")")--depth;}
            if(depth||j>=tokens.size()||tokens[j].text!="{")continue;
            const auto name=tokens[i].text;int braces=1;for(++j;j<tokens.size()&&braces;++j){if(tokens[j].text=="{")++braces;else if(tokens[j].text=="}")--braces;else if(tokens[j].word&&j+1<tokens.size()&&tokens[j+1].text=="("&&userFunctions.contains(tokens[j].text))calls[name].insert(tokens[j].text);}
        }
        if(entry){QSet<QString> visiting,done;std::function<bool(const QString&)> cyclic=[&](const QString&name){if(visiting.contains(name))return true;if(done.contains(name))return false;visiting.insert(name);for(const auto &next:calls[name])if(cyclic(next))return true;visiting.remove(name);done.insert(name);return false;};for(const auto &name:calls.keys())if(cyclic(name)){error=location(filename,1,"Рекурсивные вызовы функций не поддерживаются NXC.");return false;}}
        for(int i=0;i+1<tokens.size();++i){const auto &t=tokens[i];if(covered(t.at))continue;
            if(types.contains(t.text)&&tokens[i+1].text=="*"){error=location(filename,t.line,"Указатели C/C++ не входят в синтаксис NXC.");return false;}
            if(types.contains(t.text)&&tokens[i+1].text=="("){error=location(filename,t.line,"Приведение типа как в C++ не поддерживается NXC; присвой значение переменной нужного типа.");return false;}
            if(t.text=="("&&i+2<tokens.size()&&types.contains(tokens[i+1].text)&&tokens[i+2].text==")"){error=location(filename,t.line,"Приведение (тип) не поддерживается NXC; присвой значение переменной нужного типа.");return false;}
        }
        // Typed one-dimensional NXC arrays become checked desktop containers.
        const QSet<QString> valueTypes={"int","float","bool","byte","long","short","char","string"};
        for(int i=0;i+3<tokens.size();++i){
            const auto &t=tokens[i];if(covered(t.at)||!valueTypes.contains(t.text)||!tokens[i+1].word||tokens[i+2].text!="[")continue;
            int close=i+3;while(close<tokens.size()&&tokens[close].text!="]")++close;if(close>=tokens.size()){error=location(filename,t.line,"Не закрыта размерность массива NXC.");return false;}
            if(close+1<tokens.size()&&tokens[close+1].text=="["){error=location(filename,t.line,"Многомерные массивы NXC пока не поддерживаются в 2D.");return false;}
            if(i>0&&(tokens[i-1].text=="unsigned"||tokens[i-1].text=="signed")){error=location(filename,t.line,"Массивы с составным типом signed/unsigned пока не поддерживаются в 2D.");return false;}
            const auto type=t.text=="byte"||t.text=="string"?"::robomost::nxc::"+t.text:QStringList{"int","short","long","char"}.contains(t.text)?"::robomost::nxc::"+t.text+"_t":t.text;
            const auto count=text.mid(tokens[i+2].at+1,tokens[close].at-tokens[i+2].at-1).trimmed();
            const auto after=close+1<tokens.size()?tokens[close+1].text:QString();
            if(after==")"||after==","){error=location(filename,t.line,"Параметры-массивы NXC пока требуют отдельного текстового проекта NBC.");return false;}
            add(t.at,t.length,"::robomost::nxc::Array<"+type+">");
            if(!count.isEmpty()&&after!="="){add(tokens[i+2].at,1,"(");add(tokens[close].at,1,")");}
            else add(tokens[i+2].at,tokens[close].at+1-tokens[i+2].at,QString());

        }
        for(int i=0;i<tokens.size();++i){
            const auto &t=tokens[i];if(covered(t.at))continue;
            if((t.text=="unsigned"||t.text=="signed")&&i+1<tokens.size()&&QStringList{"int","short","long","char"}.contains(tokens[i+1].text)){add(t.at,tokens[i+1].at+tokens[i+1].length-t.at,"::robomost::nxc::"+QString(t.text=="unsigned"?"u":"")+tokens[i+1].text+"_t");continue;}
            if(QStringList{"int","short","long","char"}.contains(t.text)){add(t.at,t.length,"::robomost::nxc::"+t.text+"_t");continue;}
            if(t.word&&tasksMap.contains(t.text)){add(t.at,t.length,tasksMap[t.text]);continue;}
            if(t.word&&(functions().contains(t.text)||constants().contains(t.text)||t.text=="byte"||t.text=="string"||t.text=="mutex")){add(t.at,t.length,"::robomost::nxc::"+t.text);continue;}
            if(t.text=="start"||t.text=="stop"){
                if(i+2>=tokens.size()||!tasksMap.contains(tokens[i+1].text)||tokens[i+2].text!=";"){error=location(filename,t.line,"Ожидается start имя_задачи; или stop имя_задачи;");return false;}
                add(t.at,t.length,"::robomost::nxc::"+QString(t.text=="start"?"StartTask(":"StopTask("));add(tokens[i+2].at,0,")");continue;
            }
            if((t.text=="while"||t.text=="until"||t.text=="repeat")&&i+1<tokens.size()&&tokens[i+1].text=="("){
                int nesting=1,j=i+2;for(;j<tokens.size()&&nesting;++j){if(tokens[j].text=="(")++nesting;else if(tokens[j].text==")")--nesting;}if(nesting){error=location(filename,t.line,"Не закрыто условие цикла.");return false;}const auto &close=tokens[j-1];
                if(t.text=="repeat"){
                    const auto name="rm_nxc_repeat_"+QString::number(t.at);
                    add(t.at,t.length,"for (int "+name+"=0, "+name+"_limit=int");
                    add(close.at+1,0,"; ::robomost::nxc::Condition("+name+"<"+name+"_limit); ++"+name+")");
                }else{if(t.text=="until")add(t.at,t.length,"while");add(tokens[i+1].at+1,0,t.text=="until"?"::robomost::nxc::Condition(! (":"::robomost::nxc::Condition(");add(close.at,0,t.text=="until"?"))":")");}
            }
            if(t.text=="for"&&i+1<tokens.size()&&tokens[i+1].text=="("){
                int nesting=1;QVector<int> semis;int j=i+2;for(;j<tokens.size()&&nesting;++j){if(tokens[j].text=="(")++nesting;else if(tokens[j].text==")")--nesting;else if(nesting==1&&tokens[j].text==";")semis.append(j);}if(semis.size()!=2){error=location(filename,t.line,"Ожидается цикл for с тремя частями.");return false;}
                const int begin=tokens[semis[0]].at+1, end=tokens[semis[1]].at;const bool empty=text.mid(begin,end-begin).trimmed().isEmpty();add(begin,0,"::robomost::nxc::Condition("+(empty?QString("true"):QString()));add(end,0,")");
            }
        }
        std::stable_sort(edits.begin(),edits.end(),[](const Edit&a,const Edit&b){return a.at>b.at||(a.at==b.at&&a.length>b.length);});
        int boundary=text.size()+1;for(const auto &e:edits){if(e.at+e.length>boundary&&e.length>0)continue;text.replace(e.at,e.length,e.text);boundary=std::min(boundary,e.at);}
        if(entry){
            QString declarations;for(auto it=tasksMap.begin();it!=tasksMap.end();++it)declarations+="void "+it.value()+"();\n";
            text="#include "+quoted(runtime+"/nxt/nxc_runtime.h")+"\n"+declarations+"#line 1 "+quoted(filename)+"\n"+text+"\n#line 1 \"RoboMost NXC entry\"\nint main() { return ::robomost::nxc::Run("+tasksMap.value("main")+"); }\n";
        }
        *result=text;return true;
    }
};
} // namespace

QString NXCCompiler::runtimeDirectory(){
    const auto installed=ApplicationPaths::dataDirectory()+"/runtime";if(QFileInfo::exists(installed+"/nxt/nxc_runtime.h"))return installed;
#ifdef STUDIO_SOURCE_DIR
    return QString::fromUtf8(STUDIO_SOURCE_DIR)+"/runtime";
#else
    return installed;
#endif
}
QString NXCCompiler::starter(){return QStringLiteral("#include \"RoboMostNXT.h\"\n\ntask main()\n{\n}\n");}
QJsonArray NXCCompiler::catalog(){
    QString root=ApplicationPaths::dataDirectory()+"/resources/nxt";
#ifdef STUDIO_SOURCE_DIR
    if(!QFileInfo::exists(root+"/commands.json"))root=QString::fromUtf8(STUDIO_SOURCE_DIR)+"/resources/nxt";
#endif
    QFile file(root+"/commands.json");if(!file.open(QIODevice::ReadOnly))return {};return QJsonDocument::fromJson(file.readAll()).array();
}
PortDeclarationUpdate NXCCompiler::synchronizeAliases(const QString &source,const QJsonObject &robot,bool programOwned){
    PortDeclarationUpdate out{source,{},{}};
    const auto lexical=scan(source);if(!lexical.error.isEmpty()){out.error=lexical.error;return out;}
    QList<QPair<int,bool>> markers;
    for(const auto &comment:lexical.comments)if(comment.second==Begin||comment.second==End){const int line=source.lastIndexOf('\n',comment.first)+1;if(source.mid(line,comment.first-line).trimmed().isEmpty())markers.append({line,comment.second==Begin});}
    int start=-1,end=-1;
    if(!markers.isEmpty()){
        if(markers.size()!=2||!markers[0].second||markers[1].second){out.error="Неверные или повторяющиеся границы блока портов NXC.";return out;}
        start=markers[0].first;end=source.indexOf('\n',markers[1].first);end=end<0?source.size():end+1;
        const auto body=source.mid(start,end-start).split('\n');
        for(const auto &line:body){auto row=line.trimmed();if(row.isEmpty()||row.startsWith("//")||QRegularExpression("^#define\\s+[A-Za-z_][A-Za-z_0-9]*\\s+(?:OUT_[ABC]|IN_[1-4])\\s*(?://.*)?$").match(row).hasMatch())continue;out.error="В блоке портов NXC есть пользовательский код. Перенеси его за границы блока.";return out;}
        for(const auto &line:body) if(!programOwned && line.trimmed()==ProgramPortsMarker) return out;
    }
    QString error;const auto map=aliases(robot,&error);if(!error.isEmpty()){out.error=error;return out;}
    auto original=source;if(start>=0)original.remove(start,end-start);const auto body=scan(original);
    for(auto it=map.begin();it!=map.end();++it){
        auto pattern=QRegularExpression("(^[ \\t]*#[ \\t]*(?:define|undef)[ \\t]+"+QRegularExpression::escape(it.key())+"\\b)",QRegularExpression::MultilineOption);
        if(pattern.match(body.masked).hasMatch()){out.error="Имя порта NXC уже определено вручную: "+it.key();return out;}
        for(int i=0;i<body.tokens.size();++i)if(body.tokens[i].text==it.key()){
            const auto prev=i?body.tokens[i-1].text:QString(),next=i+1<body.tokens.size()?body.tokens[i+1].text:QString();
            if(QStringList{"int","float","long","short","char","byte","string","bool","mutex"}.contains(prev)||next=="="){out.error="Имя порта NXC уже используется переменной: "+it.key();return out;}
        }
    }
    const auto newline=source.contains("\r\n")?QString("\r\n"):QString("\n");QString block;
    if(!map.isEmpty() || programOwned){block=Begin+newline;if(programOwned)block+=ProgramPortsMarker+newline;for(auto it=map.begin();it!=map.end();++it)block+="#define "+it.key()+" "+it.value()+newline;block+=End+newline;}
    if(start>=0)out.text.replace(start,end-start,block);else if(!block.isEmpty())out.text=block+newline+source;
    if(!QRegularExpression("^\\s*#include\\s*[<\"]RoboMostNXT\\.h[>\"]",QRegularExpression::MultilineOption).match(out.text).hasMatch())out.text="#include \"RoboMostNXT.h\""+newline+out.text;
    out.changed=out.text!=source;return out;
}
QString NXCCompiler::prepareSource(const QString &source,const QString &directory,const QJsonObject &robot,QString *error){
    QFile file(source);if(file.size()>MaxSource||!file.open(QIODevice::ReadOnly)){fail(error,"Не удалось прочитать программу NXC: "+source);return {};}
    return prepareText(QString::fromUtf8(file.readAll()),QFileInfo(source).absoluteFilePath(),directory,robot,error);
}
QString NXCCompiler::prepareText(const QString &text,const QString &filename,const QString &directory,const QJsonObject &robot,QString *error){
    if(robot["controller"].toString()!="NXT"){fail(error,"Программу NXC можно назначить только контроллеру NXT.");return {};}
    const auto update=synchronizeAliases(text,robot);if(!update.error.isEmpty()){fail(error,update.error);return {};}
    Translator compiler;compiler.directory=QFileInfo(directory).absoluteFilePath();compiler.runtime=runtimeDirectory();QString converted;
    QString translationText=text;
    if(update.text!=text){
        // Validate/update the managed block, but place its replacement at the same
        // source location and restore the following student line with #line.
        const auto start=text.indexOf(Begin), stop=start<0?-1:text.indexOf(End,start);
        QString aliasBlock;const auto updatedStart=update.text.indexOf(Begin),updatedEnd=updatedStart<0?-1:update.text.indexOf(End,updatedStart);
        if(updatedStart>=0&&updatedEnd>=0)aliasBlock=update.text.mid(updatedStart,updatedEnd+End.size()-updatedStart)+"\n";
        if(start>=0&&stop>=0){int end=text.indexOf('\n',stop);end=end<0?text.size():end+1;const int nextLine=text.left(end).count('\n')+1;translationText.replace(start,end-start,aliasBlock+"#line "+QString::number(nextLine)+" "+quoted(filename)+"\n");}
        else if(!aliasBlock.isEmpty())translationText=aliasBlock+"#line 1 "+quoted(filename)+"\n"+text;
    }
    if(!compiler.translate(translationText,filename,&converted,true)){fail(error,compiler.error);return {};}
    const auto destination=QDir(compiler.directory).filePath("nxc_program.cpp");
    if(!writeChanged(destination,converted,error))return {};return destination;
}
QStringList NXCCompiler::brickArguments(const QString &source,const QString &output,bool enhancedFirmware) { QStringList args{QFileInfo(source).absoluteFilePath(), "-I="+runtimeDirectory()+"/nxt", "-O="+QFileInfo(output).absoluteFilePath(), "-sm-"}; if(enhancedFirmware)args<<"-EF"; return args; }
QString NXCCompiler::executable(QString *error){
    const auto configured=QSettings().value("tools/nbc").toString();if(!configured.isEmpty()){if(QFileInfo(configured).isFile())return configured;fail(error,"Не найден указанный компилятор NBC: "+configured);return {};}
#ifdef Q_OS_WIN
    const QString name="nbc.exe";
#else
    const QString name="nbc";
#endif
    for(const auto &root:QStringList{ApplicationPaths::dataDirectory()+"/toolchains/nxt",runtimeDirectory()+"/nxt/nbc"})if(QFileInfo::exists(root+"/"+name))return root+"/"+name;
    const auto found=QStandardPaths::findExecutable(name);if(!found.isEmpty())return found;
    fail(error,"Для сборки NXT в .rxe нужен компилятор NBC/NXC. Укажи nbc в настройках средств NXT. Запуск .nxc в 2D доступен отдельно.");return {};
}
bool NXCCompiler::compileBrick(const QString &source,const QString &directory,QString *binary,QString *diagnostics){
    QString reason;const auto compiler=executable(&reason);if(compiler.isEmpty())return fail(diagnostics,reason);
    QDir().mkpath(directory);const auto target=QDir(directory).absoluteFilePath(QFileInfo(source).completeBaseName()+".rxe");QFile::remove(target);
    QProcess process;process.setWorkingDirectory(QFileInfo(source).absolutePath());process.setProcessChannelMode(QProcess::MergedChannels);
    process.start(compiler,brickArguments(source,target));
    if(!process.waitForStarted(5000))return fail(diagnostics,process.errorString());
    if(!process.waitForFinished(30000)){process.kill();process.waitForFinished(1000);QFile::remove(target);return fail(diagnostics,"Компилятор NBC не завершил работу за 30 секунд.");}
    const auto output=QString::fromLocal8Bit(process.readAll());if(diagnostics)*diagnostics=output;
    QFile file(target);if(process.exitStatus()!=QProcess::NormalExit||process.exitCode()!=0||!file.open(QIODevice::ReadOnly)||!file.read(16).startsWith("MindstormsNXT")){QFile::remove(target);if(output.isEmpty())return fail(diagnostics,"NBC не создал корректную программу NXT .rxe.");return false;}
    if(binary)*binary=target;return true;
}
} // namespace studio
