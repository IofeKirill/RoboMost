#include "editor/CodeEditor.h"
#include <QAbstractItemView>
#include <QApplication>
#include <QCompleter>
#include <QDebug>
#include <QEventLoop>
#include <QJsonObject>
#include <QIcon>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QSettings>
#include <QSyntaxHighlighter>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextLayout>
#include <QTimer>

namespace {
int checks = 0;
void check(bool condition, const char *description) {
    ++checks;
    if (!condition) qFatal("Python editor check failed: %s", description);
}
bool completion(const studio::CodeEditor &editor, const QString &word) {
    const auto *model = editor.findChild<QCompleter *>()->model();
    for (int row = 0; row < model->rowCount(); ++row)
        if (model->index(row, 0).data(Qt::UserRole).toString() == word) return true;
    return false;
}
QTextCharFormat format(const QTextBlock &block, int at) {
    for (const auto &range : block.layout()->formats())
        if (at >= range.start && at < range.start + range.length) return range.format;
    return {};
}
void highlight(studio::CodeEditor &editor) {
    for (auto *highlighter : editor.findChildren<QSyntaxHighlighter *>()) highlighter->rehighlight();
    QApplication::processEvents();
}
void key(studio::CodeEditor &editor, int code, const QString &text = {}, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    editor.findChild<QCompleter *>()->popup()->hide();
    QKeyEvent event(QEvent::KeyPress, code, modifiers, text);
    QApplication::sendEvent(&editor, &event);
}
void end(studio::CodeEditor &editor, const QString &source) {
    editor.setSource(source);
    editor.moveCursor(QTextCursor::End);
    highlight(editor);
}

void completionGeometryChecks() {
    studio::CodeEditor editor;
    editor.resize(500, 300);
    editor.setLanguage("python");
    editor.setPythonCommands(QJsonArray{QJsonObject{{"id", "motor.SetPower"},
                                                  {"signature", "motor.SetPower(port, speed)"}}});
    editor.show();
    end(editor, "# completion stays below or above the active line\nmotor.SetP");
    key(editor, Qt::Key_Space, " ", Qt::ControlModifier);
    QApplication::processEvents();
    auto *popup = editor.findChild<QCompleter *>()->popup();
    check(popup->isVisible(), "matching completion opens a popup");
    const auto caret = editor.cursorRect();
    const QRect globalCaret(editor.viewport()->mapToGlobal(caret.topLeft()), caret.size());
    const QRect globalPopup(popup->mapToGlobal(QPoint()), popup->size());
    check(globalPopup.bottom() < globalCaret.top() || globalPopup.top() > globalCaret.bottom(),
          "completion popup does not cover the active input line");

    QKeyEvent opening(QEvent::KeyPress, Qt::Key_ParenLeft, Qt::ShiftModifier, "(");
    QApplication::sendEvent(&editor, &opening);
    check(!popup->isVisible(), "a typed opening parenthesis dismisses stale completion");
    check(editor.source().endsWith("motor.SetP()"), "an opening parenthesis inserts its pair");
    const auto beforeClosing = editor.textCursor().position();
    key(editor, Qt::Key_ParenRight, ")", Qt::ControlModifier | Qt::AltModifier);
    check(editor.source().endsWith("motor.SetP()") && editor.textCursor().position() == beforeClosing + 1,
          "an AltGr closing parenthesis advances past the existing closer");
}


void signatureChecks() {
    QTabWidget tabs;
    auto *library = new studio::CodeEditor;
    auto *editor = new studio::CodeEditor;
    tabs.addTab(library, "my_device.py");
    tabs.addTab(editor, "main.py");
    tabs.setCurrentWidget(editor);
    tabs.resize(620, 480);
    tabs.show();
    tabs.activateWindow();
    editor->setFocus();
    QApplication::processEvents();

    const auto signature = [&](const QString &parameter) {
        QApplication::processEvents();
        const auto *label = editor->findChild<QLabel *>("editorSignatureHelp");
        check(label && label->isVisible(), "signature help visible at call site");
        check(label && label->text().contains("<b>" + parameter + "</b>"), "active parameter highlighted");
        const auto caret = editor->cursorRect();
        check(label && !label->geometry().intersects(caret), "signature does not cover caret");
    };
    const auto opening = [&] { key(*editor, Qt::Key_ParenLeft, "(", Qt::ShiftModifier); };
    const auto closing = [&] { key(*editor, Qt::Key_ParenRight, ")"); };

    editor->setLanguage("python");
    editor->setPythonCommands(QJsonArray{QJsonObject{{"name", "motor.SetMotor"},
        {"signature", "motor.SetMotor(port, rpm)"}}});
    end(*editor, "motor.SetMotor");
    opening();
    signature("port");
    key(*editor, Qt::Key_1, "1");
    key(*editor, Qt::Key_Comma, ",");
    signature("rpm");
    closing();
    QApplication::processEvents();
    check(!editor->findChild<QLabel *>("editorSignatureHelp")->isVisible(), "closing parenthesis dismisses signature");
    check(editor->source().endsWith("motor.SetMotor(1,)"), "closing existing auto-pair does not duplicate it");

    end(*editor, "def play(port, speed=40):\n    pass\nplay");
    opening();
    signature("port");
    key(*editor, Qt::Key_Comma, ",");
    signature("speed=40");

    const QString pythonClass =
        "class Motor:\n    def __init__(self, port):\n        pass\n    def speed(self, rpm: int, step=1):\n        pass\n";
    end(*editor, pythonClass + "\nMotor");
    opening();
    signature("port");
    end(*editor, pythonClass + "\nm = Motor('A')\nm.speed");
    opening();
    signature("rpm: int");

    library->setLanguage("python");
    library->setSource(pythonClass);
    end(*editor, "from my_device import Motor as CustomMotor\nm = CustomMotor('B')\nm.speed");
    opening();
    signature("rpm: int");

    editor->setLanguage("cpp");
    editor->setCppCommands(QJsonArray{QJsonObject{{"name","digitalWrite"}, {"signature","void digitalWrite(uint8_t pin, uint8_t level)"}}});
    end(*editor, "digitalWrite");
    opening();
    signature("uint8_t pin");
    key(*editor, Qt::Key_Comma, ",");
    signature("uint8_t level");
    end(*editor, "struct Motor { Motor(int port); void speed(int rpm, bool ramp = true); };\nvoid f(){ Motor m(1); m.speed");
    opening();
    signature("int rpm");
    key(*editor, Qt::Key_Comma, ",");
    signature("bool ramp = true");

    editor->setLanguage("nxc");
    editor->setNXCCommands(QJsonArray{QJsonObject{{"name","OnFwd"}, {"signature","OnFwd(byte ports, int power)"}}});
    end(*editor, "task main() { OnFwd");
    opening();
    signature("byte ports");
    end(*editor, "int calc(int x, int y) { return x + y; }\ntask main() { calc");
    opening();
    signature("int x");
}

void liveDiagnosticChecks() {
    studio::CodeEditor editor;
    editor.setLanguage("python");
    editor.setPythonCommands(QJsonArray{QJsonObject{{"id", "motor.SetMotor"},
                                                  {"signature", "motor.SetMotor(port, speed)"}}});
    QEventLoop loop;
    quint64 checkedRevision = 0;
    QString checkedSource;
    QStringList checkedCommands;
    int requests = 0;
    QObject::connect(&editor, &studio::CodeEditor::pythonDiagnosticsRequested, &loop,
                     [&](quint64 revision, const QString &source, const QStringList &commands) {
        ++requests;
        checkedRevision = revision;
        checkedSource = source;
        checkedCommands = commands;
        loop.quit();
    });
    editor.setSource("import motor\nmotor.SetMot");
    editor.setSource("import motor\nmotor.SetMotr(1, 50)");
    QTimer::singleShot(2000, &loop, &QEventLoop::quit);
    loop.exec();
    check(requests == 1 && checkedSource == editor.source() && checkedCommands == QStringList{"motor.SetMotor"},
          "Live diagnostics coalesce edits and use the current API catalog");
    const QJsonArray errors{QJsonObject{{"line", 2}, {"start", 6}, {"end", 13}, {"message", "SetMotor"}}};
    const auto underlines = [&] {
        QStringList words;
        for (const auto &selection : editor.extraSelections())
            if (selection.format.underlineStyle() == QTextCharFormat::WaveUnderline)
                words.append(selection.cursor.selectedText());
        return words;
    };
    editor.setPythonDiagnostics(checkedRevision, errors);
    check(underlines() == QStringList{"SetMotr"} && !editor.isModified(),
          "Live diagnostics underline exactly the reported range without changing source");
    editor.setSource("import motor\nmotor.SetMotor(1, 50)");
    editor.setPythonDiagnostics(checkedRevision, errors);
    check(underlines().isEmpty(), "An asynchronous result for an older revision cannot restore a removed underline");
}

void commandColourChecks() {
    QSettings().setValue("commands/coloured", false);
    const auto previousTheme = qApp->property("studioLightTheme");
    studio::CodeEditor editor;
    check(!editor.colouredCommands(), "New editor reads the saved monochrome preference");
    editor.setPythonCommands(QJsonArray{
        QJsonObject{{"id", "motor.SetPower"}, {"signature", "motor.SetPower(port, power)"}, {"category", "Моторы"}},
        QJsonObject{{"id", "sensor.GetData"}, {"signature", "sensor.GetData(port)"}, {"category", "Датчики"}}
    });
    editor.setNXCCommands(QJsonArray{
        QJsonObject{{"id", "OnFwd"}, {"signature", "OnFwd(port, power)"}, {"category", "Моторы NXT"}},
        QJsonObject{{"id", "TextOut"}, {"signature", "TextOut(x, y, text)"}, {"category", "Экран"}}
    });
    for (const auto &language : QStringList{"cpp", "python", "nxc"}) {
        editor.setLanguage(language);
        const bool python = language == "python", nxc = language == "nxc";
        const auto first = python ? QString("motor.SetPower") : nxc ? QString("OnFwd") : QString("SetMotorSpeed");
        const auto second = python ? QString("sensor.GetData") : nxc ? QString("TextOut") : QString("ScreenText");
        const auto source = python ? QString("if True: motor.SetPower(1, 25); sensor.GetData(1); note = \"motor.SetPower\" # sensor.GetData")
                          : nxc ? QString("task main() { OnFwd(OUT_B, 25); TextOut(0, 0, \"OnFwd\"); } // TextOut")
                                : QString("int main() { SetMotorSpeed(B, 25); ScreenText(0, 0, \"SetMotorSpeed\"); } // ScreenText");
        for (bool light : {false, true}) {
            qApp->setProperty("studioLightTheme", light);
            editor.setLightTheme(light);
            editor.setColouredCommands(true);
            end(editor, source);
            const auto at = [&](int position) { return format(editor.document()->begin(), position).foreground(); };
            const int firstCommand = source.indexOf(first) + (python ? first.indexOf('.') + 1 : 0);
            const int secondCommand = source.indexOf(second) + (python ? second.indexOf('.') + 1 : 0);
            const auto firstColor = at(firstCommand);
            const auto secondColor = at(secondCommand);
            const auto keywordColor = at(0), numberColor = at(source.indexOf("25"));
            const auto stringColor = at(source.indexOf('"') + 1);
            const int comment = source.indexOf(python ? "#" : "//") + 3;
            const auto commentColor = at(comment);
            check(firstColor != secondColor, "Commands retain distinct category colours when enabled");
            const auto expectedComment = QColor(light ? "#336e43" : "#85c990");
            check(commentColor.color() == expectedComment, "Comments use the green ink for this theme");
            editor.setColouredCommands(false);
            highlight(editor);
            const auto ink = editor.palette().color(QPalette::Text);
            const auto effectiveInk = [&](int position) {
                const auto brush = at(position);
                return brush.style() == Qt::NoBrush ? ink : brush.color();
            };
            if (effectiveInk(firstCommand) != ink || effectiveInk(secondCommand) != ink)
                qWarning() << language << light << firstCommand << secondCommand << ink
                           << effectiveInk(firstCommand) << effectiveInk(secondCommand);
            check(effectiveInk(firstCommand) == ink && effectiveInk(secondCommand) == ink,
                  "The same toggle makes C++, Python and NXC API names normal text coloured");
            check(at(0) == keywordColor && at(source.indexOf("25")) == numberColor &&
                      at(source.indexOf('"') + 1) == stringColor && at(comment) == commentColor,
                  "Monochrome API mode preserves language keywords, numbers, strings and comments");
            auto *model = editor.findChild<QCompleter *>()->model();
            bool checkedCompletion = false;
            for (int row = 0; row < model->rowCount(); ++row) {
                const auto index = model->index(row, 0);
                if (index.data(Qt::UserRole).toString() != first) continue;
                check(index.data(Qt::ForegroundRole).value<QBrush>().color() == ink,
                      "Completion command labels obey the monochrome preference");
                const auto image = index.data(Qt::DecorationRole).value<QIcon>().pixmap(20, 20).toImage();
                bool inkOnly = !image.isNull(), painted = false;
                for (int y = 0; y < image.height(); ++y)
                    for (int x = 0; x < image.width(); ++x) {
                        const auto pixel = image.pixelColor(x, y);
                        if (pixel.alpha() < 200) continue;
                        painted = true;
                        inkOnly = inkOnly && qAbs(pixel.red() - ink.red()) <= 2 &&
                                  qAbs(pixel.green() - ink.green()) <= 2 && qAbs(pixel.blue() - ink.blue()) <= 2;
                    }
                check(painted && inkOnly, "Completion pictograms retain their shape with monochrome ink");
                checkedCompletion = true;
            }
            check(checkedCompletion, "The current controller command remains in completion after a colour toggle");
            editor.setColouredCommands(true);
            highlight(editor);
            check(at(firstCommand) == firstColor && at(secondCommand) == secondColor,
                  "Enabling command colours restores the original category palette");
            check(editor.source() == source && !editor.isModified(), "Colour changes preserve source and saved state");
        }
    }
    const auto originalPalette = QApplication::palette();
    auto customPalette = originalPalette;
    customPalette.setColor(QPalette::Base, QColor("#101720"));
    customPalette.setColor(QPalette::Text, QColor("#d7e5ee"));
    qApp->setProperty("studioLightTheme", false);
    QApplication::setPalette(customPalette);
    editor.setLightTheme(false);
    editor.setColouredCommands(false);
    for (const auto &language : QStringList{"cpp", "python", "nxc"}) {
        editor.setLanguage(language);
        const auto first = language == "cpp" ? QString("SetMotorSpeed") : language == "python" ? QString("motor.SetPower") : QString("OnFwd");
        auto *model = editor.findChild<QCompleter *>()->model();
        bool matches = false;
        for (int row = 0; row < model->rowCount(); ++row) {
            const auto index = model->index(row, 0);
            if (index.data(Qt::UserRole).toString() == first)
                matches = index.data(Qt::ForegroundRole).value<QBrush>().color() == editor.palette().color(QPalette::Text);
        }
        check(matches, "Switching controllers preserves actual palette ink in monochrome completion");
    }
    QApplication::setPalette(originalPalette);
    end(editor, "int value = 1;");
    editor.insertPlainText(" // changed");
    const auto modified = editor.source();
    const auto undoSteps = editor.document()->availableUndoSteps();
    editor.setColouredCommands(false);
    editor.setLightTheme(false);
    editor.setColouredCommands(true);
    check(editor.source() == modified && editor.isModified() && editor.document()->availableUndoSteps() == undoSteps,
          "Colour and theme changes preserve an unsaved edit and its undo history");
    editor.undo();
    check(editor.source() == "int value = 1;", "Undo still targets the actual source edit after recolouring");
    QSettings().setValue("commands/coloured", true);
    qApp->setProperty("studioLightTheme", previousTheme);
}
}
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QTemporaryDir settingsRoot;
    QCoreApplication::setOrganizationName("RoboMostTests");
    QCoreApplication::setApplicationName("PythonEditor");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsRoot.path());
    studio::CodeEditor editor;
    editor.resize(1100, 700);
    editor.show();
    check(editor.language() == "cpp" && completion(editor, "SetMotorSpeed"), "C++ is unchanged by default");
    const QJsonArray commands{
        QJsonObject{{"id", "motor.SetPower"}, {"title", "Мощность мотора"}, {"signature", "motor.SetPower(port, power)"}, {"description", "Задать мощность"}, {"category", "Моторы"}},
        QJsonObject{{"id", "sensor.GetData"}, {"title", "Показания датчика"}, {"signature", "sensor.GetData(port)"}, {"description", "Прочитать датчик"}, {"category", "Датчики"}},
        // Source command records can supply .name instead of .signature.
        QJsonObject{{"id", "motor.SetMotor"}, {"name", "motor.SetMotor"}, {"label", "Скорость мотора E7"},
                    {"args", QJsonArray{QJsonObject{{"value", 1}}, QJsonObject{{"value", 50}}}},
                    {"description", "Задать скорость мотора E7"}}
    };
    editor.setPythonCommands(commands);
    editor.setLanguage("Python");
    check(editor.language() == "python", "language accepts case-insensitive Python");
    check(completion(editor, "motor.SetPower") && completion(editor, "sensor.GetData") && completion(editor, "motor"), "qualified Python commands and modules complete");
    check(completion(editor, "motor.SetMotor") && !completion(editor, "rcu.SetMotorH"), "remaining controller catalog completes its firmware method without removed H cards");
    auto *model = editor.findChild<QCompleter *>()->model();
    for (int row = 0; row < model->rowCount(); ++row) {
        const auto index = model->index(row, 0);
        if (index.data(Qt::UserRole).toString() == "motor.SetMotor")
            check(index.data(Qt::ToolTipRole).toString().contains("motor.SetMotor(1, 50)"), "original catalog builds actual firmware signature without .signature field");
    }
    check(completion(editor, "def") && completion(editor, "True") && completion(editor, "range"), "Python keywords and builtins complete");
    check(!completion(editor, "SetMotorSpeed") && !completion(editor, "MotorPort") && !completion(editor, "false"), "EV3/C++ completions are absent");
    editor.setPortAliases({"DrivePort"});
    check(completion(editor, "DrivePort") && !completion(editor, "SetMotorSpeed"), "alias refresh preserves platform isolation");
    for (bool light : {false, true}) {
        editor.setLightTheme(light);
        end(editor, "import motor, sensor\nfrom pathlib import Path\nimport math as m\n"
                    "motor.SetPower(1, 25)\nsensor.GetData(1)\nm.sin(1)\n");
        const auto moduleColour = QColor(light ? "#4a5f7a" : "#9cafc9");
        const auto moduleAt = [&](int line, int position) {
            return format(editor.document()->findBlockByNumber(line), position).foreground().color();
        };
        check(moduleAt(0, 7) == moduleColour && moduleAt(0, 14) == moduleColour &&
              moduleAt(1, 5) == moduleColour && moduleAt(2, 15) == moduleColour,
              "Imported module names and their aliases use the common ink");
        check(moduleAt(3, 0) == moduleColour && moduleAt(4, 0) == moduleColour &&
              moduleAt(5, 0) == moduleColour && moduleAt(3, 6) != moduleAt(4, 7),
              "References use the module ink while command names preserve category colours");
        editor.setSource("if True: # comment\n    message = 'if # True'\n    note = \"\"\"first\nreturn motor.SetPower # inside\nlast\"\"\"\n# only comment\nconst MotorPort x = B;\n");
        highlight(editor);
        auto block = editor.document()->begin();
        check(format(block, 0).foreground() == format(block, 3).foreground(), "Python keyword and boolean share keyword color");
        check(format(block, 0).foreground() != format(block, 11).foreground(), "Python comments override keyword color");
        block = block.next();
        const auto stringColor = format(block, 14).foreground();
        check(stringColor == format(block, 19).foreground(), "hash inside a string remains string-colored");
        block = block.next();
        check((block.userState() & 7) == 3, "triple double quote opens persistent state");
        block = block.next();
        check(format(block, 0).foreground() == stringColor && format(block, 22).foreground() == stringColor, "multiline string overrides keywords, commands and hash");
        check((block.userState() & 7) == 3, "triple quote state crosses lines");
        block = block.next();
        check((block.userState() & 7) == 0 && format(block, 0).foreground() == stringColor, "closing triple quote exits string state");
        block = block.next().next();
        check(format(block, 0).foreground().style() == Qt::NoBrush && format(block, 6).foreground().style() == Qt::NoBrush, "C++-only words have no Python keyword/API highlighting");
        check(!editor.isModified(), "highlight/theme changes preserve saved state");
    }
    end(editor, "if True: # explanation"); key(editor, Qt::Key_Return, "\n");
    check(editor.source() == "if True: # explanation\n    ", "colon before comment indents Python suite");
    key(editor, Qt::Key_Backspace);
    check(editor.source() == "if True: # explanation\n", "backspace removes one indentation level");
    end(editor, "label = 'text:'"); key(editor, Qt::Key_Return, "\n");
    check(editor.source() == "label = 'text:'\n", "string colon does not open suite");
    end(editor, "# heading:"); key(editor, Qt::Key_Return, "\n");
    check(editor.source() == "# heading:\n", "comment colon does not open suite");
    end(editor, "items = ["); key(editor, Qt::Key_Return, "\n");
    check(editor.source() == "items = [\n    ", "open collection indents continuation");
    end(editor, "\"\"\"first\nlast:"); key(editor, Qt::Key_Return, "\n");
    check(editor.source() == "\"\"\"first\nlast:\n", "colon inside multiline string does not open suite");
    end(editor, "    motor.SetPower(1, 40)"); key(editor, Qt::Key_Slash, "/", Qt::ControlModifier);
    check(editor.source() == "    # motor.SetPower(1, 40)", "Python toggle comment uses hash");
    key(editor, Qt::Key_Slash, "/", Qt::ControlModifier);
    check(editor.source() == "    motor.SetPower(1, 40)", "Python comment toggle roundtrips");
    end(editor, ""); key(editor, Qt::Key_Apostrophe, "'");
    check(editor.source() == "''" && editor.textCursor().position() == 1, "Python single quote pairs");
    end(editor, "motor.SetP"); key(editor, Qt::Key_Space, " ", Qt::ControlModifier);
    auto *completer = editor.findChild<QCompleter *>();
    check(completer->completionPrefix() == "motor.SetP", "completion prefix retains Python module");
    check(completer->completionCount() == 1 && completer->currentCompletion() == "motor.SetPower", "qualified completion narrows to controller command");
    editor.setPythonCommands(QJsonArray{commands[1]});
    check(!completion(editor, "motor.SetPower") && completion(editor, "sensor.GetData"), "changing controller catalog removes unavailable commands");
    editor.setNXCCommands(QJsonArray{QJsonObject{{"id","OnFwd"},{"name","OnFwd"},{"title","Вращать вперёд"},{"signature","OnFwd(outputs, power)"}}});
    editor.setLanguage("nxc");
    check(editor.language()=="nxc"&&completion(editor,"OnFwd")&&completion(editor,"task")&&completion(editor,"OUT_C"),"NXC has controller commands, tasks and real port constants");
    check(!completion(editor,"SetMotorSpeed")&&!completion(editor,"sensor.GetData")&&!completion(editor,"def"),"NXC does not leak EV3 or Python commands");
    end(editor,"task main() {");key(editor,Qt::Key_Return,"\n");check(editor.source()=="task main() {\n    ","NXC uses brace indentation");
    end(editor,"    OnFwd(OUT_B, 40);");key(editor,Qt::Key_Slash,"/",Qt::ControlModifier);check(editor.source()=="    // OnFwd(OUT_B, 40);","NXC uses C-style line comments");
    editor.setLanguage("cpp");
    check(completion(editor, "SetMotorSpeed") && !completion(editor, "sensor.GetData"), "returning to C++ restores only C++ commands");
    end(editor, "int main() {"); key(editor, Qt::Key_Return, "\n");
    check(editor.source() == "int main() {\n    ", "C++ brace indentation remains unchanged");
    key(editor, Qt::Key_Slash, "/", Qt::ControlModifier);
    editor.setLanguage("unknown");
    check(editor.language() == "cpp", "unknown language keeps supported C++ mode");
    commandColourChecks();
    liveDiagnosticChecks();
    qInfo() << checks << "Python editor checks passed";
    return 0;
}
