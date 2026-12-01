#include <QtWidgets>
#include <QtTest/QTest>
#include <QtTest/QSignalSpy>
#include <iostream>
#include <stdexcept>
#include "editor/CodeEditor.h"
#include "arduino/ArduinoReference.h"
namespace {
int checks=0;
void require(bool ok,const char *message){++checks;if(!ok)throw std::runtime_error(message);}
QPoint point(studio::CodeEditor &editor,const QString &token){
    const int at=editor.source().indexOf(token);require(at>=0,"Probe token exists");
    QTextCursor cursor(editor.document());cursor.setPosition(at+token.size()-2);
    return editor.cursorRect(cursor).center();
}
void settle(){for(int n=0;n<3;++n)QApplication::processEvents(QEventLoop::AllEvents,20);}

QColor syntaxInk(const studio::CodeEditor &editor, const QString &token) {
    const int offset = editor.source().indexOf(token);
    require(offset >= 0, "Highlight probe exists");
    const auto block = editor.document()->findBlock(offset);
    const int start = offset - block.position();
    for (const auto &range : block.layout()->formats()) {
        if (range.start <= start && range.start + range.length >= start + token.size())
            return range.format.foreground().color();
    }
    return {};
}

void checkArduinoHighlighting(studio::CodeEditor &editor) {
    const QString code = QStringLiteral(
        "#include <Servo.h>\n#include \"board.h\"\n"
        "void setup() {\n    pinMode(LED_BUILTIN, OUTPUT);\n"
        "    Serial.begin(9600);\n    Serial.println(\"while // still a string\");\n}\n"
        "void loop() {\n    if (digitalRead(2)) delay(0x10);\n}\n"
        "/* comment\n#include <inside.h>\n*/\n// digitalWrite(13, HIGH);\n");
    editor.setSource(code);
    for (const bool light : {false, true}) {
        editor.setLightTheme(light);
        settle();
        const auto type = syntaxInk(editor, "void");
        const auto function = syntaxInk(editor, "setup");
        const auto comment = syntaxInk(editor, "// digitalWrite(13, HIGH);");
        const auto string = syntaxInk(editor, "\"while // still a string\"");
        require(type.isValid() && function.isValid() && type != function, "C++ type and function use distinct ink");
        require(syntaxInk(editor, "loop") == function && syntaxInk(editor, "pinMode") == function &&
                syntaxInk(editor, "println") == function, "Arduino entry points and library calls share function ink");
        const auto control = syntaxInk(editor, "if");
        require(control.isValid() && control != type && control != function, "Control words have their own ink");
        require(syntaxInk(editor, "9600").isValid() && syntaxInk(editor, "9600") != function &&
                syntaxInk(editor, "0x10") == syntaxInk(editor, "9600"), "Decimal and hexadecimal literals have their own ink");
        require(syntaxInk(editor, "LED_BUILTIN").isValid() && syntaxInk(editor, "LED_BUILTIN") != type,
                "Arduino constants have their own ink");
        require(comment.isValid() && string.isValid() && string != comment &&
                syntaxInk(editor, "#include <inside.h>") == comment, "Strings and multiline comments take precedence");
        require(syntaxInk(editor, "#include").isValid() && syntaxInk(editor, "#include") != string &&
                syntaxInk(editor, "<Servo.h>") == string && syntaxInk(editor, "\"board.h\"") == string,
                "Include directives and header names are readable");
        require(!editor.extraSelections().isEmpty(), "The current line retains its highlight");
        const auto row = editor.extraSelections().first().format.background().color();
        const auto base = editor.palette().color(QPalette::Base);
        const auto text = editor.palette().color(QPalette::Text);
        require(row != base && qAbs(row.lightness() - base.lightness()) < qAbs(text.lightness() - base.lightness()) / 10,
                "The Arduino current line is visible without a strong accent");
    }
}
}
int main(int argc,char **argv){
    QApplication app(argc,argv);QTemporaryDir temp;
    QCoreApplication::setOrganizationName("RoboMostTests");QCoreApplication::setApplicationName("ArduinoEditorReference");
    QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,temp.path());
    try{
        studio::CodeEditor editor;editor.resize(1000,750);editor.show();
        editor.setCppCommands(studio::arduino::ArduinoReference::completionCommands());
        const QString source=QStringLiteral(
            "#include <Servo.h>\n#include <AccelStepper.h>\n#include <GyverStepper2.h>\n"
            "Servo arm;\nAccelStepper motor(AccelStepper::DRIVER,2,3);\n"
            "GStepper2<STEPPER2WIRE> axis(200,4,5);\nGStepper2<STEPPER2WIRE> stepper(200,6,7);\n"
            "// Servo fake;\nconst char *text=\"Servo imaginary;\";\n"
            "void setup(){pinMode(13,OUTPUT);Serial.begin(9600);Wire.begin();arm.attach(9);}\n"
            "void loop(){motor.run();axis.tick();stepper.tick();fake.attach(9);imaginary.attach(8);}\n");
        editor.setSource(source);editor.markSaved();settle();
        for(const auto &probe:QList<QPair<QString,QString>>{{"arm.attach","Servo"},{"motor.run","AccelStepper"},{"axis.tick","GStepper2"},{"stepper.tick","GStepper2"}}){
            const auto command=editor.commandAt(point(editor,probe.first));require(!command.isEmpty(),"Declared user object resolves a real library API");
            require(command.value("ownerClass").toString()==probe.second,"User object resolves to its own class");
        }
        for(const auto &token:QStringList{"pinMode","Serial.begin","Wire.begin"})require(!editor.commandAt(point(editor,token)).isEmpty(),"Standard Arduino command has help");
        require(editor.commandAt(point(editor,"fake.attach")).isEmpty(),"A commented-out declaration creates no false object");
        require(editor.commandAt(point(editor,"imaginary.attach")).isEmpty(),"A string literal creates no false object");
        require(editor.source()==source&&!editor.isModified(),"Looking up help never changes code");
        QSignalSpy spy(&editor,&studio::CodeEditor::commandHelpRequested);
        auto triggerInfo=[&editor]{
            if(auto *menu=qobject_cast<QMenu*>(QApplication::activePopupWidget())){
                if(auto *info=menu->findChild<QAction*>("editorCommandInfo"))info->trigger();
                menu->close();
            }
        };
        const auto where=point(editor,"arm.attach");
        QTimer::singleShot(30,&editor,triggerInfo);
        QTimer::singleShot(1000,&editor,[]{if(auto *menu=qobject_cast<QMenu*>(QApplication::activePopupWidget()))menu->close();});
        QContextMenuEvent context(QContextMenuEvent::Mouse,where,editor.viewport()->mapToGlobal(where));
        QApplication::sendEvent(editor.viewport(),&context);settle();
        require(spy.count()==1&&spy.first().first().toJsonObject().value("ownerClass")=="Servo","Context information emits the exact library record for the right help pane");
        require(editor.source()==source&&!editor.isModified(),"Context help preserves the unsaved state");
        editor.setSource(source+"\narm.at");editor.moveCursor(QTextCursor::End);settle();
        QTest::keyClick(&editor,Qt::Key_Space,Qt::ControlModifier);settle();
        auto *completer=editor.findChild<QCompleter*>();require(completer,"Completion object exists");
        bool attach=false;
        for(int row=0;row<completer->completionModel()->rowCount();++row)attach|=completer->completionModel()->index(row,0).data(Qt::UserRole).toString()=="arm.attach";
        require(attach,"Completion preserves the user's object name");
        const auto before=editor.source();editor.setLightTheme(true);editor.setLightTheme(false);settle();
        require(editor.source()==before,"Theme refresh preserves custom instance completion and source");
        completer->popup()->hide();
        checkArduinoHighlighting(editor);
        studio::CodeEditor plain;plain.setSource("void loop(){}");require(plain.commandAt(QPoint(5,5)).isEmpty(),"Plain robot C++ does not borrow the Arduino reference");
        editor.setLanguage("python");editor.setPythonCommands({});settle();
        require(editor.commandAt(where).isEmpty(),"Arduino contextual records stay out of Python");
        std::cout<<"PASS editor_arduino_reference_tests "<<checks<<" checks\n";return 0;
    }catch(const std::exception &e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
}
