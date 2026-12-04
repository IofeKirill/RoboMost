#include "editor/CodeEditor.h"
#include "editor/CommandCatalog.h"
#include "ui/CommandBrowser.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCompleter>
#include <QContextMenuEvent>
#include <QDockWidget>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QMainWindow>
#include <QMenu>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSet>
#include <QSettings>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>
#include <QTimer>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <cmath>
#include <iostream>

namespace {
int checks = 0, failures = 0;

void check(bool result, const char *description) {
    ++checks;
    if (!result) {
        ++failures;
        std::cerr << "FAIL: " << description << '\n';
    }
}

QColor colorAt(const QTextDocument *document, int position) {
    const auto block = document->findBlock(position);
    for (const auto &range : block.layout()->formats())
        if (position - block.position() >= range.start &&
            position - block.position() < range.start + range.length)
            return range.format.foreground().color();
    return {};
}

bool containsWord(const QCompleter *completer, const QString &word) {
    for (int row = 0; row < completer->model()->rowCount(); ++row)
        if (completer->model()->index(row, 0).data(Qt::UserRole).toString() == word)
            return true;
    return false;
}

double contrast(const QColor &a, const QColor &b) {
    auto luminance = [](const QColor &color) {
        auto linear = [](double component) {
            return component <= 0.04045 ? component / 12.92 : std::pow((component + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) +
               0.0722 * linear(color.blueF());
    };
    const double first = luminance(a), second = luminance(b);
    return (qMax(first, second) + 0.05) / (qMin(first, second) + 0.05);
}
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    QTemporaryDir settingsRoot;
    QCoreApplication::setOrganizationName("RoboMostTests");
    QCoreApplication::setApplicationName("CommandHelp");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsRoot.path());
    app.setProperty("studioLightTheme", false);
    using studio::CommandCatalog;
    {
        QTemporaryFile reference;
        const auto opened = reference.open();
        check(opened, "a reference fixture can be opened");
        if (opened) {
            reference.write("<div id=\"motor.SetMotor\" style=\"display: none;\"><h1>Set speed</h1>"
                            "<table><tr><td>Speed, percent</td></tr></table>"
                            "<pre><code>motor.SetMotor(2, 50)\nrcu.SetWaitForTime(5)</code></pre></div>"
                            "<div id=\"other\"><p>A different command</p></div>"
                            "<div id=\"rcu.WaitLeftButtonPressedE7\"><pre>while not rcu.GetLeftButton():"
                            "\n    rcu.SetWaitForTime(0.01)</pre></div>");
            reference.flush();
            const QJsonObject motor{{"id", "motor.SetMotor"}, {"signature", "motor.SetMotor(port, speed)"}};
            const auto imported = studio::CommandBrowser::withReference(QJsonArray{motor}, reference.fileName());
            const auto rendered = studio::CommandBrowser::helpHtml(imported.at(0).toObject());
            check(rendered.contains("Speed, percent") && rendered.contains("<table>") &&
                  !rendered.contains("A different command") && !rendered.contains("display: none"),
                "ZMROBO help renders the original command section and its table");
            const QJsonObject wait{{"id", "rcu.WaitLeftButtonPressed"}, {"referenceId", "rcu.WaitLeftButtonPressedE7"}};
            const auto importedWait = studio::CommandBrowser::withReference(QJsonArray{wait}, reference.fileName()).at(0).toObject();
            check(importedWait.value("id") == wait.value("id") &&
                  importedWait.value("referenceHtml").toString().contains("while not rcu.GetLeftButton()"),
                "E7 uses model-specific reference content under the original command ID");
        }
        const QJsonObject sensor{{"id", "SensorValue"}, {"signature", "SensorValue(port)"},
            {"args", QJsonArray{QJsonObject{{"name", "port"}, {"label", "Sensor port"}}}},
            {"returnType", "Number"}, {"example", "value = SensorValue(IN_1);"}};
        const auto help = studio::CommandBrowser::helpHtml(sensor);
        check(help.contains("Sensor port") && help.contains(QStringLiteral("Число.")),
            "NXT help shows the documented inputs and return type");
    }
    {
        using namespace studio::CommandBrowser;
        QMainWindow window;
        auto *editor = new studio::CodeEditor(&window);
        editor->setPlainText((QString(160, QLatin1Char('a')) + '\n').repeated(200));
        window.setCentralWidget(editor);
        auto *commands = createCommandDock(&window, "Commands");
        auto *catalogue = new QWidget(commands);
        catalogue->setMinimumWidth(250);
        commands->setWidget(catalogue);
        window.addDockWidget(Qt::RightDockWidgetArea, commands);
        auto *output = new QDockWidget("Output", &window);
        output->setWidget(new QWidget(output));
        window.addDockWidget(Qt::BottomDockWidgetArea, output);
        window.resize(1280, 720);
        window.show();
        QApplication::processEvents();
        window.resizeDocks({commands}, {300}, Qt::Horizontal);
        window.resizeDocks({output}, {140}, Qt::Vertical);
        QApplication::processEvents();
        editor->setFocus();
        auto cursor = editor->textCursor();
        cursor.setPosition(14);
        cursor.setPosition(5, QTextCursor::KeepAnchor);
        editor->setTextCursor(cursor);
        editor->verticalScrollBar()->setValue(12);
        editor->horizontalScrollBar()->setValue(18);
        const int editorWidth = editor->width();
        const int commandWidth = commands->width();
        const auto editorState = [&] {
            const auto selection = editor->textCursor();
            return selection.position() == 5 && selection.anchor() == 14 &&
                editor->verticalScrollBar()->value() == 12 && editor->horizontalScrollBar()->value() == 18;
        };

        showHelp(&window, "First card", QStringLiteral("<h1>First example</h1>"));
        QApplication::processEvents();
        auto *dock = window.findChild<QDockWidget *>("commandHelpDock");
        auto *browser = window.findChild<QTextBrowser *>("commandHelpBrowser");
        check(dock && browser && isHelpVisible(&window), "command help opens one dock");
        if (dock && browser) {
            check(dock->geometry().left() > commands->geometry().right() &&
                  dock->geometry().top() == commands->geometry().top() &&
                  dock->geometry().bottom() >= output->geometry().bottom(),
                  "help fills a column to the right of commands and extends to the bottom of the working area");
            check(editorState() && editor->hasFocus(), "opening help preserves editor focus, selection and scroll");
            const int openedWidth = dock->width();
            window.resizeDocks({commands, dock}, {commandWidth, 340}, Qt::Horizontal);
            QApplication::processEvents();
            check(dock->width() < openedWidth && dock->width() >= 320,
                  "the help column can be resized using the horizontal dock splitter");
            showHelp(&window, "Next card", QStringLiteral("<h1>Next example</h1>"));
            QApplication::processEvents();
            check(window.findChildren<QDockWidget *>("commandHelpDock").size() == 1 &&
                  dock->windowTitle() == "Next card" && browser->toPlainText() == "Next example" && editorState(),
                  "the next command updates the same help dock without moving the editor");
            const int adjustedWidth = dock->width();
            dock->close();
            QApplication::processEvents();
            check(!isHelpVisible(&window) && !dock->property("helpRequested").toBool() && editorState() &&
                  editor->width() >= editorWidth - 4,
                  "closing help returns the column to the editor without losing selection or scroll");
            showHelp(&window, "First card", QStringLiteral("<h1>First example</h1>"));
            QApplication::processEvents();
            check(qAbs(dock->width() - adjustedWidth) <= 4 && editorState(),
                  "reopening a card restores the adjusted help width and keeps the editor state");
        }
    }
    QSet<QString> ids, sensorSubtypes, sensorGroups;
    QJsonArray exported;
    const QRegularExpression consoleCall(QStringLiteral("\\bPrint\\s*\\("));
    const QRegularExpression watchCall(QStringLiteral("\\bWatch\\s*\\("));
    check(CommandCatalog::all().size() == 166, "the catalog retains legacy API cards and adds five named-task cards");
    const QSet<QString> hiddenCommands = {"SetMotorSync", "SetMotorSyncTime", "SetMotorSyncEncoder",
        "GetGyroAngleAndRate", "GetColorHSV", "SetColorCalibration", "ResetColorCalibration",
        "StartTask", "StopTask", "WaitTask", "TaskRunning", "TaskShouldStop", "Watch"};
    QSet<QString> visibleIds;
    for (const auto &command : CommandCatalog::visible()) {
        visibleIds.insert(command.id);
        check(CommandCatalog::isVisible(command.id), "visible cards share the centralized teaching policy");
    }
    for (const auto &id : hiddenCommands)
        check(!visibleIds.contains(id) && !CommandCatalog::isVisible(id) &&
                  CommandCatalog::find(id).isValid() &&
                  (id == "Watch" ? !CommandCatalog::completionWords().contains(id) : CommandCatalog::completionWords().contains(id)),
              "hidden legacy cards preserve source compatibility while simulator-only completion is removed");
    check(!CommandCatalog::isVisible("NotACommand"), "unknown commands are never visible");
    check(visibleIds.contains("task") && visibleIds.contains("startTask") &&
              visibleIds.contains("stopTask") && visibleIds.contains("waitTask") &&
              visibleIds.contains("taskRunning") && CommandCatalog::completionWords().contains("task") &&
              !CommandCatalog::completionWords().contains("Monitor"),
          "named task syntax is taught without leaking the example task name into completion");
    check(CommandCatalog::find("std::pow").signature == "std::pow(base, exponent)" &&
              CommandCatalog::find("std::atan2").signature == "std::atan2(y, x)",
          "two-argument math cards expose both operands");
    check(CommandCatalog::find("std::sin").title.contains("радианы") &&
              CommandCatalog::find("SinDegrees").title.contains("градусах"),
          "native trigonometry makes angle units explicit");
    check(CommandCatalog::find("PlaySoundFile").snippet.contains("sound.wav") &&
              CommandCatalog::find("PlaySoundFile").notes.contains("8000") &&
              CommandCatalog::find("StopSound").description.contains("очередь") &&
              CommandCatalog::find("WriteTextFile").parameters.contains("перезаписать"),
          "sound and file help describe the supported resource format and actual queue/write modes");
    check(!CommandCatalog::find("Print").isValid() && !CommandCatalog::completionWords().contains("Print"),
          "legacy console output is absent from student help and completion");
    for (const auto &command : CommandCatalog::all()) {
        check(!ids.contains(command.id), "command identifiers are unique");
        ids.insert(command.id);
        check(!command.description.isEmpty() && !command.parameters.isEmpty() && !command.returns.isEmpty(),
              "every command has complete descriptive help");
        check(!command.example.isEmpty() && !command.snippet.isEmpty(),
              "every command has example and insertion text");
        check(!consoleCall.match(command.example + command.snippet + command.signature).hasMatch(),
              "student examples and insertions never rely on console output");
        check(command.id == "Watch" || !watchCall.match(command.example).hasMatch(),
              "physical examples display their values on the LCD instead of model debug channels");
        check(CommandCatalog::find(command.id).id == command.id && !CommandCatalog::icon(command).isNull(),
              "every command can be found and has an icon");
        const QString original = command.example;
        const auto help = CommandCatalog::helpHtml(command);
        check(help.contains("<span style=\"color:"),
              "every help example contains actual syntax-colored spans");
        check(command.example == original && !command.example.contains("<span"),
              "copyable source stays plain C++");
        QTextDocument document;
        document.setHtml(help);
        check(document.toPlainText().contains(command.title) && document.toPlainText().contains("Пример"),
              "help HTML is accepted by Qt rich text");
        if (!command.subtype.isEmpty()) {
            check(command.category == "Датчики", "all sensor subtypes belong to one palette group");
            check(!command.sensorGroup.isEmpty(), "every sensor command has a nested display group");
            check(CommandCatalog::categoryColor(command.sensorGroup) == command.color,
                  "sensor subfolder accents match the device's command colors");
            sensorSubtypes.insert(command.subtype);
            sensorGroups.insert(command.sensorGroup);
        } else {
            check(command.sensorGroup.isEmpty(), "non-sensor commands do not enter sensor subfolders");
        }
        const auto lightHelp = CommandCatalog::helpHtml(command, true);
        QTextDocument lightDocument;
        lightDocument.setHtml(lightHelp);
        check(lightHelp != help && lightDocument.toPlainText() == document.toPlainText(),
              "both help themes show exactly the same copyable content");
        check(contrast(CommandCatalog::displayColor(command.color, true), QColor("#d8ddd4")) >= 4.5,
              "command accents retain readable contrast on a light help background");
        exported.append(QJsonObject{{"id", command.id},
                                    {"signature", command.signature},
                                    {"snippet", command.snippet},
                                    {"example", command.example}});
    }
    check(sensorSubtypes.contains("Датчик цвета") && sensorSubtypes.contains("Ультразвук") &&
              sensorSubtypes.contains("Гироскоп") && sensorSubtypes.contains("Касание") &&
              sensorSubtypes.contains("Инфракрасный датчик"),
          "all standard EV3 sensors share the group");
    check(sensorGroups == QSet<QString>({"Цвет", "Ультразвук", "Гироскоп", "Касание", "ИК", "Общие"}),
          "sensor subfolders use stable user-facing names");
    check(CommandCatalog::find("GetSensorValues").sensorGroup == "Общие" &&
              CommandCatalog::find("GetColorHue").sensorGroup == "Цвет" &&
              CommandCatalog::find("GetIRBeacon").sensorGroup == "ИК",
          "generic and typed commands appear in the intended sensor subfolders");
    check(CommandCatalog::find("GetColorHue").color != CommandCatalog::find("GetGyroAngle").color,
          "sensor subtype colors survive grouping");
    check(!CommandCatalog::find("NotACommand").isValid(), "unknown command safely yields an empty record");
    check(CommandCatalog::find("Watch").category == "Отладка 2D" &&
              CommandCatalog::find("Watch").notes.contains("не готовая телеметрия") &&
              !CommandCatalog::completionWords().contains("Watch") && !CommandCatalog::isVisible("Watch"),
          "legacy model graph API remains readable but leaves the teaching palette and completion");

    for (bool light : {false, true}) {
        const QString code = "if (true) SetMotorSpeed(B, 25); sensor.Read(1); auto text = \"SetMotorSpeed\";";
        QSettings().setValue("commands/coloured", true);
        const auto enabled = CommandCatalog::highlightedCode(code, light);
        QSettings().setValue("commands/coloured", false);
        const auto disabled = CommandCatalog::highlightedCode(code, light);
        check(enabled.contains(">SetMotorSpeed</span>") && !disabled.contains(">SetMotorSpeed</span>") &&
                  enabled.contains(">Read</span>") && !disabled.contains(">Read</span>"),
              "per-command help examples follow the same monochrome API preference");
        for (const auto &token : QStringList{"if", "true", "25"}) {
            const QRegularExpression span(QStringLiteral("<span[^>]*>%1</span>").arg(token));
            const auto original = span.match(enabled).captured();
            check(!original.isEmpty() && disabled.contains(original),
                  "help API recolouring preserves ordinary keyword and number spans");
        }
        QTextDocument enabledDocument, disabledDocument;
        enabledDocument.setHtml(enabled); disabledDocument.setHtml(disabled);
        check(enabledDocument.toPlainText() == code && disabledDocument.toPlainText() == code,
              "help recolouring does not modify the copyable command example");
    }
    QSettings().setValue("commands/coloured", true);

    const QString sample = "#include <string>\nint main() {\n    // <fake> SetMotorSpeed 42\n    "
                           "SetMotorSpeed(B, 25);\n    ScreenTextLine(0, \"<script>&\\\"\");\n    "
                           "auto raw = R\"tag(<raw>&)tag\";\n}\n";
    const QString colored = CommandCatalog::highlightedCode(sample);
    check(!colored.contains("<script>") && !colored.contains("<fake>") && !colored.contains("<raw>"),
          "strings and comments cannot inject HTML");
    check(colored.contains("&lt;script&gt;&amp;") && colored.contains("&lt;raw&gt;&amp;"),
          "HTML-sensitive code is escaped before display");
    QTextDocument restored;
    restored.setHtml("<pre>" + colored + "</pre>");
    check(restored.toPlainText().trimmed() == sample.trimmed(), "highlighted HTML preserves the source text");
    check(colored.contains("#c792ea") && colored.contains("#80d4c6") && colored.contains("#c3e88d") &&
              colored.contains("#67778e") && colored.contains("#f78c6c"),
          "keywords, types, strings, comments and numbers receive different colors");
    const QString lightCode = CommandCatalog::highlightedCode(sample, true);
    restored.setHtml("<pre>" + lightCode + "</pre>");
    check(restored.toPlainText().trimmed() == sample.trimmed(),
          "light syntax highlighting also escapes HTML and preserves plain source");
    const QRegularExpression syntaxColor("color:(#[0-9a-f]{6})");
    auto spans = syntaxColor.globalMatch(lightCode);
    while (spans.hasNext())
        check(contrast(QColor(spans.next().captured(1)), QColor("#e5e8df")) >= 4.5,
              "every light syntax token has readable contrast against the code background");

    studio::CodeEditor editor;
    editor.setSource("int main() { SetMotorSpeed(LEFT_MOTOR, 25); // LEFT_MOTOR\n}\n");
    editor.setPortAliases({"LEFT_MOTOR", "COLOR_LEFT", "LEFT_MOTOR", "bad name", "9port"});
    check(editor.portAliases() == QStringList({"COLOR_LEFT", "LEFT_MOTOR"}),
          "port alias completion normalizes duplicates and invalid identifiers");
    check(!editor.isModified(), "applying port aliases does not edit or dirty the source");
    const auto *completer = editor.findChild<QCompleter *>();
    check(completer && containsWord(completer, "LEFT_MOTOR") && containsWord(completer, "COLOR_LEFT"),
          "port aliases appear in the completion model");
    check(completer && !containsWord(completer, "bad name"), "invalid aliases do not appear in completion");
    QApplication::processEvents();
    const auto aliasSource = editor.toPlainText();
    const auto aliasColor = colorAt(editor.document(), aliasSource.indexOf("LEFT_MOTOR"));
    const auto commentColor = colorAt(editor.document(), aliasSource.indexOf("//"));
    check(aliasColor == QColor("#f0ce80"), "port aliases receive constant coloring");
    check(commentColor.isValid() && commentColor != aliasColor &&
            colorAt(editor.document(), aliasSource.lastIndexOf("LEFT_MOTOR")) == commentColor,
          "aliases inside comments stay comment-colored");
    editor.setPortAliases({"RIGHT_MOTOR"});
    check(containsWord(completer, "RIGHT_MOTOR") && !containsWord(completer, "LEFT_MOTOR"),
          "renamed port aliases replace stale completion entries");

    editor.setSource("std::sq");
    auto cursor = editor.textCursor();
    cursor.movePosition(QTextCursor::End);
    editor.setTextCursor(cursor);
    auto *mutableCompleter = editor.findChild<QCompleter *>();
    QKeyEvent completion(QEvent::KeyPress, Qt::Key_Space, Qt::ControlModifier);
    QApplication::sendEvent(&editor, &completion);
    check(mutableCompleter->completionPrefix() == "std::sq",
          "standard namespace is retained in completion prefix");
    check(containsWord(mutableCompleter, "std::sqrt"), "standard math completion keeps its namespace");
    QMetaObject::invokeMethod(mutableCompleter, "activated", Q_ARG(QString, QString("std::sqrt")));
    check(editor.toPlainText() == "std::sqrt", "qualified completion does not duplicate std namespace");
    mutableCompleter->popup()->hide();

    editor.setSource("int main() { SetMotorSpeed(RIGHT_MOTOR, 25); // readable comment\n}\n");
    editor.setDiagnostic(1, "Test diagnostic");
    editor.goToLine(2);
    const int savedCursor = editor.textCursor().position();
    const QString savedSource = editor.source();
    editor.setLightTheme(true);
    QApplication::processEvents();
    check(editor.isLightTheme() && editor.palette().color(QPalette::Base).lightness() > 128 &&
              editor.palette().color(QPalette::AlternateBase).lightness() > 128,
          "an existing editor switches to a light base palette");
    check(colorAt(editor.document(), 0) == QColor("#007d72") &&
              colorAt(editor.document(), editor.source().indexOf("RIGHT_MOTOR")) == QColor("#875e0e"),
          "existing syntax and port aliases are recolored for light mode");
    check(editor.source() == savedSource && editor.textCursor().position() == savedCursor &&
              !editor.isModified(),
          "switching theme preserves source, cursor and clean state");
    check(mutableCompleter->popup()->palette().color(QPalette::Base).lightness() > 128,
          "completion popup follows the light editor palette");
    editor.resize(640, 360);
    editor.show();
    QApplication::processEvents();
    int readableGutterPixels = 0;
    if (auto *gutter = editor.findChild<QWidget *>("editorGutter")) {
        const auto image = gutter->grab().toImage();
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const auto color = image.pixelColor(x, y);
                readableGutterPixels += color.red() < 150 && color.green() < 150 && color.blue() < 150;
            }
    }
    check(readableGutterPixels > 5, "line numbers remain visibly dark after switching from dark to light");
    bool lightMenu = false;
    QTimer::singleShot(10, [&] {
        for (auto *widget : QApplication::topLevelWidgets())
            if (auto *menu = qobject_cast<QMenu *>(widget); menu && menu->isVisible()) {
                lightMenu = menu->palette().color(QPalette::Base).lightness() > 128;
                menu->close();
            }
    });
    QContextMenuEvent menuEvent(QContextMenuEvent::Mouse, QPoint(10, 10), editor.mapToGlobal(QPoint(10, 10)));
    QApplication::sendEvent(editor.viewport(), &menuEvent);
    check(lightMenu, "the native editor context menu uses the active theme");

