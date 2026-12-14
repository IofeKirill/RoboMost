#include "CommandBrowser.h"
#include "../app/Localization.h"
#include "../editor/CommandCatalog.h"

#include <QApplication>
#include <QAction>
#include <QDockWidget>
#include <QCloseEvent>
#include <QFile>
#include <QHash>
#include <QImage>
#include <QMainWindow>
#include <QPalette>
#include <QPlainTextEdit>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QScrollBar>
#include <QSet>
#include <QTextBrowser>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QTextDocumentFragment>
#include <QTextOption>
#include <QTimer>
#include <QTreeWidget>
#include <utility>

namespace studio::CommandBrowser {
namespace {


class CommandDock final : public QDockWidget {
  public:
    CommandDock(const QString &title, QMainWindow *window) : QDockWidget(title, window) {
        setObjectName(QStringLiteral("commandsDock"));
        setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetFloatable);
        toggleViewAction()->setVisible(false);
        toggleViewAction()->setEnabled(false);
    }
  protected:
    void closeEvent(QCloseEvent *event) override { event->ignore(); }
};

class HelpDock final : public QDockWidget {
  public:
    explicit HelpDock(QMainWindow *window) : QDockWidget(window) {
        setObjectName(QStringLiteral("commandHelpDock"));
        setAllowedAreas(Qt::RightDockWidgetArea);
        setFeatures(QDockWidget::DockWidgetClosable);
    }
    QPointer<QDockWidget> commands;
    int preferredWidth = 420;
    std::function<QString()> renderHtml;
    void restoreEditorSpaceAfterHide() {
        if (isHidden()) return;
        preferredWidth = width();
        const auto commandDock = commands;
        const int commandWidth = commandDock && !commandDock->isHidden() ? commandDock->width() : 0;
        QTimer::singleShot(0, this, [this, commandDock, commandWidth] {
            if (!isHidden()) return;
            auto *window = qobject_cast<QMainWindow *>(parentWidget());
            if (!window) return;
            window->setCorner(Qt::BottomRightCorner, Qt::BottomDockWidgetArea);
            // Qt would otherwise give the closed column to the adjoining command dock.
            if (commandWidth > 0 && commandDock && !commandDock->isHidden())
                window->resizeDocks({commandDock}, {commandWidth}, Qt::Horizontal);
        });
    }
    void refreshHtml(bool resetPosition = false) {
        auto *browser = findChild<QTextBrowser *>(QStringLiteral("commandHelpBrowser"));
        if (!browser || !renderHtml) return;
        const int vertical = browser->verticalScrollBar()->value();
        const int horizontal = browser->horizontalScrollBar()->value();
        const auto previousCursor = browser->textCursor();
        browser->setHtml(Localization::html(renderHtml()));
        // QTextDocument marks <pre> paragraphs as non-wrapping. Keep their
        // whitespace while allowing examples and long signatures to fit a dock.
        for (auto block = browser->document()->begin(); block.isValid(); block = block.next()) {
            if (!block.blockFormat().nonBreakableLines()) continue;
            auto format = block.blockFormat();
            format.setNonBreakableLines(false);
            QTextCursor cursor(block);
            cursor.setBlockFormat(format);
        }
        if (resetPosition) browser->moveCursor(QTextCursor::Start);
        else {
            auto cursor = browser->textCursor();
            const int end = browser->document()->characterCount() - 1;
            cursor.setPosition(qMin(previousCursor.anchor(), end));
            cursor.setPosition(qMin(previousCursor.position(), end), QTextCursor::KeepAnchor);
            browser->setTextCursor(cursor);
            browser->verticalScrollBar()->setValue(vertical);
            browser->horizontalScrollBar()->setValue(horizontal);
        }
    }
  protected:
    void closeEvent(QCloseEvent *event) override {
        setProperty("helpRequested", false);
        restoreEditorSpaceAfterHide();
        QDockWidget::closeEvent(event);
    }
};

HelpDock *helpDock(const QMainWindow *window) {
    return window ? dynamic_cast<HelpDock *>(window->findChild<QDockWidget *>(QStringLiteral("commandHelpDock"))) : nullptr;
}

void placeHelpDock(QMainWindow *window, HelpDock *dock) {
    if (window->corner(Qt::BottomRightCorner) != Qt::RightDockWidgetArea)
        window->setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);
    QDockWidget *commands = nullptr;
    for (auto *candidate : window->findChildren<QDockWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
        if (dynamic_cast<CommandDock *>(candidate) && !candidate->isHidden() && !candidate->isFloating() &&
            window->dockWidgetArea(candidate) == Qt::RightDockWidgetArea) {
            commands = candidate;
            break;
        }
    }
    const bool needsPlacement = dock->commands != commands || window->dockWidgetArea(dock) != Qt::RightDockWidgetArea;
    if (!needsPlacement && !dock->isHidden()) return;

