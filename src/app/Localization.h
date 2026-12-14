#pragma once

#include "ApplicationPaths.h"

#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSettings>
#include <QTextDocumentFragment>
#include <QTranslator>
#include <QVector>
#include <QUrl>
#include <QUrlQuery>

namespace studio::Localization {

inline QDir directory() {
    return QDir(QDir(ApplicationPaths::dataDirectory()).filePath(QStringLiteral("resources/i18n")));
}

inline QJsonObject catalog(const QString &code) {
    QFile file(directory().filePath(code + QStringLiteral(".json")));
    if (!file.open(QIODevice::ReadOnly)) return {};
    const auto root = QJsonDocument::fromJson(file.readAll()).object();
    return root.value(QStringLiteral("language")).toString() == code ? root : QJsonObject{};
}

inline QList<QPair<QString, QString>> availableLanguages() {
    QList<QPair<QString, QString>> result{{QStringLiteral("ru"), QStringLiteral("Русский")}};
    for (const auto &file : directory().entryList({QStringLiteral("*.json")}, QDir::Files, QDir::Name)) {
        const auto code = QFileInfo(file).completeBaseName();
        const auto metadata = catalog(code);
        const auto name = metadata.value(QStringLiteral("nativeName")).toString();
        if (code != QStringLiteral("ru") && !name.isEmpty() && !metadata.value(QStringLiteral("messages")).toObject().isEmpty())
            result.append({code, name});
    }
    return result;
}

inline const QString &language() {
    static const QString code = [] {
        const QSettings installer(ApplicationPaths::installMarker(), QSettings::IniFormat);
        const auto installed = installer.value(QStringLiteral("Localization/Language"), QStringLiteral("ru"));
        const auto requested = QSettings().value(QStringLiteral("ui/language"), installed).toString();
        static const QRegularExpression locale(QStringLiteral("^[a-z]{2,3}(-[A-Za-z0-9]{2,8})*$"));
        if (locale.match(requested).hasMatch() && requested != QStringLiteral("ru") && !catalog(requested).isEmpty())
            return requested;
        return QStringLiteral("ru");
    }();
    return code;
}

inline const QJsonObject &messages() {
    static const QJsonObject dictionary = language() == QStringLiteral("ru") ? QJsonObject{}
        : catalog(language()).value(QStringLiteral("messages")).toObject();
    return dictionary;
}

inline QString lookup(const QString &source) {
    if (messages().isEmpty()) return {};
    return messages().value(source).toString();
}

inline QString displayText(const QString &source) {
    if (messages().isEmpty() || source.isEmpty()) return source;
    const auto exact = lookup(source);
    if (!exact.isEmpty()) return exact;
    qsizetype start = 0;
    auto finish = source.size();
    while (start < finish && source[start].isSpace()) ++start;
    while (finish > start && source[finish - 1].isSpace()) --finish;
    const auto body = source.mid(start, finish - start);
    auto translated = lookup(body);
    if (translated.isEmpty()) translated = lookup(body.simplified());
    if (translated.isEmpty()) return source;
    return source.left(start) + translated + source.mid(finish);
}

inline QString text(const QString &source) { return displayText(source); }
inline QString text(const char *source) { return displayText(QString::fromUtf8(source)); }

inline QString html(const QString &source) {
    if (messages().isEmpty()) return source;
    static const QRegularExpression tokens(QStringLiteral("<!--[\\s\\S]*?-->|<(/?)([A-Za-z][A-Za-z0-9:-]*)\\b[^>]*>|[^<]+|<"));
    static const QStringList preserved{QStringLiteral("code"), QStringLiteral("pre"),
        QStringLiteral("style"), QStringLiteral("script"), QStringLiteral("svg")};
    QStringList skip;
    QString result;
    result.reserve(source.size());
    auto iterator = tokens.globalMatch(source);
    while (iterator.hasNext()) {
        const auto match = iterator.next();
        const auto raw = match.captured();
        if (raw.startsWith('<')) {
            const auto tag = match.captured(2).toLower();
            if (preserved.contains(tag)) {
                if (match.captured(1).isEmpty()) {
                    if (!raw.endsWith(QStringLiteral("/>"))) skip.append(tag);
                } else if (!skip.isEmpty() && skip.last() == tag) {
                    skip.removeLast();
                }
            }
            result += raw;
            continue;
        }
        if (!skip.isEmpty()) {
            result += raw;
            continue;
        }
        const auto plain = raw.contains('&') ? QTextDocumentFragment::fromHtml(raw).toPlainText() : raw;
        const auto translated = displayText(plain);
        if (translated == plain) {
            result += raw;
        } else {
            qsizetype start = 0;
            qsizetype finish = raw.size();
            while (start < finish && raw[start].isSpace()) ++start;
            while (finish > start && raw[finish - 1].isSpace()) --finish;
            result += raw.left(start) + translated.trimmed().toHtmlEscaped() + raw.mid(finish);
        }
    }
    return result;
}

class Translator final : public QTranslator {
  public:
    using QTranslator::QTranslator;
    bool isEmpty() const override { return messages().isEmpty(); }
    QString translate(const char *, const char *source, const char *, int) const override {
        return source ? lookup(QString::fromUtf8(source)) : QString{};
    }
};

inline void install(QCoreApplication &application) {
    if (!messages().isEmpty()) application.installTranslator(new Translator(&application));
}

inline QUrl pageUrl(QUrl url) {
    if (messages().isEmpty()) return url;
    QUrlQuery query(url);
    query.addQueryItem(QStringLiteral("robomostLanguage"), language());
    url.setQuery(query);
    return url;
}

} // namespace studio::Localization