    app.setProperty("studioLightTheme", true);
    studio::CodeEditor secondEditor;
    check(editor.isLightTheme() && secondEditor.isLightTheme() &&
              CommandCatalog::helpHtml(CommandCatalog::find("SetMotorSpeed")) ==
                  CommandCatalog::helpHtml(CommandCatalog::find("SetMotorSpeed"), true),
          "application theme preference updates open editors, new editors and default help");
    const auto originalPalette = app.palette();
    auto customPalette = originalPalette;
    customPalette.setColor(QPalette::Base, QColor("#fffaf0"));
    customPalette.setColor(QPalette::Text, QColor("#2a302c"));
    app.setPalette(customPalette);
    QApplication::processEvents();
    check(editor.palette().color(QPalette::Base) == QColor("#fffaf0") &&
              secondEditor.palette().color(QPalette::Text) == QColor("#2a302c"),
          "palette changes propagate to editors without discarding the application's colors");
    app.setProperty("studioLightTheme", false);
    check(!editor.isLightTheme() && !secondEditor.isLightTheme() &&
              colorAt(editor.document(), 0) == QColor("#80d4c6"),
          "changing the application preference restores dark syntax in all open editors");
    app.setPalette(originalPalette);

    if (argc == 3 && QString::fromLocal8Bit(argv[1]) == "--export") {
        QFile file(QString::fromLocal8Bit(argv[2]));
        check(file.open(QIODevice::WriteOnly) && file.write(QJsonDocument(exported).toJson()) > 0,
              "catalog examples export for real C++ compilation");
    }
    std::cout << checks - failures << " / " << checks << " command/help/editor checks passed\n";
    return failures == 0 ? 0 : 1;
}