    const int helpWidth = dock->isVisible() ? dock->width() : dock->preferredWidth;
    const int commandWidth = commands ? commands->width() : 0;
    if (needsPlacement) {
        if (commands) window->splitDockWidget(commands, dock, Qt::Horizontal);
        else window->addDockWidget(Qt::RightDockWidgetArea, dock);
        dock->commands = commands;
    }
    dock->show();
    if (commands) window->resizeDocks({commands, dock}, {commandWidth, helpWidth}, Qt::Horizontal);
    else window->resizeDocks({dock}, {helpWidth}, Qt::Horizontal);
}

QString semanticCategory(const QString &path) {
    const auto name = path.toLower();
    if (name.contains("математ") || name.contains("math") || name == "операторы" || name == "operators") return QStringLiteral("Математика");
    if (name.contains("серво") || name.contains("мотор") || name.contains("колёс") || name.contains("колес") || name == "motors" || name == "drive") return QStringLiteral("Моторы");
    if (name.contains("гироскоп") || name.contains("gyro")) return QStringLiteral("Гироскоп");
    if (name.contains("ультразв") || name.contains("расстоян") || name.contains("distance")) return QStringLiteral("Ультразвук");
    if (name.contains("касани") || name.contains("force")) return QStringLiteral("Касание");
    if (name.contains("инфракрас") || name.contains("ик-")) return QStringLiteral("ИК");
    if (name.contains("датчик") || name.contains("sensor")) return QStringLiteral("Датчики");
    if (name.contains("экран") || name == "display") return QStringLiteral("Экран");
    if (name.contains("звук") || name == "sound") return QStringLiteral("Звук");
    if (name.contains("bluetooth") || name.contains("радио") || name.contains("wifi") || name.contains("iot")) return QStringLiteral("Bluetooth");
    if (name.contains("цикл") || name.contains("услов")) return QStringLiteral("Управление");
    if (name.contains("функц") || name.contains("мои блок")) return QStringLiteral("Функции");
    if (name.contains("задач")) return QStringLiteral("Параллельные задачи");
    if (name.contains("переменн")) return QStringLiteral("Переменные");
    if (name.contains("врем") || name == "time") return QStringLiteral("Время");
    if (name.contains("контроллер") || name == "hub" || name == "rcu") return QStringLiteral("Контроллер");
    if (name.contains("питани")) return QStringLiteral("Питание");
    if (name.contains("файл")) return QStringLiteral("Файлы");
    return path.section('/', 0, 0).trimmed();
}

QString label(const QString &name) {
    const auto lower = name.toLower();
    if (lower == "math" || lower == "mathematics" || lower == "operators" ||
        lower == "математика c++" || lower == "математика" || lower == "операторы")
        return QStringLiteral("Математика");
    if (name == "motors") return QStringLiteral("Моторы");
    if (name == "drive") return QStringLiteral("Колёсная база");
    if (name == "sensors") return QStringLiteral("Датчики");
    if (name == "hub") return QStringLiteral("Контроллер");
    if (name == "display") return QStringLiteral("Экран");
    if (name == "sound") return QStringLiteral("Звук");
    if (name == "time") return QStringLiteral("Время");
    return name;
}

QIcon neutralIcon(const QIcon &icon) {
    auto image = icon.pixmap(20, 20).toImage().convertToFormat(QImage::Format_ARGB32);
    const auto ink = QApplication::palette().color(QPalette::Text);
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            auto pixel = image.pixelColor(x, y);
            pixel.setRed(ink.red()); pixel.setGreen(ink.green()); pixel.setBlue(ink.blue());
            image.setPixelColor(x, y, pixel);
        }
    return QIcon(QPixmap::fromImage(image));
}
} // namespace

bool coloured() { return QSettings().value("commands/coloured", true).toBool(); }

QDockWidget *createCommandDock(QMainWindow *window, const QString &title) {
    return new CommandDock(title, window);
}

