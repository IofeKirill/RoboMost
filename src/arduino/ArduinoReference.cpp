#include "../app/ApplicationPaths.h"
#include "ArduinoReference.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonDocument>
#include <QMap>
#include <QSet>

namespace studio { namespace arduino {
namespace {
struct Data {
    QJsonArray commands;
    QJsonObject coverage;
    QHash<QString, QJsonObject> byId;
};

QJsonObject readObject(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto document = QJsonDocument::fromJson(file.readAll());
    return document.isObject() ? document.object() : QJsonObject{};
}

const Data &data()
{
    static const Data value = [] {
        Data result;
        QStringList folders{
            QDir(ApplicationPaths::dataDirectory()).filePath("resources/arduino/reference"),
            QDir::current().filePath("resources/arduino/reference")};
#ifdef STUDIO_SOURCE_DIR
        folders.append(QString::fromUtf8(STUDIO_SOURCE_DIR) + "/resources/arduino/reference");
#endif
        folders.append(QDir(QFileInfo(QString::fromUtf8(__FILE__)).absolutePath())
                           .filePath("../../resources/arduino/reference"));
        for (const auto &folder : folders) {
            const auto standard = readObject(QDir(folder).filePath("standard.json"));
            const auto libraries = readObject(QDir(folder).filePath("libraries.json"));
            if (standard.value("schemaVersion").toInt() != 1 ||
                libraries.value("schemaVersion").toInt() != 1) continue;
            QSet<QString> identifiers;
            for (const auto &catalog : {standard, libraries}) {
                for (const auto &entry : catalog.value("commands").toArray()) {
                    const auto command = entry.toObject();
                    const QString id = command.value("id").toString();
                    if (id.isEmpty() || identifiers.contains(id)) continue;
                    identifiers.insert(id);
                    result.commands.append(command);
                    result.byId.insert(id, command);
                }
            }
            result.coverage = readObject(QDir(folder).filePath("coverage.json"));
            result.coverage.insert("standardCommandCount", standard.value("commands").toArray().size());
            result.coverage.insert("standardReferencePages", standard.value("sourceIndex").toObject().value("pages"));
            result.coverage.insert("totalCommandCount", result.commands.size());
            result.coverage.insert("available", !result.commands.isEmpty());
            break;
        }
        return result;
    }();
    return value;
}

QString escaped(const QJsonValue &value)
{
    return value.toString().toHtmlEscaped().replace('\n', "<br>");
}

QString lines(const QJsonValue &value)
{
    QString result;
    if (value.isArray()) {
        for (const auto &item : value.toArray())
            if (!item.toString().isEmpty()) result += "<li>" + escaped(item) + "</li>";
    } else if (value.isString() && !value.toString().isEmpty()) result = "<li>" + escaped(value) + "</li>";
    return result.isEmpty() ? QString() : "<ul>" + result + "</ul>";
}
}

const QList<QPair<QString, QStringList>> &ArduinoReference::basicGroups() {
    static const QList<QPair<QString, QStringList>> groups{
        {"Скетч", {"setup", "loop"}},
        {"Цифровые входы и выходы", {"pinMode", "digitalRead", "digitalWrite", "INPUT", "OUTPUT",
                                    "INPUT_PULLUP", "HIGH", "LOW", "LED_BUILTIN"}},
        {"Аналоговый ввод и ШИМ", {"analogRead", "analogWrite", "analogReference", "map", "constrain"}},
        {"Время и сигналы", {"delay", "millis", "micros", "pulseIn", "tone", "noTone"}},
        {"Порт Serial", {"Serial.begin", "Serial.print", "Serial.println", "Serial.available", "Serial.read", "Serial.write"}}
    };
    return groups;
}

QJsonArray ArduinoReference::commands() { return data().commands; }
QJsonObject ArduinoReference::find(const QString &id) { return data().byId.value(id); }
QJsonObject ArduinoReference::coverage() { return data().coverage; }

QJsonArray ArduinoReference::completionCommands()
{
    static const QJsonArray cached = [] {
    QJsonArray result;
    QMap<QString, int> indices;
    for (const auto &entry : data().commands) {
        auto command = entry.toObject();
        const auto kind = command.value("kind").toString();
        if (kind == "library" || kind == "constructor") continue;
        const auto name = command.value("name").toString();
        if (name.isEmpty()) continue;
        if (indices.contains(name)) {
            const int index = indices.value(name);
            auto original = result[index].toObject();
            auto overloads = original.value("overloads").toArray();
            if (overloads.isEmpty()) overloads.append(original.value("signature"));
            if (!overloads.contains(command.value("signature"))) overloads.append(command.value("signature"));
            original.insert("overloads", overloads);
            result[index] = original;
        } else {
            indices.insert(name, result.size());
            command.insert("referenceId", command.value("id"));
            result.append(command);
        }
    }
    return result;
    }();
    return cached;
}

QString ArduinoReference::helpHtml(const QJsonObject &command, bool light)
{
    if (command.isEmpty()) return QStringLiteral("<p>Справка для этой записи недоступна.</p>");
    const auto ink = light ? "#203a31" : "#ececf0";
    const auto muted = light ? "#53665d" : "#b5b5c1";
    const auto panel = light ? "#edf3ec" : "#252529";
    const auto border = light ? "#c2d0c6" : "#44444e";
    QString html = QStringLiteral("<html><head><meta charset='utf-8'><style>"
        "body{color:%1;font-family:sans-serif;font-size:10pt;}h2{font-size:15pt;}"
        "h3{font-size:11pt;margin-top:15px;}pre{background:%2;padding:9px;white-space:pre-wrap;}"
        "td,th{border-bottom:1px solid %3;padding:5px;vertical-align:top;text-align:left;}"
        "small{color:%4;}a{color:%1;}table{border-collapse:collapse;width:100%;}"
        "</style></head><body>").arg(ink, panel, border, muted);
    html += "<h2>" + escaped(command.value("title")) + "</h2>";
    if (!command.value("description").toString().isEmpty())
        html += "<p>" + escaped(command.value("description")) + "</p>";
    html += "<h3>Синтаксис</h3><pre>" + escaped(command.value("signature")) + "</pre>";
    const auto overloads = command.value("overloads").toArray();
    if (overloads.size() > 1) {
        html += "<h3>Варианты вызова</h3>";
        for (const auto &signature : overloads) html += "<pre>" + escaped(signature) + "</pre>";
    }
    const auto parameters = command.value("parameters").toArray();
    bool describedParameters = false;
    for (const auto &value : parameters)
        describedParameters |= value.isObject() && !value.toObject().value("description").toString().isEmpty();
    if (describedParameters) {
        html += "<h3>Аргументы</h3><table><tr><th>Имя</th><th>Описание</th></tr>";
        for (const auto &value : parameters) {
            if (!value.isObject()) { html += "<tr><td colspan='2'>" + escaped(value) + "</td></tr>"; continue; }
            const auto parameter = value.toObject();
            html += "<tr><td><code>" + escaped(parameter.value("name")) + "</code>";
            if (!parameter.value("type").toString().isEmpty()) html += "<br><small>" + escaped(parameter.value("type")) + "</small>";
            html += "</td><td>" + escaped(parameter.value("description")) + "</td></tr>";
        }
        html += "</table>";
    }
    const auto returned = command.value("returns").toString(command.value("returnType").toString());
    if (!returned.isEmpty()) html += "<h3>Результат</h3><p>" + returned.toHtmlEscaped() + "</p>";
    const auto example = command.value("example").toString(command.value("snippet").toString());
    if (!example.isEmpty()) html += "<h3>Применение</h3><pre>" + example.toHtmlEscaped() + "</pre>";
    if (!command.value("include").toString().isEmpty())
        html += "<p><code>#include &lt;" + escaped(command.value("include")) + "&gt;</code></p>";
    html += lines(command.value("notes"));
    if (!command.value("boardSupport").toString().isEmpty()) html += "<h3>Платы и режимы</h3><p>" + escaped(command.value("boardSupport")) + "</p>";
    const auto comment = command.value("sourceComment").toString();
    if (!comment.isEmpty() && !command.value("description").toString().startsWith(comment.left(50)))
        html += "<h3>Примечание разработчика библиотеки</h3><p>" + comment.toHtmlEscaped().replace('\n', "<br>") + "</p>";
    const auto package = command.value("library").toString();
    const auto sourceFile = command.value("sourceFile").toString();
    if (!package.isEmpty() || !sourceFile.isEmpty()) {
        html += "<h3>Источник</h3><p>" + package.toHtmlEscaped();
        if (!command.value("version").toString().isEmpty()) html += " " + escaped(command.value("version"));
        if (!sourceFile.isEmpty()) html += "<br><code>" + sourceFile.toHtmlEscaped() + ":" + QString::number(command.value("sourceLine").toInt()) + "</code>";
        html += "</p>";
    }
    const auto url = command.value("sourceUrl").toString();
    if (url.startsWith("https://") || url.startsWith("http://"))
        html += "<p><a href='" + url.toHtmlEscaped() + "'>Документация разработчика</a></p>";
    html += "</body></html>";
    return html;
}

}}