QPushButton *createScopeButton(QWidget *parent) {
    auto *button = new QPushButton(parent);
    button->setCheckable(true);
    const auto updateText = [button](bool showAll) {
        button->setText(showAll ? QObject::tr("Только основные команды") : QObject::tr("Показать все команды"));
    };
    QObject::connect(button, &QPushButton::toggled, button, updateText);
    button->setChecked(true);
    return button;
}

bool isBasicTextCommand(const QString &platform, const QString &id) {
    static const QHash<QString, QSet<QString>> basics{
        {"EV3", {"SetMotorSpeed", "SetMotorPower", "SetMotorDegrees", "StopMotor", "StopAllMotors", "GetMotorEncoder",
                 "ResetMotorEncoder", "GetColorReflected", "GetColor", "GetUltrasonicDistance", "GetTouch", "GetGyroAngle",
                 "ResetGyro", "Wait", "ButtonPressed", "SetLED", "ScreenTextLine", "ClearScreen", "PlayTone", "StopSound"}},
        {"NXT", {"OnFwd", "OnRev", "Off", "RotateMotor", "MotorTachoCount", "ResetTachoCount", "SetSensorTouch",
                 "SetSensorLight", "SetSensorLowspeed", "SetSensorColorFull", "Sensor", "SensorUS", "Wait",
                 "ButtonPressed", "ClearScreen", "TextOut", "NumOut", "PlayTone"}},
        {"SPIKE", {"motor.run", "motor.stop", "motor.run_for_degrees", "motor.relative_position",
                   "motor_pair.pair", "motor_pair.move_tank", "motor_pair.stop", "color_sensor.reflection",
                   "color_sensor.color", "distance_sensor.distance", "force_sensor.pressed", "button.pressed",
                   "motion_sensor.tilt_angles", "light_matrix.write", "sound.beep", "runloop.sleep_ms"}},
        {"ZMROBO", {"rcu.SetWaitForTime", "motor.SetMotor", "motor.SetMotorConstSpeed", "motor.SetMotorStop",
                    "motor.SetMotorAngle", "motor.GetMotorCode", "motor.SetMotorCode", "move.SetMoveInitialize",
                    "move.SetMoveSpeed", "move.SetMoveStop", "sensor.GetLightSensor", "sensor.GetColorSensor",
                    "sensor.GetTouch", "sensor.GetUltrasound", "rcu.GetLeftButton", "rcu.GetRightButton",
                    "rcu.GetData", "rcu.SetData", "rcu.SetLCDClear", "rcu.SetDisplayString", "rcu.SetInBeep",
                    "aicam.SetAICamCmd", "aicam.GetAICam", "control.if", "control.ifelse", "control.while", "control.for"}},
        {"Arduino", {"setup", "loop", "pinMode", "digitalRead", "digitalWrite", "HIGH", "LOW",
                     "analogRead", "analogWrite", "delay", "Serial.begin", "Serial.println"}}
    };
    const auto entry = basics.constFind(platform);
    return entry != basics.cend() && entry->contains(id);
}

QString categoryPath(const QJsonObject &command, const QString &controller) {
    if (command["id"].toString() == "control.sgn") return QStringLiteral("Циклы, условия и функции");
    auto path = command["categories"].toObject()[controller].toString(command["category"].toString());
    // Catalogues separate hierarchy levels with a spaced slash; a slash inside a
    // sensor name (for example «света/цвета») remains part of that name.
    auto parts = path.split(QRegularExpression(QStringLiteral("\\s+/\\s+")), Qt::SkipEmptyParts);
    for (auto &part : parts) part = label(part.trimmed());
    for (int i = parts.size() - 1; i > 0; --i)
        if (parts[i] == QStringLiteral("Математика") && parts[i - 1] == parts[i]) parts.removeAt(i);
    return parts.isEmpty() ? QStringLiteral("Прочее") : parts.join(QStringLiteral(" / "));
}

QString title(const QJsonObject &command) {
    const auto id = command["id"].toString();
    if (command.value("controlTemplate").toBool() && command.value("snippet").toString().contains('{') &&
        command.value("snippet").toString().contains(") {")) {
        if (id == "control.if") return "if (…) { … }";
        if (id == "control.ifelse") return "if (…) { … } else { … }";
        if (id == "control.while") return "while (…) { … }";
        if (id == "control.for") return "for (int i = 0; i < …; i++) { … }";
    }
    if (id == "control.if") return QStringLiteral("if …:");
    if (id == "control.ifelse") return QStringLiteral("if …: / else:");
    if (id == "control.ifelifelse") return QStringLiteral("if …: / elif …: / else:");
    if (id == "control.while") return QStringLiteral("while …:");
    if (id == "control.whiletrue") return QStringLiteral("while True:");
    if (id == "control.for") return QStringLiteral("for … in range(…):");
    if (id == "control.sgn") return QStringLiteral("sgn(value)");
    auto result = command["signature"].toString();
    if (result.trimmed().isEmpty()) result = command["title"].toString(id);
    result.replace(QStringLiteral("\\n"), QStringLiteral("\n"));
    return result.section('\n', 0, 0).trimmed();
}

void applyAppearance(QTreeWidgetItem *item, const QString &path, const QColor &color) {
    if (!item) return;
    const auto semantic = semanticCategory(path);
    const auto base = color.isValid() ? color : CommandCatalog::categoryColor(semantic);
    item->setData(0, Qt::UserRole + 1, base.name());
    const bool useColors = coloured();
    item->setForeground(0, useColors ? CommandCatalog::displayColor(base, CommandCatalog::isLightTheme()) : QApplication::palette().color(QPalette::Text));
    const auto icon = CommandCatalog::categoryIcon(semantic);
    item->setIcon(0, useColors ? icon : neutralIcon(icon));
}

QTreeWidgetItem *category(QTreeWidget *tree, const QString &path, bool inheritSectionColour) {
    QTreeWidgetItem *parent = nullptr;
    QString partial;
    const auto parts = path.split(QStringLiteral(" / "), Qt::SkipEmptyParts);
    for (const auto &part : parts) {
        if (!partial.isEmpty()) partial += QStringLiteral(" / ");
        partial += part;
        QTreeWidgetItem *found = nullptr;
        const int count = parent ? parent->childCount() : tree->topLevelItemCount();
        for (int i = 0; i < count; ++i) {
            auto *candidate = parent ? parent->child(i) : tree->topLevelItem(i);
            if (candidate->data(0, CategoryPathRole).toString() == partial) { found = candidate; break; }
        }
        if (!found) {
            const auto caption = Localization::displayText(part);
            found = parent ? new QTreeWidgetItem(parent, {caption}) : new QTreeWidgetItem(tree, {caption});
            found->setData(0, CategoryPathRole, partial);
            applyAppearance(found, inheritSectionColour ? parts.first() : partial);
        }
        parent = found;
    }
    return parent;
}

QString example(const QJsonObject &command) {
    auto result = command["example"].toString();
    if (result.trimmed().isEmpty()) result = command["snippet"].toString();
    result.replace(QRegularExpression(QStringLiteral("\\$\\{[0-9]+:([^}]+)\\}")), QStringLiteral("\\1"));
    result.replace(QStringLiteral("\\n"), QStringLiteral("\n"));
    result.replace(QStringLiteral("\\t"), QStringLiteral("\t"));
    return result;
}

QString indentSnippet(const QTextCursor &cursor, const QString &snippet) {
    auto lines = snippet.split(QLatin1Char('\n'));
    if (lines.size() < 2)
        return snippet;

    const auto textBeforeCursor = cursor.block().text().left(cursor.positionInBlock());
    int indentationLength = 0;
    while (indentationLength < textBeforeCursor.size() &&
           (textBeforeCursor[indentationLength] == QLatin1Char(' ') ||
            textBeforeCursor[indentationLength] == QLatin1Char('\t')))
        ++indentationLength;
    const auto indentation = textBeforeCursor.left(indentationLength);
    // Keep an existing tab-based suite consistent with neighboring statements.
    const bool usesTabs = indentation.startsWith(QLatin1Char('\t')) &&
                          !indentation.contains(QLatin1Char(' '));
    for (int lineNumber = 1; lineNumber < lines.size(); ++lineNumber) {
        auto &line = lines[lineNumber];
        if (line.trimmed().isEmpty())
            continue;
        int tabCount = 0;
        while (tabCount < line.size() && line[tabCount] == QLatin1Char('\t'))
            ++tabCount;
        if (usesTabs) {
            int spaceCount = 0;
            while (tabCount + spaceCount < line.size() && line[tabCount + spaceCount] == QLatin1Char(' '))
                ++spaceCount;
            line.replace(tabCount, spaceCount / 4 * 4, QString(spaceCount / 4, QLatin1Char('\t')));
        } else {
            line.replace(0, tabCount, QString(tabCount * 4, QLatin1Char(' ')));
        }
        line.prepend(indentation);
    }
    return lines.join(QLatin1Char('\n'));
}

QJsonArray controlTemplates(const QString &language) {
    const bool python = language == "python";
    struct Template {
        const char *id;
        const char *title;
        const char *python;
        const char *native;
    };
    const Template templates[] = {
        {"control.if", "Если", "if ${1:True}:\n\tpass", "if (${1:1}) {\n\t// ...\n}"},
        {"control.ifelse", "Если — иначе", "if ${1:True}:\n\tpass\nelse:\n\tpass",
            "if (${1:1}) {\n\t// ...\n} else {\n\t// ...\n}"},
        {"control.while", "Цикл с условием", "while ${1:False}:\n\tpass", "while (${1:0}) {\n\t// ...\n}"},
        {"control.for", "Цикл со счётчиком", "for i in range(${1:10}):\n\tpass",
            "for (int i = 0; i < ${1:10}; i++) {\n\t// ...\n}"}
    };
    QJsonArray result;
    for (const auto &row : templates)
        result.append(QJsonObject{{"id", row.id}, {"name", row.title}, {"title", row.title},
            {"category", "Циклы и условия"}, {"basic", true}, {"controlTemplate", true},
            {"snippet", QString::fromLatin1(python ? row.python : row.native)}});
    return result;
}

void insertControlTemplate(QPlainTextEdit &editor, const QJsonObject &command) {
    auto cursor = editor.textCursor();
    auto snippet = indentSnippet(cursor, command.value("snippet").toString());
    static const QRegularExpression placeholder(QStringLiteral(R"(\$\{1:([^}]+)\})"));
    const auto match = placeholder.match(snippet);
    const auto start = cursor.selectionStart();
    if (match.hasMatch()) snippet.replace(match.capturedStart(), match.capturedLength(), match.captured(1));
    cursor.insertText(snippet);
    if (match.hasMatch()) {
        cursor.setPosition(start + match.capturedStart());
        cursor.setPosition(cursor.position() + match.capturedLength(1), QTextCursor::KeepAnchor);
    }
    editor.setTextCursor(cursor);
    editor.setFocus();
}

QJsonArray withReference(const QJsonArray &commands, const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return commands;
    // The extension's reference stores each command in its own hidden div.
    static const QRegularExpression section(
        R"re(<div\s+id="([^"]+)"[^>]*>(.*?)</div>)re", QRegularExpression::DotMatchesEverythingOption);
    QHash<QString, QString> sections;
    auto matches = section.globalMatch(QString::fromUtf8(file.readAll()));
    while (matches.hasNext()) {
        const auto match = matches.next();
        sections.insert(match.captured(1), match.captured(2).trimmed());
    }

    QJsonArray result;
    for (const auto &item : commands) {
        auto command = item.toObject();
        const auto referenceId = command.value("referenceId").toString(command.value("id").toString());
        const auto reference = sections.value(referenceId);
        if (!reference.isEmpty()) command.insert("referenceHtml", reference);
        result.append(command);
    }
    return result;
}

static QString localizedPythonComments(const QString &source) {
    static const QRegularExpression token(QStringLiteral(
        R"python("""[\s\S]*?"""|'''[\s\S]*?'''|"(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*'|#[ \t]*([^\r\n]*))python"));
    QString result;
    qsizetype start = 0;
    auto matches = token.globalMatch(source);
    while (matches.hasNext()) {
        const auto match = matches.next();
        if (match.capturedStart(1) < 0) continue;
        result += source.mid(start, match.capturedStart(1) - start);
        result += Localization::text(match.captured(1));
        start = match.capturedEnd(1);
    }
    return result + source.mid(start);
}

QString helpHtml(const QJsonObject &command) {
    const auto signature = title(command).toHtmlEscaped();
    const auto original = command.value("referenceHtml").toString();
    if (!original.isEmpty()) {
        static const QRegularExpression code(R"(<pre\b[^>]*>(.*?)</pre>)", QRegularExpression::DotMatchesEverythingOption);
        QString rich;
        qsizetype start = 0;
        auto blocks = code.globalMatch(original);
        while (blocks.hasNext()) {
            const auto match = blocks.next();
            rich += original.mid(start, match.capturedStart() - start);
            const auto plain = QTextDocumentFragment::fromHtml(match.captured()).toPlainText();
            rich += "<pre>" + CommandCatalog::highlightedCode(localizedPythonComments(plain.trimmed())) + "</pre>";
            start = match.capturedEnd();
        }
        return "<p><code>" + signature + "</code></p>" + rich + original.mid(start);
    }

    const auto prose = [](const QString &value) { return value.toHtmlEscaped().replace('\n', "<br>"); };
    auto html = "<h2>" + command.value("title").toString(title(command)).toHtmlEscaped() +
        "</h2><p>" + prose(command.value("description").toString()) +
        "</p><h3>Синтаксис</h3><pre>" + signature + "</pre>";
    auto parameters = command.value("parameters").toArray();
    if (parameters.isEmpty()) parameters = command.value("args").toArray();
    if (!parameters.isEmpty()) {
        html += "<h3>Параметры</h3><ul>";
        for (const auto &entry : parameters) {
            const auto param = entry.toObject();
            html += "<li><code>" + param.value("name").toString().toHtmlEscaped() + "</code> — " +
                prose(param.value("description").toString(param.value("label").toString()));
            if (param.contains("default"))
                html += " (значение в шаблоне <code>" +
                    param.value("default").toVariant().toString().toHtmlEscaped() + "</code>)";
            html += "</li>";
        }
        html += "</ul>";
    }
    auto returns = command.value("returns").toString();
    if (returns.isEmpty()) {
        const auto type = command.value("returnType").toString();
        if (type == "Number") returns = QStringLiteral("Число.");
        if (type == "Boolean") returns = QStringLiteral("Логическое значение.");
        if (type == "String") returns = QStringLiteral("Строка.");
    }
    if (!returns.isEmpty()) html += "<h3>Результат</h3><p>" + prose(returns) + "</p>";
    const auto sample = example(command);
    if (!sample.isEmpty()) html += "<h3>Пример</h3><pre>" + CommandCatalog::highlightedCode(sample) + "</pre>";
    QStringList notes;
    if (command.value("notes").isString()) notes << command.value("notes").toString();
    for (const auto &note : command.value("notes").toArray()) notes << note.toString();
    if (command.value("sim").isBool() && !command.value("sim").toBool())
        notes << QStringLiteral("Для этого действия нужен физический робот.");
    notes.removeAll(QString());
    if (!notes.isEmpty()) html += "<h3>Особенности</h3><p>" + prose(notes.join('\n')) + "</p>";
    return html;
}

void showHelp(QMainWindow *window, const QString &title, const QString &html) {
    showHelp(window, title, [html] { return html; });
}

void showHelp(QMainWindow *window, const QString &title, std::function<QString()> renderHtml) {
    if (!window) return;
    QPointer<QWidget> focused = QApplication::focusWidget();
    auto *dock = helpDock(window);
    if (!dock) {
        dock = new HelpDock(window);
        auto *browser = new QTextBrowser(dock);
        browser->setObjectName(QStringLiteral("commandHelpBrowser"));
        browser->setOpenExternalLinks(true);
        browser->setMinimumWidth(320);
        browser->setLineWrapMode(QTextEdit::WidgetWidth);
        browser->setWordWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
        browser->setFocusPolicy(Qt::ClickFocus);
        dock->setWidget(browser);
    }
    dock->setProperty("helpRequested", true);
    dock->setWindowTitle(Localization::displayText(title));
    dock->renderHtml = std::move(renderHtml);
    dock->refreshHtml(true);
    placeHelpDock(window, dock);
    if (focused && focused != QApplication::focusWidget()) focused->setFocus(Qt::OtherFocusReason);
}

bool isHelpVisible(const QMainWindow *window) {
    auto *dock = helpDock(window);
    return dock && dock->isVisible();
}

void alignHelpWithCommands(QMainWindow *window) {
    auto *dock = helpDock(window);
    if (dock && !dock->isHidden()) placeHelpDock(window, dock);
    else if (dock && window->corner(Qt::BottomRightCorner) != Qt::BottomDockWidgetArea)
        window->setCorner(Qt::BottomRightCorner, Qt::BottomDockWidgetArea);
}

void refreshHelpTheme(QMainWindow *window) {
    auto *dock = helpDock(window);
    if (dock && dock->property("helpRequested").toBool()) dock->refreshHtml();
}
void clearHelp(QMainWindow *window) {
    auto *dock = helpDock(window);
    if (!dock) return;
    dock->renderHtml = {};
    dock->setProperty("helpRequested", false);
    dock->setWindowTitle(studio::Localization::text("Подсказка"));
    if (auto *browser = dock->findChild<QTextBrowser *>(QStringLiteral("commandHelpBrowser"))) browser->clear();
    dock->restoreEditorSpaceAfterHide();
    dock->hide();
}
} // namespace studio::CommandBrowser
