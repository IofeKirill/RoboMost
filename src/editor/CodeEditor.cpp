#include "../app/Localization.h"
#include "../app/ApplicationPaths.h"
#include "CodeEditor.h"
#include "StudentSymbols.h"
#include "../app/ProgramDevices.h"
#include "CommandCatalog.h"
#include "SignatureHelp.h"

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QContextMenuEvent>
#include <QDynamicPropertyChangeEvent>
#include <QCompleter>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontInfo>
#include <QHelpEvent>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QPixmapCache>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QSettings>
#include <QSet>
#include <QScrollBar>
#include <QShortcut>
#include <QStandardItemModel>
#include <QSyntaxHighlighter>
#include <QTabWidget>
#include <QTextBlock>
#include <QTextLayout>
#include <QTimer>
#include <QToolTip>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <algorithm>

namespace studio {
namespace {
const auto BasicKeywords = QStringLiteral(
    "If Then ElseIf Else EndIf While EndWhile For To Step EndFor Sub EndSub Return Let Break Continue "
    "And Or Not Mod True False Rem folder");


QColor blended(const QColor &base, const QColor &overlay, double weight) {
    return QColor::fromRgbF(base.redF() * (1.0 - weight) + overlay.redF() * weight,
                            base.greenF() * (1.0 - weight) + overlay.greenF() * weight,
                            base.blueF() * (1.0 - weight) + overlay.blueF() * weight);
}

QColor syntaxColor(const char *dark, const char *light, bool lightTheme) {
    return QColor(QLatin1String(lightTheme ? light : dark));
}

QColor indentationColor(int level, bool lightTheme) {
    static const char *dark[] = {"#3b2d42", "#423923", "#234236", "#243a50", "#37304d", "#463228"};
    static const char *light[] = {"#f6dfe9", "#f3e9c9", "#ddefdf", "#dcecf9", "#eae1f8", "#f3e3d6"};
    return QColor(QLatin1String(lightTheme ? light[level % 6] : dark[level % 6]));
}

using TextRange = QPair<int, int>;

QList<TextRange> matchingText(const QTextDocument *document, const QString &query,
                              bool caseSensitive, bool wholeWords = false) {
    if (query.isEmpty()) return {};
    QString pattern = QRegularExpression::escape(query);
    if (wholeWords)
        pattern = QStringLiteral("(?<![\\p{L}\\p{N}\\p{M}_])%1(?![\\p{L}\\p{N}\\p{M}_])").arg(pattern);
    const QRegularExpression expression(pattern, caseSensitive ? QRegularExpression::NoPatternOption
                                                               : QRegularExpression::CaseInsensitiveOption);
    QList<TextRange> ranges;
    auto matches = expression.globalMatch(document->toPlainText());
    while (matches.hasNext()) {
        const auto match = matches.next();
        ranges.append({static_cast<int>(match.capturedStart()), static_cast<int>(match.capturedEnd())});
    }
    return ranges;
}

QTextCursor cursorForRange(QTextDocument *document, const TextRange &range) {
    QTextCursor cursor(document);
    cursor.setPosition(range.first);
    cursor.setPosition(range.second, QTextCursor::KeepAnchor);
    return cursor;
}

QColor bracketColor(int level, bool lightTheme) {
    static const char *dark[] = {"#f4cf77", "#f0a8e7", "#81dfc4", "#9dcbff", "#c5b5ff", "#f8b49b"};
    static const char *light[] = {"#795400", "#962371", "#006b56", "#1d5e9e", "#62499b", "#9a4324"};
    return syntaxColor(dark[level % 6], light[level % 6], lightTheme);
}

const QString openingBrackets = QStringLiteral("([{");
const QString closingBrackets = QStringLiteral(")]}");

enum BlockLexicalState {
    Code,
    CppBlockComment,
    PythonTripleSingle,
    PythonTripleDouble,
    CppRawString,
    ContinuedSingleQuote,
    ContinuedDoubleQuote,
    CppLineComment
};

int lexicalState(int state) {
    return state < 0 ? Code : state & 7;
}

struct CodeBracket {
    int offset;
    QChar character;
    bool unmatchedClosing;
};

struct BracketBlockData : QTextBlockUserData {
    QVector<CodeBracket> brackets;
    QString openBrackets;
    QString rawStringEnd;
};

const BracketBlockData *bracketData(const QTextBlock &block) {
    return block.isValid() ? static_cast<const BracketBlockData *>(block.userData()) : nullptr;
}

const CodeBracket *codeBracketAt(const QTextDocument *document, int position) {
    if (position < 0 || position >= document->characterCount() - 1) return nullptr;
    const auto block = document->findBlock(position);
    const auto *data = bracketData(block);
    if (!data) return nullptr;
    const int offset = position - block.position();
    const auto found = std::lower_bound(data->brackets.cbegin(), data->brackets.cend(), offset,
                                        [](const CodeBracket &bracket, int at) { return bracket.offset < at; });
    return found != data->brackets.cend() && found->offset == offset ? &*found : nullptr;
}

int continuedQuote(QChar quote) {
    return quote == QLatin1Char('\'') ? ContinuedSingleQuote : ContinuedDoubleQuote;
}

QChar quoteInState(int state) {
    if (state == ContinuedSingleQuote) return QLatin1Char('\'');
    if (state == ContinuedDoubleQuote) return QLatin1Char('"');
    return {};
}

bool scanQuotedText(const QString &text, int &position, QChar quote) {
    while (position < text.size()) {
        const auto character = text[position++];
        if (character == quote) return false;
        if (character == QLatin1Char('\\')) {
            if (position == text.size()) return true;
            ++position;
        }
    }
    return false;
}

QString pythonCommandName(const QJsonObject &command) {
    if (command.value("id").toString() == QStringLiteral("control.sgn"))
        return QStringLiteral("sgn");
    const auto name = command.value("name").toString();
    return name.isEmpty() ? command.value("id").toString() : name;
}

QString pythonCommandSignature(const QJsonObject &command) {
    const auto signature = command.value("signature").toString();
    if (!signature.isEmpty()) return signature;
    if (!command.value("args").isArray()) return {};
    QStringList arguments;
    for (const auto &entry : command.value("args").toArray()) {
        const auto argument = entry.toObject();
        const auto value = argument.value("value");
        if (value.isBool()) arguments.append(value.toBool() ? QStringLiteral("True") : QStringLiteral("False"));
        else if (value.isNull()) arguments.append(QStringLiteral("None"));
        else {
            const auto encoded = QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact);
            arguments.append(QString::fromUtf8(encoded.mid(1, encoded.size() - 2)));
        }
    }
    return pythonCommandName(command) + QLatin1Char('(') + arguments.join(QStringLiteral(", ")) + QLatin1Char(')');
}

struct PythonLine {
    QString code;
    bool inString = false, inComment = false;
    int openBrackets = 0;
};

PythonLine pythonLine(const QString &text, int previousBlockState) {
    PythonLine result;
    const int state = lexicalState(previousBlockState);
    QString triple = state == PythonTripleSingle ? QStringLiteral("'''")
                     : state == PythonTripleDouble ? QStringLiteral("\"\"\"") : QString();
    QChar quote = quoteInState(state);
    int i = 0;
    while (i < text.size()) {
        if (!triple.isEmpty()) {
            if (text[i] == QLatin1Char('\\')) { i += 2; continue; }
            if (text.mid(i, 3) == triple) { triple.clear(); i += 3; }
            else ++i;
        } else if (!quote.isNull()) {
            if (text[i] == QLatin1Char('\\')) { i += 2; continue; }
            if (text[i++] == quote) quote = QChar();
        } else if (text[i] == QLatin1Char('#')) { result.inComment = true; break; }
        else if (text[i] == QLatin1Char('\'') || text[i] == QLatin1Char('"')) {
            quote = text[i];
            result.code += QLatin1Char(' ');
            if (text.mid(i, 3) == QString(3, quote)) {
                triple = QString(3, quote); quote = QChar(); i += 3;
            } else ++i;
        } else {
            if (QStringLiteral("([{").contains(text[i])) ++result.openBrackets;
            if (QStringLiteral(")]}").contains(text[i])) --result.openBrackets;
            result.code += text[i++];
        }
    }
    result.inString = !quote.isNull() || !triple.isEmpty();
    return result;
}

const QRegularExpression &pythonImportStatement() {
    static const QRegularExpression expression(QStringLiteral(
        R"((?:^|[;:])[ \t]*(?:from[ \t]+([\p{L}\p{N}_.]+)[ \t]+import\b|import[ \t]+([^;#\r\n]+)))"));
    return expression;
}

const QRegularExpression &pythonImportItem() {
    static const QRegularExpression expression(QStringLiteral(
        R"((?:^|,)[ \t]*([\p{L}_][\p{L}\p{N}_.]*)(?:[ \t]+as[ \t]+([\p{L}_][\p{L}\p{N}_]*))?)"));
    return expression;
}

struct IndentationSpan {
    int start, length, level;
};

QVector<IndentationSpan> indentationSpans(const QString &text) {
    QVector<IndentationSpan> result;
    int column = 0;
    for (int position = 0; position < text.size(); ++position) {
        const QChar character = text[position];
        if (character != QLatin1Char(' ') && character != QLatin1Char('\t'))
            break;
        const int level = column / 4;
        if (result.isEmpty() || result.last().level != level)
            result.append({position, 1, level});
        else
            ++result.last().length;
        column += character == QLatin1Char('\t') ? 4 - column % 4 : 1;
    }
    return result;
}

class Gutter final : public QWidget {
  public:
    explicit Gutter(CodeEditor *editor) : QWidget(editor), editor_(editor) {
        setObjectName(QStringLiteral("editorGutter"));
    }

    QSize sizeHint() const override {
        return {editor_->gutterWidth(), 0};
    }

  protected:
    void paintEvent(QPaintEvent *event) override {
        editor_->paintGutter(event);
    }

  private:
    CodeEditor *editor_;
};

class CppHighlighter final : public QSyntaxHighlighter {
  public:
    explicit CppHighlighter(QTextDocument *document, bool lightTheme) : QSyntaxHighlighter(document) {
        setLightTheme(lightTheme);
        importRefresh_.setSingleShot(true);
        connect(&importRefresh_, &QTimer::timeout, this, [this] { refreshImportedModules(); });
        connect(document, &QTextDocument::contentsChange, this, [this](int, int removed, int added) {
            if (python_ && (removed || added))
                importRefresh_.start(0);
        });
    }

    void setCommandColours(bool enabled, const QColor &ink) {
        if (colouredCommands_ == enabled && commandInk_ == ink) return;
        colouredCommands_ = enabled;
        commandInk_ = ink;
        rulesDirty_ = true;
    }

    void setLightTheme(bool lightTheme) {
        if (lightTheme_ == lightTheme && !rulesDirty_) return;
        lightTheme_ = lightTheme;
        rulesDirty_ = false;
        rules_.clear();
        if (basic_) {
            add(QStringLiteral(R"(\b(?:%1)\b)").arg(QString(BasicKeywords).replace(' ', '|')),
                syntaxColor("#c792ea", "#8250a8", lightTheme_), QRegularExpression::CaseInsensitiveOption);
            add(QStringLiteral(R"(\b\d+(?:\.\d+)?\b)"), syntaxColor("#f78c6c", "#a6411d", lightTheme_));
            for (const auto &value : pythonCommands_) {
                const auto row = value.toObject();
                add(QStringLiteral(R"(\b%1\b)").arg(QRegularExpression::escape(row["name"].toString())),
                    commandColour(CommandCatalog::categoryColor(row["category"].toString())),
                    QRegularExpression::CaseInsensitiveOption);
            }
            rehighlight();
            return;
        }
        if (nxc_) {
            add(QStringLiteral("\\b(?:task|repeat|until|while|do|for|if|else|switch|case|default|break|continue|return|sub|inline|int|long|float|byte|bool|string|char|short|unsigned|void|const|true|false|mutex|start|stop)\\b"),syntaxColor("#c792ea", "#8250a8", lightTheme_));
            for (const auto &value : pythonCommands_) {
                const auto c=value.toObject();const auto id=c.value("name").toString(c.value("id").toString());
                if(!id.isEmpty())add(QStringLiteral("\\b%1\\b").arg(QRegularExpression::escape(id)),
                    commandColour(CommandCatalog::categoryColor(c.value("category").toString())));
            }
            add(QStringLiteral("\\b(?:OUT_[A-C]+|IN_[1-4]|BTN[A-Z]+|LCD_LINE[1-8])\\b"),syntaxColor("#f0ce80", "#875e0e", lightTheme_));
            add(QStringLiteral("\\b(?:0[xX][0-9a-fA-F]+|\\d+(?:\\.\\d*)?)\\b"),syntaxColor("#f78c6c", "#a6411d", lightTheme_));
            rehighlight();return;
        }
        if (python_) {
            add(QStringLiteral("\\b[\\p{L}_][\\p{L}\\p{N}_]*(?=\\s*\\()"),
                syntaxColor("#a5bff1", "#3562a8", lightTheme_));
            add(QStringLiteral("\\b(?:False|None|True|and|as|assert|async|await|break|case|class|continue|"
                               "def|del|elif|else|except|finally|for|from|global|if|import|in|is|lambda|"
                               "match|nonlocal|not|or|pass|raise|return|try|while|with|yield)\\b"),
                syntaxColor("#c792ea", "#8250a8", lightTheme_));
            add(QStringLiteral("\\b(?:abs|all|any|bool|dict|enumerate|float|input|int|len|list|max|min|"
                               "print|range|reversed|round|set|sorted|str|sum|tuple|zip)\\b"),
                syntaxColor("#80d4c6", "#007d72", lightTheme_));
            QMap<QString, QStringList> commandGroups;
            QSet<QString> catalogModules;
            for (const auto &entry : pythonCommands_) {
                const auto command = entry.toObject();
                const auto id = pythonCommandName(command);
                if (!id.isEmpty()) {
                    const auto color = commandColour(
                        CommandCatalog::categoryColor(command.value("category").toString())).name();
                    commandGroups[color].append(QRegularExpression::escape(id));
                    const auto boundary = id.lastIndexOf(QLatin1Char('.'));
                    if (boundary > 0) catalogModules.insert(id.left(boundary));
                }
            }
            for (auto group = commandGroups.cbegin(); group != commandGroups.cend(); ++group)
                add(QStringLiteral("\\b(?:%1)\\b").arg(group.value().join(QLatin1Char('|'))), QColor(group.key()));
            add(QStringLiteral("\\b(?:0[xX][0-9a-fA-F_]+|0[bB][01_]+|0[oO][0-7_]+|"
                               "\\d[\\d_]*(?:\\.[\\d_]*)?(?:[eE][+-]?[\\d_]+)?)[jJ]?\\b"),
                syntaxColor("#f78c6c", "#a6411d", lightTheme_));
            catalogModules_ = std::move(catalogModules);
            updateLibraryReferences();
            rehighlight();
            return;
        }
        add(QStringLiteral("\\b[A-Za-z_][A-Za-z_0-9]*(?=\\s*\\()"),
            customCpp_ ? syntaxColor("#ffd17a", "#804b00", lightTheme_)
                       : syntaxColor("#a5bff1", "#3562a8", lightTheme_));
        add(QStringLiteral(
                "\\b(?:alignas|alignof|asm|auto|bool|break|case|catch|char|char16_t|char32_t|class|const|"
                "constexpr|const_cast|continue|decltype|default|delete|do|double|dynamic_cast|else|enum|"
                "explicit|export|extern|false|float|for|friend|if|inline|int|long|mutable|namespace|new|"
                "noexcept|nullptr|operator|private|protected|public|register|reinterpret_cast|return|short|"
                "signed|sizeof|static|static_assert|static_cast|struct|switch|template|this|thread_local|"
                "throw|true|try|typedef|typeid|typename|union|unsigned|using|virtual|void|volatile|wchar_t|"
                "while|override|final|task)\\b"),
            syntaxColor("#c792ea", "#8250a8", lightTheme_));
        add(QStringLiteral("\\b(?:bool|char|char16_t|char32_t|double|float|int|long|short|signed|unsigned|"
                           "void|wchar_t)\\b"),
            syntaxColor("#80d4c6", "#007d72", lightTheme_));
        if (customCpp_) {
            // The reference supplies completion and help. Its entries can
            // share names with C++ keywords and user identifiers.
            add(QStringLiteral("\\b(?:String|boolean|byte|word|size_t|u?int(?:8|16|32|64)_t)\\b"),
                syntaxColor("#80d4c6", "#007d72", lightTheme_));
            add(QStringLiteral("\\b(?:HIGH|LOW|INPUT|OUTPUT|INPUT_PULLUP|LED_BUILTIN|"
                               "CHANGE|RISING|FALLING|LSBFIRST|MSBFIRST|A[0-9]+)\\b"),
                syntaxColor("#89bdff", "#28599a", lightTheme_));
        } else {
        add(QStringLiteral("\\b(?:Task|RGB|RawReflection|HSV|GyroReading|IRBeacon|SharedValue|MotorPort|"
                           "SensorPort|BrickButton|LEDColor|ColorID|ColorSensorMode|ScreenFont|ScreenIcon|"
                           "ScreenSize|string|int64_t)\\b"),
            syntaxColor("#80d4c6", "#007d72", lightTheme_));
        add(QStringLiteral(
                "\\b(?:Motor|MotorSpeed|MotorDegrees|MotorTime|StopMotor|StopAllMotors|Encoder|ResetEncoder|"
                "ReadColorLight|ReadAmbientLight|ReadColor|ReadRGB|ReadUltrasonic|ReadGyro|ReadGyroRate|"
                "ResetGyro|ReadTouch|ReadIR|Wait|Time|Watch|ScreenText|ClearScreen|ButtonPressed|"
                "SetLED|PlayTone|StartTask|WaitTask|StopTask|TaskShouldStop|ConnectRobot|SendMessage|"
                "ReadMessage|ReadNumber|ReadBoolean|MessageAvailable|MotorBusy|TaskRunning)\\b"),
            colouredCommands_ ? syntaxColor("#82aaff", "#3562a8", lightTheme_) : commandInk_);
        // Use the same category colors in code, the command tree and completion popup.
        QMap<QString, QStringList> commandGroups;
        for (const auto &command : CommandCatalog::all()) {
            const QString word = command.id.section(QLatin1Char('.'), 0, 0);
            if (word == QStringLiteral("task")) continue;
            const QString color = commandColour(command.color).name();
            if (!commandGroups[color].contains(word))
                commandGroups[color].append(QRegularExpression::escape(word));
        }
        for (auto group = commandGroups.cbegin(); group != commandGroups.cend(); ++group)
            add(QStringLiteral("\\b(?:%1)\\b").arg(group.value().join(QLatin1Char('|'))),
                QColor(group.key()));
        add(QStringLiteral("\\b(?:A|B|C|D|S1|S2|S3|S4|Up|Enter|Down|Right|Left|Back|Off|Green|Red|Orange|"
                           "GreenFlash|RedFlash|OrangeFlash|GreenPulse|RedPulse|OrangePulse|Normal|Small|"
                           "Large|Tiny|NoColor|Black|Blue|GreenColor|Yellow|RedColor|"
                           "White|Brown|Reflected|Ambient|Color|ReflectedRaw|RGBRaw)\\b"),
            syntaxColor("#f0ce80", "#875e0e", lightTheme_));
        }
        if (!customCpp_)
            add(QStringLiteral("(?<=\\.)[A-Za-z_][A-Za-z_0-9]*\\b"),
                syntaxColor("#9bd1dc", "#226478", lightTheme_));
        add(QStringLiteral(
                "\\b(?:0[xX][0-9a-fA-F]+|0[bB][01]+|\\d+(?:\\.\\d*)?(?:[eE][+-]?\\d+)?)[uUlLfF]*\\b"),
            syntaxColor("#f78c6c", "#a6411d", lightTheme_));
        add(QStringLiteral("^\\s*#\\s*[A-Za-z_]+"), syntaxColor("#89ddff", "#225e85", lightTheme_));
        rehighlight();
    }

    void setAliases(const QStringList &aliases) {
        QStringList escaped;
        for (const auto &alias : aliases)
            escaped.append(QRegularExpression::escape(alias));
        const auto pattern = python_ ? QStringLiteral("(?<![\\p{L}\\p{N}\\p{M}_])(?:%1)(?![\\p{L}\\p{N}\\p{M}_])")
                                     : QStringLiteral("\\b(?:%1)\\b");
        aliases_ =
            escaped.isEmpty()
                ? QRegularExpression()
                : QRegularExpression(pattern.arg(escaped.join(QLatin1Char('|'))));
        rehighlight();
    }

    void setLanguage(bool python, const QJsonArray &commands, bool nxc = false, bool customCpp = false, bool basic = false) {
        if (python_ != python || nxc_ != nxc || basic_ != basic || customCpp_ != customCpp || pythonCommands_ != commands) {
            python_ = python; nxc_ = nxc; basic_ = basic; customCpp_ = customCpp;
            pythonCommands_ = commands;
            rulesDirty_ = true;
        }
        setLightTheme(lightTheme_);
        if (python_) refreshImportedModules();
    }

  protected:
    void highlightBlock(const QString &text) override {
        for (const auto &rule : rules_) {
            auto matches = rule.expression.globalMatch(text);
            while (matches.hasNext()) {
                const auto match = matches.next();
                setFormat(static_cast<int>(match.capturedStart()), static_cast<int>(match.capturedLength()),
                          rule.format);
            }
        }
        if (!aliases_.pattern().isEmpty()) {
            auto matches = aliases_.globalMatch(text);
            while (matches.hasNext()) {
                const auto match = matches.next();
                setFormat(static_cast<int>(match.capturedStart()), static_cast<int>(match.capturedLength()),
                          syntaxColor("#f0ce80", "#875e0e", lightTheme_));
            }
        }
        // Lex strings and comments after keywords so their contents stay one color.
        const QColor stringColor = syntaxColor("#c3e88d", "#456b1f", lightTheme_);
        const QColor commentColor = syntaxColor("#85c990", "#336e43", lightTheme_);
        auto *data = new BracketBlockData;
        if (const auto *previous = bracketData(currentBlock().previous())) {
            data->openBrackets = previous->openBrackets;
            data->rawStringEnd = previous->rawStringEnd;
        }
        int state = Code;
        if (basic_) {
            static const QRegularExpression tokens(QStringLiteral(R"basic("(?:""|[^"])*"?|'[^\n]*|^\s*Rem\b.*|[()\[\]])basic"),
                                                    QRegularExpression::CaseInsensitiveOption);
            auto matches = tokens.globalMatch(text);
            data->openBrackets.clear();
            while (matches.hasNext()) {
                const auto match = matches.next();
                const auto token = match.captured();
                const auto start = int(match.capturedStart());
                if (token.startsWith('"')) setFormat(start, int(token.size()), stringColor);
                else if (token.size() == 1 && (openingBrackets.contains(token[0]) || closingBrackets.contains(token[0])))
                    highlightBracket(token[0], start, *data);
                else setFormat(start, int(token.size()), commentColor);
            }
        } else if (python_) {
            highlightLibraries(text);
            state = highlightPython(text, stringColor, commentColor, *data);
        } else {
            state = highlightCpp(text, stringColor, commentColor, *data);
        }
        const auto *old = bracketData(currentBlock());
        int changeBit = qMax(0, currentBlockState()) & 8;
        // Qt rehighlights the following block when the state changes. Toggle
        // the extra bit whenever its incoming bracket or raw string context changes.
        if (!old || old->openBrackets != data->openBrackets || old->rawStringEnd != data->rawStringEnd)
            changeBit ^= 8;
        setCurrentBlockState(state | changeBit);
        setCurrentBlockUserData(data);
        highlightIndentation(text);
    }

  private:
    void highlightBracket(QChar character, int offset, BracketBlockData &data) {
        const auto opening = openingBrackets.indexOf(character);
        if (opening >= 0) {
            setFormat(offset, 1, bracketColor(int(data.openBrackets.size()), lightTheme_));
            data.openBrackets.append(character);
            data.brackets.append({offset, character, false});
            return;
        }
        const auto closing = closingBrackets.indexOf(character);
        if (closing < 0) return;
        const bool unmatched = data.openBrackets.isEmpty() || data.openBrackets.back() != openingBrackets[closing];
        if (unmatched) {
            setFormat(offset, 1, syntaxColor("#ff8a95", "#a41d3c", lightTheme_));
        } else {
            data.openBrackets.chop(1);
            setFormat(offset, 1, bracketColor(int(data.openBrackets.size()), lightTheme_));
        }
        data.brackets.append({offset, character, unmatched});
    }

    int highlightCpp(const QString &text, const QColor &stringColor, const QColor &commentColor,
                     BracketBlockData &data) {
        int state = lexicalState(previousBlockState());
        if (state == CppLineComment) {
            setFormat(0, int(text.size()), commentColor);
            return text.endsWith(QLatin1Char('\\')) ? CppLineComment : Code;
        }
        static const QRegularExpression includeHeader(
            QStringLiteral("^\\s*#\\s*include\\s*(<[^>]+>)"));
        static const QRegularExpression rawOpening(QStringLiteral(R"raw(R"([^ ()\\\t\r\n]{0,16})\()raw"));
        static const QRegularExpression number(QStringLiteral(R"(\G[0-9](?:[eEpP][+-]|[A-Za-z_0-9.]|'[A-Za-z_0-9])*)"));
        const auto header = customCpp_ ? includeHeader.match(text) : QRegularExpressionMatch();
        int i = 0;
        while (i < text.size()) {
            if (state == CppBlockComment) {
                const int start = i;
                const int end = static_cast<int>(text.indexOf(QStringLiteral("*/"), i));
                if (end < 0) {
                    setFormat(start, static_cast<int>(text.size()) - start, commentColor);
                    break;
                }
                i = end + 2;
                setFormat(start, i - start, commentColor);
                state = Code;
            } else if (state == CppRawString) {
                const int start = i;
                const int end = int(text.indexOf(data.rawStringEnd, i));
                if (end < 0) {
                    setFormat(start, int(text.size()) - start, stringColor);
                    break;
                }
                i = end + int(data.rawStringEnd.size());
                setFormat(start, i - start, stringColor);
                data.rawStringEnd.clear();
                state = Code;
            } else if (const auto quote = quoteInState(state); !quote.isNull()) {
                const int start = i;
                state = scanQuotedText(text, i, quote) ? continuedQuote(quote) : Code;
                setFormat(start, i - start, stringColor);
            } else if (header.hasMatch() && i == header.capturedStart(1)) {
                setFormat(i, static_cast<int>(header.capturedLength(1)), stringColor);
                i = static_cast<int>(header.capturedEnd(1));
            } else if (text.mid(i, 2) == QStringLiteral("//")) {
                setFormat(i, static_cast<int>(text.size()) - i, commentColor);
                return text.endsWith(QLatin1Char('\\')) ? CppLineComment : Code;
            } else if (text.mid(i, 2) == QStringLiteral("/*")) {
                const int start = i;
                const int end = static_cast<int>(text.indexOf(QStringLiteral("*/"), i + 2));
                if (end < 0) {
                    setFormat(start, static_cast<int>(text.size()) - start, commentColor);
                    return CppBlockComment;
                }
                i = end + 2;
                setFormat(start, i - start, commentColor);
            } else if (text.mid(i, 2) == QStringLiteral("R\"")) {
                const auto raw = rawOpening.match(text, i);
                if (raw.capturedStart() == i) {
                    data.rawStringEnd = QLatin1Char(')') + raw.captured(1) + QLatin1Char('"');
                    setFormat(i, int(raw.capturedLength()), stringColor);
                    i = int(raw.capturedEnd());
                    state = CppRawString;
                } else {
                    ++i;
                }
            } else if (text[i] >= QLatin1Char('0') && text[i] <= QLatin1Char('9') &&
                       (i == 0 || (!text[i - 1].isLetterOrNumber() && text[i - 1] != QLatin1Char('_')))) {
                // A digit separator in a numeric literal is not a character literal.
                i = qMax(i + 1, int(number.match(text, i).capturedEnd()));
            } else if (text[i] == QLatin1Char('"') || text[i] == QLatin1Char('\'')) {
                const int start = i;
                const QChar quote = text[i++];
                state = scanQuotedText(text, i, quote) ? continuedQuote(quote) : Code;
                setFormat(start, i - start, stringColor);
            } else {
                highlightBracket(text[i], i, data);
                ++i;
            }
        }
        return text.isEmpty() && !quoteInState(state).isNull() ? Code : state;
    }

    struct Rule {
        QRegularExpression expression;
        QTextCharFormat format;
    };

    QVector<Rule> rules_;
    bool lightTheme_ = false;
    bool rulesDirty_ = true;
    bool colouredCommands_ = true;
    QColor commandInk_ = QColor("#dce4ef");
    bool python_ = false, nxc_ = false, customCpp_ = false, basic_ = false;
    QJsonArray pythonCommands_;
    QRegularExpression aliases_;
    QSet<QString> catalogModules_, importedModules_;
    QRegularExpression libraryReferences_;
    QTimer importRefresh_;

    QColor commandColour(const QColor &category) const {
        return colouredCommands_ ? CommandCatalog::displayColor(category, lightTheme_) : commandInk_;
    }

    void updateLibraryReferences() {
        auto names = (catalogModules_ | importedModules_).values();
        std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) {
            return a.size() > b.size();
        });
        for (auto &name : names) name = QRegularExpression::escape(name);
        libraryReferences_ = names.isEmpty() ? QRegularExpression() : QRegularExpression(
            QStringLiteral(R"((?<![\p{L}\p{N}_.])(?:%1)(?=[ \t]*\.))").arg(names.join(QLatin1Char('|'))));
    }

    void refreshImportedModules() {
        if (!python_) return;
        QSet<QString> names;
        for (auto block = document()->begin(); block.isValid(); block = block.next()) {
            const auto code = pythonLine(block.text(), block.previous().userState()).code;
            auto statements = pythonImportStatement().globalMatch(code);
            while (statements.hasNext()) {
                const auto statement = statements.next();
                auto imports = pythonImportItem().globalMatch(statement.captured(2));
                while (imports.hasNext()) {
                    const auto item = imports.next();
                    const auto module = item.captured(1);
                    const auto alias = item.captured(2);
                    if (alias.isEmpty()) {
                        names.insert(module);
                        names.insert(module.section(QLatin1Char('.'), 0, 0));
                    } else {
                        names.insert(alias);
                    }
                }
            }
        }
        if (importedModules_ == names) return;
        importedModules_ = std::move(names);
        updateLibraryReferences();
        rehighlight();
    }

    void highlightLibraries(const QString &text) {
        const auto ink = syntaxColor("#9cafc9", "#4a5f7a", lightTheme_);
        if (!libraryReferences_.pattern().isEmpty()) {
            auto references = libraryReferences_.globalMatch(text);
            while (references.hasNext()) {
                const auto match = references.next();
                setFormat(int(match.capturedStart()), int(match.capturedLength()), ink);
            }
        }
        auto statements = pythonImportStatement().globalMatch(text);
        while (statements.hasNext()) {
            const auto match = statements.next();
            if (match.capturedStart(1) >= 0) {
                setFormat(int(match.capturedStart(1)), int(match.capturedLength(1)), ink);
                continue;
            }
            auto names = pythonImportItem().globalMatch(match.captured(2));
            while (names.hasNext()) {
                const auto name = names.next();
                const int offset = int(match.capturedStart(2));
                setFormat(offset + int(name.capturedStart(1)), int(name.capturedLength(1)), ink);
                if (name.capturedStart(2) >= 0)
                    setFormat(offset + int(name.capturedStart(2)), int(name.capturedLength(2)), ink);
            }
        }
    }

    int highlightPython(const QString &text, const QColor &stringColor, const QColor &commentColor,
                        BracketBlockData &data) {
        int state = lexicalState(previousBlockState());
        int i = 0;
        while (i < text.size()) {
            const int start = i;
            if (state == PythonTripleSingle || state == PythonTripleDouble) {
                const QString delimiter(state == PythonTripleSingle ? "'''" : "\"\"\"");
                while (i < text.size()) {
                    if (text[i] == QLatin1Char('\\')) { i += 2; continue; }
                    if (text.mid(i, 3) == delimiter) {
                        i += 3;
                        state = Code;
                        break;
                    }
                    ++i;
                }
                setFormat(start, qMin(i, int(text.size())) - start, stringColor);
            } else if (const auto quote = quoteInState(state); !quote.isNull()) {
                state = scanQuotedText(text, i, quote) ? continuedQuote(quote) : Code;
                setFormat(start, i - start, stringColor);
            } else if (text[i] == QLatin1Char('#')) {
                setFormat(i, int(text.size()) - i, commentColor);
                break;
            } else if (text[i] == QLatin1Char('\'') || text[i] == QLatin1Char('"')) {
                const QChar quote = text[i];
                const QString delimiter(3, quote);
                if (text.mid(i, 3) == delimiter) {
                    state = quote == QLatin1Char('\'') ? PythonTripleSingle : PythonTripleDouble;
                    i += 3;
                    setFormat(start, 3, stringColor);
                    // The next iteration consumes the rest of this triple string.
                } else {
                    ++i;
                    state = scanQuotedText(text, i, quote) ? continuedQuote(quote) : Code;
                    setFormat(start, i - start, stringColor);
                }
            } else {
                highlightBracket(text[i], i, data);
                ++i;
            }
        }
        return text.isEmpty() && !quoteInState(state).isNull() ? Code : state;
    }

    void highlightIndentation(const QString &text) {
        // Imported tabs and ordinary spaces use the same four-column levels.
        for (const auto &span : indentationSpans(text)) {
            auto whitespace = format(span.start);
            whitespace.setBackground(indentationColor(span.level, lightTheme_));
            setFormat(span.start, span.length, whitespace);
        }
    }

    void add(const QString &expression, const QColor &color,
             QRegularExpression::PatternOptions options = QRegularExpression::NoPatternOption) {
        QTextCharFormat format;
        format.setForeground(color);
        rules_.append({QRegularExpression(expression, options), format});
    }
};

CommandInfo commandForWord(const QString &word) {
    auto command = CommandCatalog::find(word);
    if (command.isValid())
        return command;
    for (const auto &entry : CommandCatalog::all())
        if (entry.id.section(QLatin1Char('.'), 0, 0) == word ||
            entry.id.section(QLatin1Char('.'), 0, 0).endsWith(QStringLiteral("::") + word))
            return entry;
    return {};
}

CommandInfo commandInfo(const QJsonObject &value) {
    CommandInfo result;result.id=pythonCommandName(value);
    result.title=value.value("title").toString(value.value("label").toString(result.id));
    result.signature=pythonCommandSignature(value);result.description=value.value("description").toString();
    result.category=value.value("category").toString();result.color=CommandCatalog::categoryColor(result.category);return result;
}
CommandInfo pythonCommandForWord(const QString &word, const QJsonArray &commands) {
    for (const auto &entry : commands) {
        const auto value = entry.toObject();
        const auto id = pythonCommandName(value);
        if (id != word) continue;
        return commandInfo(value);
    }
    return {};
}

QIcon completionIcon(const CommandInfo &command, bool coloured, const QColor &ink) {
    // Thousands of API rows share a category icon. Qt owns this bounded GUI
    // cache and clears its pixmaps before the application is destroyed.
    const auto category = command.subtype.isEmpty() ? command.category : command.subtype;
    const auto key = QStringLiteral("RoboMost/completionIcon/20/") + category + QLatin1Char('|')
                     + (coloured ? QStringLiteral("colour") : ink.name(QColor::HexArgb));
    QPixmap pixmap;
    if (QPixmapCache::find(key, &pixmap)) return QIcon(pixmap);
    const auto icon = CommandCatalog::icon(command);
    if (coloured) {
        pixmap = icon.pixmap(20, 20);
    } else {
        auto image = icon.pixmap(20, 20).toImage().convertToFormat(QImage::Format_ARGB32);
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const auto alpha = image.pixelColor(x, y).alpha();
                auto pixel = ink;
                pixel.setAlpha(alpha);
                image.setPixelColor(x, y, pixel);
            }
        pixmap = QPixmap::fromImage(image);
    }
    QPixmapCache::insert(key, pixmap);
    return QIcon(pixmap);
}

QStandardItemModel *completionModel(QObject *parent, const QStringList &aliases, bool lightTheme,
                                   const QJsonArray *pythonCommands = nullptr, bool nxc = false,
                                   bool colouredCommands = true, bool customCpp = false, bool basic = false) {
    auto *model = new QStandardItemModel(parent);
    QStringList words;
    if (pythonCommands) {
        words = QStringLiteral("False None True and as assert async await break case class continue def del "
                               "elif else except finally for from global if import in is lambda match "
                               "nonlocal not or pass raise return try while with yield abs all any bool "
                               "dict enumerate float input int len list max min print range reversed round "
                               "set sorted str sum tuple zip").split(QLatin1Char(' '));
        for (const auto &entry : *pythonCommands) {
            const auto command = entry.toObject();
            const auto id = pythonCommandName(command);
            if (id.isEmpty() || pythonCommandSignature(command).isEmpty()) continue;
            words.append(id);
            if (id.contains(QLatin1Char('.'))) words.append(id.section(QLatin1Char('.'), 0, 0));
        }
    } else {
        words = CommandCatalog::completionWords();
        words.append({QStringLiteral("return"),
                  QStringLiteral("while"),
                  QStringLiteral("if"),
                  QStringLiteral("else"),
                  QStringLiteral("for"),
                  QStringLiteral("int"),
                  QStringLiteral("double"),
                  QStringLiteral("void"),
                  QStringLiteral("bool"),
                  QStringLiteral("class"),
                  QStringLiteral("struct"),
                  QStringLiteral("const"),
                  QStringLiteral("auto"),
                  QStringLiteral("true"),
                  QStringLiteral("false"),
                  QStringLiteral("RGB"),
                  QStringLiteral("RawReflection"),
                  QStringLiteral("HSV"),
                  QStringLiteral("GyroReading"),
                  QStringLiteral("IRBeacon"),
                  QStringLiteral("Task"),
                  QStringLiteral("ColorSensorMode"),
                  QStringLiteral("SensorPort"),
                  QStringLiteral("MotorPort"),
                  QStringLiteral("ScreenFont"),
                  QStringLiteral("ScreenIcon"),
                  QStringLiteral("ScreenSize")});
    }
    if (customCpp) {
        words = QStringLiteral("alignas alignof auto bool break case catch char class const constexpr continue "
                               "default delete do double else enum extern false float for if inline int long "
                               "namespace new nullptr operator private protected public return short signed sizeof "
                               "static struct switch template this throw true try typedef typename union unsigned "
                               "using virtual void volatile while byte word String uint8_t uint16_t uint32_t").split(QLatin1Char(' '));
        if (pythonCommands) for (const auto &entry : *pythonCommands) {
            const auto id = pythonCommandName(entry.toObject());
            if (!id.isEmpty()) words.append(id);
        }
    }
    if(nxc) { words.removeAll("def"); words.removeAll("import"); words.removeAll("True"); words.removeAll("False"); words.removeAll("None");
        const QSet<QString> nxcWords{"task","repeat","until","while","for","if","else","return","int","float","string","bool","byte","char","long","const","mutex","true","false","start","stop","switch","case","break","continue","void","OUT_A","OUT_B","OUT_C","OUT_AB","OUT_AC","OUT_BC","OUT_ABC","IN_1","IN_2","IN_3","IN_4","BTNLEFT","BTNRIGHT","BTNCENTER","BTNEXIT"};
        words=QStringList(nxcWords.begin(),nxcWords.end());for(const auto &v:*pythonCommands){const auto c=v.toObject();words.append(c.value("name").toString(c.value("id").toString()));}
    }
    if (basic) {
        words = BasicKeywords.split(' ');
        for (const auto &command : *pythonCommands) words.append(pythonCommandName(command.toObject()));
    }
    words.append(aliases);
    words.removeDuplicates();
    words.sort(Qt::CaseInsensitive);
    QHash<QString,CommandInfo> lookup;
    if(pythonCommands)for(const auto &entry:*pythonCommands){const auto value=entry.toObject();lookup.insert(pythonCommandName(value),commandInfo(value));}
    for (const auto &word : words) {
        const auto command = pythonCommands ? lookup.value(word) : commandForWord(word);
        auto *item =
            new QStandardItem(command.isValid() ? word + QStringLiteral("  — ") + command.title : word);
        item->setData(word, Qt::UserRole);
        if (command.isValid()) {
            const auto ink = syntaxColor("#ececf0", "#20312d", lightTheme);
            item->setIcon(completionIcon(command, colouredCommands, ink));
            item->setForeground(colouredCommands ? CommandCatalog::displayColor(command.color, lightTheme) : ink);
            item->setToolTip(command.signature + QLatin1Char('\n') + command.description);
        } else {
            item->setForeground(aliases.contains(word) ? syntaxColor("#f0ce80", "#875e0e", lightTheme)
                                                       : syntaxColor("#c6b0e8", "#8250a8", lightTheme));
            if (aliases.contains(word))
                item->setToolTip(studio::Localization::text("Имя порта из настроек проекта"));
        }
        model->appendRow(item);
    }
    return model;
}

} // namespace

class CodeMinimap final : public QWidget {
  public:
    explicit CodeMinimap(CodeEditor *editor) : QWidget(editor), editor_(editor) {
        setObjectName(QStringLiteral("codeMinimap"));
        setAccessibleName(studio::Localization::text("Миникарта кода"));
        setCursor(Qt::PointingHandCursor);
    }

  protected:
    void paintEvent(QPaintEvent *event) override {
        QPainter painter(this);
        const auto palette = editor_->themePalette_;
        const auto base = palette.color(QPalette::Base);
        const auto textColor = palette.color(QPalette::Text);
        const auto background = blended(base, textColor, 0.035);
        painter.fillRect(event->rect(), background);
        painter.setPen(blended(base, textColor, 0.14));
        painter.drawRect(rect().adjusted(0, 0, -1, -1));

        const qreal step = lineStep();
        const QRectF visible(1, lineY(firstLine()), width() - 1, qMax(3.0, visibleLines() * step));
        const auto highlight = palette.color(QPalette::Highlight);
        painter.fillRect(visible, blended(background, highlight, 0.45));

        constexpr qreal characterWidth = 0.85;
        const int columnCount = qMax(0, int((width() - 2 * padding) / characterWidth));
        const auto document = editor_->document();
        const auto lineColor = blended(background, textColor, 0.56);
        for (qreal y = padding; y < height() - padding; y += qMax(1.0, step)) {
            const auto block = document->findBlockByNumber(int((y - padding) / step));
            if (!block.isValid()) break;
            const auto text = block.text();
            const int length = qMin(columnCount, int(text.size()));
            const auto drawSpan = [&](int start, int end, const QColor &color) {
                for (int column = start; column < end; ++column) {
                    if (!text.at(column).isSpace())
                        painter.fillRect(QRectF(padding + column * characterWidth, y, characterWidth, 1), color);
                }
            };
            drawSpan(0, length, lineColor);
            if (const auto *layout = block.layout()) {
                for (const auto &range : layout->formats()) {
                    if (range.format.hasProperty(QTextFormat::ForegroundBrush))
                        drawSpan(range.start, qMin(length, range.start + range.length),
                                 blended(background, range.format.foreground().color(), 0.72));
                }
            }
        }
        painter.setPen(blended(background, highlight, 0.8));
        painter.drawRect(visible.adjusted(0, 0, -1, -1));
    }

    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton) return;
        const int line = lineAt(pointerY(event));
        const int first = firstLine();
        const int visible = visibleLines();
        dragOffset_ = line >= first && line < first + visible ? line - first : visible / 2;
        scrollTo(line);
    }

    void mouseMoveEvent(QMouseEvent *event) override {
        if (event->buttons() & Qt::LeftButton)
            scrollTo(lineAt(pointerY(event)));
    }

  private:
    static constexpr int padding = 5;
    CodeEditor *editor_;
    int dragOffset_ = 0;

    static qreal pointerY(const QMouseEvent *event) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        return event->position().y();
#else
        return event->localPos().y();
#endif
    }
    qreal lineStep() const {
        return qMin(2.0, qreal(qMax(1, height() - 2 * padding)) / qMax(1, editor_->blockCount()));
    }
    qreal lineY(int line) const { return padding + line * lineStep(); }
    int lineAt(qreal y) const {
        return qBound(0, int((y - padding) / lineStep()), editor_->blockCount() - 1);
    }
    int firstLine() const { return qMax(0, editor_->firstVisibleBlock().blockNumber()); }
    int visibleLines() const {
        return qBound(1, editor_->verticalScrollBar()->pageStep(), editor_->blockCount() - firstLine());
    }
    void scrollTo(int line) {
        auto *scroll = editor_->verticalScrollBar();
        scroll->setValue(line - dragOffset_);
    }
};

class CodeSearchPanel final : public QWidget {
  public:
    explicit CodeSearchPanel(CodeEditor *editor) : QWidget(editor), editor_(editor) {
        setObjectName(QStringLiteral("codeSearchPanel"));
        setFont(QApplication::font());
        setAutoFillBackground(true);
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(6, 4, 6, 4);
        layout->setSpacing(4);
        auto *findRow = new QHBoxLayout;
        layout->addLayout(findRow);
        query_ = makeField("codeSearchQuery", Localization::text("Поиск по коду"), this);
        findRow->addWidget(query_, 1);
        count_ = new QLabel(this);
        count_->setObjectName(QStringLiteral("codeSearchCount"));
        findRow->addWidget(count_);
        previous_ = makeToolButton(findRow, QStringLiteral("↑"), Localization::text("Предыдущее совпадение (Shift+F3)"));
        next_ = makeToolButton(findRow, QStringLiteral("↓"), Localization::text("Следующее совпадение (F3)"));
        caseSensitive_ = new QCheckBox(Localization::text("С учётом регистра"), this);
        wholeWords_ = new QCheckBox(Localization::text("Слово целиком"), this);
        caseSensitive_->setObjectName(QStringLiteral("codeSearchCaseSensitive"));
        wholeWords_->setObjectName(QStringLiteral("codeSearchWholeWords"));
        findRow->addWidget(caseSensitive_);
        findRow->addWidget(wholeWords_);
        replaceToggle_ = makeToolButton(findRow, QStringLiteral("±"), Localization::text("Режим замены (Ctrl+H)"));
        replaceToggle_->setCheckable(true);
        auto *close = makeToolButton(findRow, QStringLiteral("×"), Localization::text("Закрыть поиск (Esc)"));

        replaceRow_ = new QWidget(this);
        layout->addWidget(replaceRow_);
        auto *replaceLayout = new QHBoxLayout(replaceRow_);
        replaceLayout->setContentsMargins(0, 0, 0, 0);
        replacement_ = makeField("codeSearchReplacement", Localization::text("Заменить на"), replaceRow_);
        replaceLayout->addWidget(replacement_, 1);
        replace_ = new QPushButton(Localization::text("Заменить"), replaceRow_);
        replace_->setObjectName(QStringLiteral("codeSearchReplace"));
        replace_->setAutoDefault(false);
        replaceLayout->addWidget(replace_);
        replaceAll_ = new QPushButton(Localization::text("Заменить всё"), replaceRow_);
        replaceAll_->setObjectName(QStringLiteral("codeSearchReplaceAll"));
        replaceAll_->setAutoDefault(false);
        replaceLayout->addWidget(replaceAll_);
        replaceRow_->hide();
        hide();

        const auto refreshQuery = [this] {
            refreshMatches();
            selectMatchFrom(editor_->textCursor().selectionStart());
            editor_->highlightSelections();
        };
        connect(query_, &QLineEdit::textChanged, this, refreshQuery);
        connect(caseSensitive_, &QCheckBox::toggled, this, refreshQuery);
        connect(wholeWords_, &QCheckBox::toggled, this, refreshQuery);
        connect(previous_, &QToolButton::clicked, this, [this] { navigate(true); });
        connect(next_, &QToolButton::clicked, this, [this] { navigate(false); });
        connect(replace_, &QPushButton::clicked, this, &CodeSearchPanel::replaceCurrent);
        connect(replaceAll_, &QPushButton::clicked, this, &CodeSearchPanel::replaceEveryMatch);
        connect(close, &QToolButton::clicked, this, &CodeSearchPanel::dismiss);
        connect(replaceToggle_, &QToolButton::toggled, this, [this](bool visible) {
            replaceRow_->setVisible(visible);
            editor_->updateGutterWidth();
        });
        auto *escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
        escape->setContext(Qt::WidgetWithChildrenShortcut);
        connect(escape, &QShortcut::activated, this, &CodeSearchPanel::dismiss);
        query_->installEventFilter(this);
        replacement_->installEventFilter(this);
    }

    void open(bool replace) {
        const auto selected = editor_->textCursor().selectedText();
        const bool seedQuery = (isHidden() || activeIndex() < 0) && !selected.trimmed().isEmpty()
            && !selected.contains(QChar::ParagraphSeparator) && !selected.contains(QChar::LineSeparator);
        show();
        const bool editable = !editor_->isReadOnly();
        replaceToggle_->setVisible(editable);
        replaceToggle_->setChecked(editable && replace);
        editor_->updateGutterWidth();
        if (seedQuery) query_->setText(selected);
        refreshMatches();
        if (activeIndex() < 0) selectMatchFrom(editor_->textCursor().selectionStart());
        auto *field = editable && replace && !query_->text().isEmpty() ? replacement_ : query_;
        field->setFocus(Qt::ShortcutFocusReason);
        field->selectAll();
        editor_->highlightSelections();
    }

    void dismiss() {
        hide();
        editor_->updateGutterWidth();
        editor_->setFocus(Qt::ShortcutFocusReason);
        editor_->refreshOccurrences();
    }

    void navigate(bool backward) {
        if (matchesDirty_) refreshMatches();
        if (matches_.isEmpty()) return;
        const auto cursor = editor_->textCursor();
        const auto active = activeIndex();
        if (active >= 0) {
            const auto step = backward ? matches_.size() - 1 : 1;
            selectMatch((active + step) % matches_.size());
        } else if (backward) {
            const auto index = firstMatchAtOrAfter(cursor.selectionStart());
            selectMatch(index > 0 ? index - 1 : matches_.size() - 1);
        } else {
            selectMatchFrom(cursor.selectionEnd());
        }
    }

    void refreshMatches() {
        matches_ = matchingText(editor_->document(), query_->text(), caseSensitive_->isChecked(), wholeWords_->isChecked());
        matchesDirty_ = false;
        updateCount();
    }

    void invalidateMatches() {
        matches_.clear();
        matchesDirty_ = true;
    }

    void updateResults() {
        if (matchesDirty_) refreshMatches();
        else updateCount();
    }

    void updateCount() {
        const auto active = activeIndex();
        count_->setText(query_->text().isEmpty() ? QString()
                        : matches_.isEmpty() ? Localization::text("Совпадений нет")
                        : active < 0 ? Localization::text("Найдено %1").arg(matches_.size())
                        : Localization::text("%1 из %2").arg(active + 1).arg(matches_.size()));
        previous_->setEnabled(!matches_.isEmpty());
        next_->setEnabled(!matches_.isEmpty());
        replace_->setEnabled(!matches_.isEmpty() && !editor_->isReadOnly());
        replaceAll_->setEnabled(replace_->isEnabled());
    }

    const QList<TextRange> &matches() const { return matches_; }

  protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (event->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
                if (watched == query_) navigate(key->modifiers().testFlag(Qt::ShiftModifier));
                else replaceCurrent();
                return true;
            }
        }
        return QWidget::eventFilter(watched, event);
    }

  private:
    CodeEditor *editor_;
    QLineEdit *query_, *replacement_;
    QLabel *count_;
    QCheckBox *caseSensitive_, *wholeWords_;
    QToolButton *previous_, *next_, *replaceToggle_;
    QWidget *replaceRow_;
    QPushButton *replace_, *replaceAll_;
    QList<TextRange> matches_;
    bool matchesDirty_ = true;

    static QLineEdit *makeField(const char *name, const QString &label, QWidget *parent) {
        auto *field = new QLineEdit(parent);
        field->setObjectName(QLatin1String(name));
        field->setPlaceholderText(label);
        field->setAccessibleName(label);
        field->setMinimumWidth(80);
        return field;
    }

    QToolButton *makeToolButton(QHBoxLayout *layout, const QString &text, const QString &label) {
        auto *button = new QToolButton(this);
        button->setText(text);
        button->setToolTip(label);
        button->setAccessibleName(label);
        layout->addWidget(button);
        return button;
    }

    qsizetype firstMatchAtOrAfter(int position) const {
        const auto first = std::lower_bound(matches_.cbegin(), matches_.cend(), position,
            [](const TextRange &match, int at) { return match.first < at; });
        return first - matches_.cbegin();
    }

    qsizetype activeIndex() const {
        const auto cursor = editor_->textCursor();
        if (!cursor.hasSelection()) return -1;
        const auto index = firstMatchAtOrAfter(cursor.selectionStart());
        if (index >= matches_.size()) return -1;
        const auto &match = matches_[index];
        return match.first == cursor.selectionStart() && match.second == cursor.selectionEnd()
            ? index : -1;
    }

    void selectMatch(qsizetype index) {
        editor_->setTextCursor(cursorForRange(editor_->document(), matches_[index]));
        editor_->ensureCursorVisible();
        updateCount();
    }

    void selectMatchFrom(int position) {
        if (matches_.isEmpty()) return;
        const auto index = firstMatchAtOrAfter(position);
        selectMatch(index < matches_.size() ? index : 0);
    }

    void replaceCurrent() {
        if (editor_->isReadOnly()) return;
        if (matchesDirty_) refreshMatches();
        const auto index = activeIndex();
        if (index < 0) {
            navigate(false);
            return;
        }
        auto cursor = cursorForRange(editor_->document(), matches_[index]);
        cursor.insertText(replacement_->text());
        editor_->setTextCursor(cursor);
        refreshMatches();
        selectMatchFrom(cursor.position());
        editor_->highlightSelections();
    }

    void replaceEveryMatch() {
        if (editor_->isReadOnly()) return;
        if (matchesDirty_) refreshMatches();
        if (matches_.isEmpty()) return;
        const auto originalMatches = matches_;
        const auto replacement = replacement_->text();
        auto edit = editor_->textCursor();
        edit.beginEditBlock();
        for (auto match = originalMatches.crbegin(); match != originalMatches.crend(); ++match) {
            auto cursor = cursorForRange(editor_->document(), *match);
            cursor.insertText(replacement);
        }
        edit.endEditBlock();
        refreshMatches();
        editor_->highlightSelections();
    }
};

CodeEditor::CodeEditor(QWidget *parent) : QPlainTextEdit(parent) {
    setObjectName(QStringLiteral("cppEditor"));
    setLineWrapMode(QPlainTextEdit::NoWrap);
    static const QFont codeFont = [] {
        QFont font(QStringLiteral("Consolas"));
        if (QFontInfo(font).family().compare(font.family(), Qt::CaseInsensitive) != 0) {
            const int id = QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/JetBrainsMonoNL-Regular.ttf"));
            const auto family = QFontDatabase::applicationFontFamilies(id).value(0);
            font = family.isEmpty() ? QFontDatabase::systemFont(QFontDatabase::FixedFont) : QFont(family);
        }
        return font;
    }();
    setFont(codeFont);
    applyPreferredFontSize();
    lightTheme_ = CommandCatalog::isLightTheme();
    colouredCommands_ = QSettings().value("commands/coloured", true).toBool();
    gutter_ = new Gutter(this);
    minimap_ = new CodeMinimap(this);
    highlighter_ = new CppHighlighter(document(), lightTheme_);
    completer_ = new QCompleter(completionModel(this, portAliases_, lightTheme_, nullptr, false, colouredCommands_), this);
    baseCompletionModel_=completer_->model();
    completer_->setCompletionRole(Qt::UserRole);
    completer_->setModelSorting(QCompleter::CaseInsensitivelySortedModel);
    completer_->setWidget(this);
    completer_->setCompletionMode(QCompleter::PopupCompletion);
    completer_->setCaseSensitivity(Qt::CaseInsensitive);
    connect(completer_, QOverload<const QString &>::of(&QCompleter::activated), this,
            &CodeEditor::insertCompletion);
    connect(this, &QPlainTextEdit::blockCountChanged, this, &CodeEditor::updateGutterWidth);
    connect(this, &QPlainTextEdit::updateRequest, this, &CodeEditor::updateGutter);
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, &CodeEditor::highlightSelections);
    signatureRefresh_ = new QTimer(this);
    signatureRefresh_->setSingleShot(true);
    connect(signatureRefresh_, &QTimer::timeout, this, &CodeEditor::updateSignatureHelp);
    const auto refreshSignature = [this] { signatureRefresh_->start(); };
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, refreshSignature);
    connect(this, &QPlainTextEdit::textChanged, this, refreshSignature);
    connect(this, &QPlainTextEdit::selectionChanged, this, refreshSignature);
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, refreshSignature);
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, refreshSignature);
    completer_->popup()->installEventFilter(this);
    occurrenceRefresh_ = new QTimer(this);
    occurrenceRefresh_->setSingleShot(true);
    // Refresh overlays after Qt finishes editing and syntax highlighting the document.
    connect(occurrenceRefresh_, &QTimer::timeout, this, &CodeEditor::refreshOccurrences);
    connect(this, &QPlainTextEdit::selectionChanged, this, [this] {
        highlightedOccurrences_.clear();
        occurrenceRefresh_->start();
    });
    connect(document(), &QTextDocument::contentsChange, this, [this](int, int removed, int added) {
        if (!removed && !added) return;
        highlightedOccurrences_.clear();
        if (searchPanel_) searchPanel_->invalidateMatches();
        if ((searchPanel_ && !searchPanel_->isHidden()) || textCursor().hasSelection())
            occurrenceRefresh_->start();
    });
    const auto editorShortcut = [this](const QKeySequence &key) {
        auto *shortcut = new QShortcut(key, this);
        shortcut->setContext(Qt::WidgetWithChildrenShortcut);
        return shortcut;
    };
    connect(editorShortcut(QKeySequence(Qt::CTRL | Qt::Key_H)), &QShortcut::activated,
            this, [this] { openSearch(true); });
    const auto navigateSearch = [this](bool backward) {
        if (!searchPanel_ || searchPanel_->isHidden()) openSearch();
        searchPanel_->navigate(backward);
    };
    connect(editorShortcut(QKeySequence(Qt::Key_F3)), &QShortcut::activated,
            this, [navigateSearch] { navigateSearch(false); });
    connect(editorShortcut(QKeySequence(Qt::SHIFT | Qt::Key_F3)), &QShortcut::activated,
            this, [navigateSearch] { navigateSearch(true); });
    pythonDiagnosticsTimer_ = new QTimer(this);
    pythonDiagnosticsTimer_->setSingleShot(true);
    pythonDiagnosticsTimer_->setInterval(350);
    connect(pythonDiagnosticsTimer_, &QTimer::timeout, this, [this] {
        if (language_ == "basic") {
            setPythonDiagnostics(pythonDiagnosticsRevision_,StudentSymbols::basic(pythonDiagnosticSource_,portAliases_));
            return;
        }
        if (pythonDiagnosticSource_.trimmed().isEmpty())
            return;
        if(language_=="cpp"){
            emit pythonDiagnosticsRequested(pythonDiagnosticsRevision_, pythonDiagnosticSource_, {});
            return;
        }
        QStringList commands;
        for (const auto &entry : pythonCommands_) {
            const auto command = entry.toObject();
            if (pythonCommandSignature(command).contains(QLatin1Char('(')))
                commands.append(pythonCommandName(command));
        }
        emit pythonDiagnosticsRequested(pythonDiagnosticsRevision_, pythonDiagnosticSource_, commands);
    });
    connect(this,&CodeEditor::deviceConfigurationChanged,this,[this]{
        if(language_=="cpp")schedulePythonDiagnostics();
    });
    connect(document(), &QTextDocument::contentsChanged, this, [this] {
        // Compiler diagnostics describe one source revision. Keep them through
        // palette/format changes, and discard them as soon as that text changes.
        if (!diagnostics_.isEmpty() && toPlainText() != diagnosticSource_)
            clearDiagnostics();
        if ((language_ == "python" || language_ == "cpp" || language_=="basic") && toPlainText() != pythonDiagnosticSource_)
            schedulePythonDiagnostics();
    });
    qApp->installEventFilter(this);
    applyTheme();
    updateGutterWidth();
    highlightSelections();
}

int CodeEditor::preferredFontSize() {
    return qBound(minimumFontSize, QSettings().value("editor/fontSize", 11).toInt(), maximumFontSize);
}

void CodeEditor::setPreferredFontSize(int points) {
    const int size = qBound(minimumFontSize, points, maximumFontSize);
    QSettings().setValue("editor/fontSize", size);
    qApp->setProperty("studioCodeFontSize", size);
}

void CodeEditor::applyPreferredFontSize() {
    auto scaled = font();
    scaled.setPointSize(preferredFontSize());
    setFont(scaled);
    document()->setDefaultFont(scaled);
    setTabStopDistance(fontMetrics().horizontalAdvance(QLatin1Char(' ')) * 4);
    if (gutter_ && minimap_) updateGutterWidth();
}

void CodeEditor::setLightTheme(bool lightTheme) {
    lightTheme_ = lightTheme;
    applyTheme();
}

bool CodeEditor::isLightTheme() const {
    return lightTheme_;
}

void CodeEditor::setColouredCommands(bool enabled) {
    if (colouredCommands_ == enabled) return;
    colouredCommands_ = enabled;
    applyTheme();
}

bool CodeEditor::colouredCommands() const { return colouredCommands_; }

void CodeEditor::setLanguage(const QString &language) {
    const auto kind = language.toLower();
    const auto next = QStringList{"python", "nxc", "basic"}.contains(kind) ? kind : QStringLiteral("cpp");
    if (language_ == next) return;
    language_ = next;
    if (language_ == QLatin1String("python") && !pythonCatalogLoaded_) {
        pythonCatalogLoaded_ = true;
        QStringList candidates{ApplicationPaths::dataDirectory() + "/resources/zmrobo/commands.json"};
#ifdef STUDIO_SOURCE_DIR
        candidates.append(QString::fromUtf8(STUDIO_SOURCE_DIR) + "/resources/zmrobo/commands.json");
#endif
        for (const auto &path : candidates) {
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)) continue;
            const auto document = QJsonDocument::fromJson(file.readAll());
            if (document.isArray()) { pythonCommands_ = document.array(); break; }
        }
    }
    refreshLanguage();
    schedulePythonDiagnostics();
}

QString CodeEditor::language() const { return language_; }

void CodeEditor::setPythonCommands(const QJsonArray &commands) {
    pythonCatalogLoaded_ = true;
    if (pythonCommands_ == commands) return;
    pythonCommands_ = commands;
    if (language_ == QLatin1String("python")) {
        refreshLanguage();
        schedulePythonDiagnostics();
    }
}

void CodeEditor::setBasicCommands(const QJsonArray &commands) {
    if (basicCommands_ == commands) return;
    basicCommands_ = commands;
    if (language_ == "basic") refreshLanguage();
}

void CodeEditor::setNXCCommands(const QJsonArray &commands) {
    if(nxcCommands_==commands)return;nxcCommands_=commands;
    if(language_==QLatin1String("nxc"))refreshLanguage();
}

void CodeEditor::setCppCommands(const QJsonArray &commands) {
    if (cppCatalogLoaded_ && cppCommands_ == commands) return;
    cppCatalogLoaded_ = true;
    cppCommands_ = commands;
    cppLookup_.clear();cppOwners_.clear();cppInstances_.clear();cppInstanceRevision_=-1;
    QHash<QString,int> aliasUses;
    for(const auto &entry:commands){const auto command=entry.toObject();
        for(const auto &alias:command.value("completionAliases").toArray())aliasUses[alias.toString()]++;
    }
    for(const auto &entry:commands){const auto command=entry.toObject();
        auto name=pythonCommandName(command);name.replace("::",".");if(!name.isEmpty())cppLookup_.insert(name,command);
        const auto owner=command.value("ownerClass").toString();const auto member=command.value("memberName").toString();
        if(!owner.isEmpty()){cppOwners_.insert(owner);if(!member.isEmpty())cppLookup_.insert(owner+"."+member,command);}
        for(const auto &value:command.value("completionAliases").toArray()){auto alias=value.toString();const auto uses=aliasUses.value(alias);alias.replace("::",".");if(!alias.isEmpty()&&(alias.contains('.')||uses==1)&&!cppLookup_.contains(alias))cppLookup_.insert(alias,command);}
    }
    if (language_ == QLatin1String("cpp")) refreshLanguage();
}

QString CodeEditor::cppOwnerForObject(const QString &object) const {
    if(object.isEmpty())return {};
    if(cppOwners_.contains(object))return object;
    if(cppInstanceRevision_!=document()->revision()){
        cppInstances_.clear();cppInstanceRevision_=document()->revision();
        QString code=toPlainText();
        static const QRegularExpression literals(QStringLiteral(R"cppre(//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*')cppre"));
        code.replace(literals,QStringLiteral(" "));
        static const QRegularExpression declarations(QStringLiteral(R"cppre(\b([A-Za-z_]\w*(?:::\w+)*)\s*(?:<[^;{}\n]*>)?\s+[*&]?\s*([A-Za-z_]\w*)\s*(?=[({;=,\[]))cppre"));
        auto matches=declarations.globalMatch(code);
        while(matches.hasNext()){
            const auto match=matches.next();auto owner=match.captured(1);
            if(!cppOwners_.contains(owner))owner=owner.section("::",-1);
            if(cppOwners_.contains(owner))cppInstances_.insert(match.captured(2),owner);
        }
    }
    return cppInstances_.value(object);
}

QJsonObject CodeEditor::cppCommandForWord(const QString &word) const {
    if(word.isEmpty())return {};
    QString canonical=word;canonical.replace("::",".");canonical.replace("->",".");
    if(canonical.contains('.')){
        const auto object=canonical.section('.',0,-2),member=canonical.section('.',-1);
        const auto owner=cppOwnerForObject(object);
        if(!owner.isEmpty())return cppLookup_.value(owner+"."+member);
    }
    return cppLookup_.value(canonical);
}

QJsonObject CodeEditor::commandAt(const QPoint &position) const {
    if(language_!="cpp"||!cppCatalogLoaded_)return {};
    const auto cursor=cursorForPosition(position);const int at=cursor.positionInBlock();
    static const QRegularExpression qualified(QStringLiteral(R"cppre([A-Za-z_]\w*(?:(?:\.|::|->)[A-Za-z_]\w*)*)cppre"));
    auto matches=qualified.globalMatch(cursor.block().text());
    while(matches.hasNext()){
        const auto match=matches.next();
        if(at>=match.capturedStart()&&at<=match.capturedEnd())return cppCommandForWord(match.captured());
    }
    return {};
}

void CodeEditor::refreshLanguage() {
    completer_->popup()->hide();
    signatureIndex_.clear();
    signatureRefresh_->start();
    auto *previous = completer_->model();
    auto *previousBase=baseCompletionModel_;
    const bool python = language_ == QLatin1String("python");
    const bool nxc=language_==QLatin1String("nxc");
    const bool basic = language_ == "basic";
    const bool customCpp = !python && !nxc && !basic && cppCatalogLoaded_;
    const auto &commands = basic ? basicCommands_ : nxc ? nxcCommands_ : customCpp ? cppCommands_ : pythonCommands_;
    completer_->setModel(completionModel(this, portAliases_, lightTheme_, (python || nxc || basic || customCpp) ? &commands : nullptr, nxc, colouredCommands_, customCpp, basic));
    baseCompletionModel_=completer_->model();cppCompletionOwner_.clear();
    if(previous&&previous!=previousBase)previous->deleteLater();
    if(previousBase)previousBase->deleteLater();else if(previous)previous->deleteLater();
    static_cast<CppHighlighter *>(highlighter_)->setLanguage(python, commands, nxc, customCpp, basic);
    static_cast<CppHighlighter *>(highlighter_)->setAliases(portAliases_);
    // A newly built completion model must use this editor's actual palette,
    // including its monochrome ink after a controller/language switch.
    applyTheme();
}

void CodeEditor::applyTheme() {
    if (applyingTheme_ || !gutter_ || !completer_)
        return;
    applyingTheme_ = true;
    QPalette colors = QApplication::palette();
    if ((colors.color(QPalette::Base).lightness() >= 128) != lightTheme_) {
        const QColor base(lightTheme_ ? "#e5e8df" : "#1b1b1f");
        const QColor foreground(lightTheme_ ? "#20312d" : "#ececf0");
        colors.setColor(QPalette::Base, base);
        colors.setColor(QPalette::Text, foreground);
        colors.setColor(QPalette::Window, base);
        colors.setColor(QPalette::WindowText, foreground);
        colors.setColor(QPalette::Button, base);
        colors.setColor(QPalette::ButtonText, foreground);
        colors.setColor(QPalette::Highlight, QColor(lightTheme_ ? "#cfdbcf" : "#30493b"));
        colors.setColor(QPalette::HighlightedText, foreground);
    }
    const QColor base = colors.color(QPalette::Base), foreground = colors.color(QPalette::Text);
    colors.setColor(QPalette::AlternateBase, blended(base, foreground, 0.06));
    themePalette_ = colors;
    gutter_->setPalette(colors);
    setStyleSheet(QStringLiteral("QPlainTextEdit { background:%1; color:%2; border:0; "
                                 "selection-background-color:%3; selection-color:%4; "
                                 "alternate-background-color:%5; padding:8px 4px; }")
                      .arg(base.name(), foreground.name(), colors.color(QPalette::Highlight).name(),
                           colors.color(QPalette::HighlightedText).name(),
                           colors.color(QPalette::AlternateBase).name()));
    setPalette(colors);
    auto *popup = completer_->popup();
    popup->setPalette(colors);
    popup->setStyleSheet(QStringLiteral("QListView { background:%1; color:%2; border:1px solid %3; "
                                        "selection-background-color:%4; selection-color:%5; padding:4px; }")
                             .arg(base.name(), foreground.name(), blended(base, foreground, 0.3).name(),
                                  colors.color(QPalette::Highlight).name(),
                                  colors.color(QPalette::HighlightedText).name()));
    QList<QAbstractItemModel*> models{completer_->model()};if(baseCompletionModel_&&baseCompletionModel_!=completer_->model())models.append(baseCompletionModel_);
    for(auto *model:models)for (int row = 0; row < model->rowCount(); ++row) {
        const auto index = model->index(row, 0);
        const QString word = index.data(Qt::UserRole).toString();
        const auto command = language_=="cpp"&&cppCatalogLoaded_?commandInfo(cppCommandForWord(word)):
            language_!="cpp"?pythonCommandForWord(word,language_ == "basic" ? basicCommands_ : language_ == "nxc" ? nxcCommands_ : pythonCommands_):commandForWord(word);
        const QColor color = command.isValid() ? (colouredCommands_ ? CommandCatalog::displayColor(command.color, lightTheme_) : foreground)
                             : portAliases_.contains(word) ? syntaxColor("#f0ce80", "#875e0e", lightTheme_)
                                                           : syntaxColor("#c6b0e8", "#8250a8", lightTheme_);
        model->setData(index, color, Qt::ForegroundRole);
        if (command.isValid())
            model->setData(index, completionIcon(command, colouredCommands_, foreground), Qt::DecorationRole);
    }
    static_cast<CppHighlighter *>(highlighter_)->setCommandColours(colouredCommands_, foreground);
    static_cast<CppHighlighter *>(highlighter_)->setLightTheme(lightTheme_);
    applyingTheme_ = false;
    highlightSelections();
    viewport()->update();
    minimap_->update();
}

void CodeEditor::setPortAliases(const QStringList &aliases) {
    QStringList clean;
    static const QRegularExpression asciiIdentifier(QStringLiteral("^[A-Za-z_][A-Za-z_0-9]*$"));
    static const QRegularExpression pythonIdentifier(QStringLiteral("^[\\p{L}_][\\p{L}\\p{N}\\p{M}_]*$"));
    const auto &identifier = language_ == QLatin1String("python") ? pythonIdentifier : asciiIdentifier;
    for (const auto &alias : aliases)
        if (identifier.match(alias).hasMatch() && !clean.contains(alias))
            clean.append(alias);
    clean.sort(Qt::CaseInsensitive);
    if (clean == portAliases_)
        return;
    portAliases_ = clean;
    refreshLanguage();
}

QStringList CodeEditor::portAliases() const {
    return portAliases_;
}

QString CodeEditor::source() const {
    const auto text = toPlainText();
    const auto extension = language_ == QLatin1String("python") ? QStringLiteral(".py") : QStringLiteral(".cpp");
    return programDevices_.isEmpty() ? text : ProgramDevices::writeText(text, extension, programDevices_);
}

void CodeEditor::setSource(const QString &text) {
    auto visibleSource = text;
    programDevices_ = {};
    if (language_ == QLatin1String("python")) {
        programDevices_ = ProgramDevices::takePythonRecord(visibleSource);
    } else if (language_ == QLatin1String("c") || language_ == QLatin1String("cpp")) {
        programDevices_ = ProgramDevices::takeZmNativeRecord(visibleSource);
    }
    if (language_ == QLatin1String("cpp") && programDevices_.isEmpty()) {
        programDevices_ = ProgramDevices::takeVexCppRecord(visibleSource);
        const auto generated = VexIQ::generatedDeclarations(visibleSource, false);
        if (generated.hasMatch()) visibleSource.remove(generated.capturedStart(), generated.capturedLength());
    }
    setPlainText(visibleSource);
    markSaved();
    clearDiagnostics();
}

void CodeEditor::setDeviceConfiguration(const QJsonObject &configuration) {
    const auto devices = ProgramDevices::extract(configuration);
    if (programDevices_ == devices) return;
    programDevices_ = devices;
    emit deviceConfigurationChanged();
}

bool CodeEditor::isModified() const {
    return document()->isModified() || programDevices_ != savedProgramDevices_;
}

void CodeEditor::markSaved() {
    savedProgramDevices_ = programDevices_;
    document()->setModified(false);
}

void CodeEditor::goToLine(int line) {
    const auto block = document()->findBlockByNumber(qBound(0, line - 1, blockCount() - 1));
    setTextCursor(QTextCursor(block));
    centerCursor();
    setFocus();
}

void CodeEditor::setDiagnostic(int line, const QString &message) {
    if (line < 1)
        return;
    diagnostics_[line] = message;
    diagnosticSource_ = toPlainText();
    gutter_->update();
    highlightSelections();
}

void CodeEditor::clearDiagnostics() {
    if (!diagnostics_.isEmpty())
        QToolTip::hideText();
    diagnostics_.clear();
    diagnosticSource_.clear();
    gutter_->update();
    highlightSelections();
}

void CodeEditor::schedulePythonDiagnostics() {
    ++pythonDiagnosticsRevision_;
    if (!pythonDiagnostics_.isEmpty()) {
        pythonDiagnostics_.clear();
        QToolTip::hideText();
        highlightSelections();
    }
    if (language_ == "python" || language_ == "cpp" || language_ == "basic") {
        pythonDiagnosticsTimer_->setInterval(language_=="cpp" ? 550 : 350);
        pythonDiagnosticSource_ = toPlainText();
        pythonDiagnosticsTimer_->start();
    } else {
        pythonDiagnosticSource_.clear();
        pythonDiagnosticsTimer_->stop();
    }
}

void CodeEditor::setPythonDiagnostics(quint64 revision, const QJsonArray &diagnostics) {
    if (revision != pythonDiagnosticsRevision_ || (language_ != "python" && language_ != "cpp" && language_ != "basic"))
        return;
    pythonDiagnostics_.clear();
    for (const auto &value : diagnostics) {
        const auto diagnostic = value.toObject();
        const int line = diagnostic.value("line").toInt();
        const auto block = document()->findBlockByNumber(line - 1);
        const auto message = diagnostic.value("message").toString();
        if (!block.isValid() || message.isEmpty())
            continue;
        const int start = qBound(0, diagnostic.value("start").toInt(), block.length() - 1);
        const int end = qBound(start, diagnostic.value("end").toInt(), block.length() - 1);
        pythonDiagnostics_.insert(line, {start, end, message, diagnostic["warning"].toBool()});
    }
    highlightSelections();
}

int CodeEditor::gutterWidth() const {
    int digits = 1;
    for (int n = qMax(1, blockCount()); n >= 10; n /= 10)
        ++digits;
    return 24 + fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits;
}

void CodeEditor::updateGutterWidth() {
    const int searchHeight = searchPanel_ && !searchPanel_->isHidden() ? searchPanel_->sizeHint().height() : 0;
    setViewportMargins(gutterWidth(), searchHeight, 0, 0);
    if (searchHeight > 0) {
        const auto area = contentsRect();
        searchPanel_->setGeometry(area.left(), area.top(), area.width(), searchHeight);
    }
    const auto area = viewport()->geometry();
    gutter_->setGeometry(area.left() - gutterWidth(), area.top(), gutterWidth(), area.height());
    constexpr int inset = 6;
    const bool fits = area.width() >= 140 && area.height() >= 70;
    if (showMinimap_ && fits) {
        const int width = qBound(68, area.width() / 6, 104);
        const int height = qMin(area.height() - 2 * inset, qBound(62, 2 * blockCount() + 10, 220));
        minimap_->setGeometry(area.right() + 1 - width - inset, area.top() + inset, width, height);
        minimap_->show();
        minimap_->raise();
    } else {
        minimap_->hide();
    }
}

void CodeEditor::setMinimapVisible(bool visible) {
    if (showMinimap_ == visible) return;
    showMinimap_ = visible;
    updateGutterWidth();
}

bool CodeEditor::minimapVisible() const {
    return showMinimap_;
}

void CodeEditor::openSearch(bool replace) {
    if (!searchPanel_) searchPanel_ = new CodeSearchPanel(this);
    completer_->popup()->hide();
    searchPanel_->open(replace);
}

void CodeEditor::updateGutter(const QRect &rect, int dy) {
    if (dy)
        gutter_->scroll(0, dy);
    else
        gutter_->update(0, rect.y(), gutter_->width(), rect.height());
    minimap_->update();
    if (rect.contains(viewport()->rect()))
        updateGutterWidth();
}

void CodeEditor::resizeEvent(QResizeEvent *event) {
    QPlainTextEdit::resizeEvent(event);
    if (gutter_ && minimap_)
        updateGutterWidth();
    if (signatureHelp_ && signatureHelp_->isVisible()) signatureRefresh_->start();
}

void CodeEditor::paintGutter(QPaintEvent *event) {
    QPainter painter(gutter_);
    const QColor base = themePalette_.color(QPalette::Base);
    const QColor foreground = themePalette_.color(QPalette::Text);
    const QColor background = themePalette_.color(QPalette::AlternateBase);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillRect(event->rect(), background);
    QTextBlock block = firstVisibleBlock();
    int number = block.blockNumber();
    int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
    while (block.isValid() && top <= event->rect().bottom()) {
        const int height = qRound(blockBoundingRect(block).height());
        if (block.isVisible() && top + height >= event->rect().top()) {
            const bool active = number == textCursor().blockNumber();
            painter.setPen(active ? foreground : blended(base, foreground, 0.62));
            painter.drawText(0, top, gutter_->width() - 9, fontMetrics().height(), Qt::AlignRight,
                             QString::number(number + 1));
            if (diagnostics_.contains(number + 1) || pythonDiagnostics_.contains(number + 1)) {
                painter.setBrush(syntaxColor("#ff8a95", "#a41d3c", lightTheme_));
                painter.setPen(Qt::NoPen);
                painter.drawEllipse(QPointF(8, top + fontMetrics().height() / 2.0), 4.0, 4.0);
            }
        }
        block = block.next();
        ++number;
        top += height;
    }
}

int CodeEditor::matchingBracket(int position) const {
    const auto *current = codeBracketAt(document(), position);
    if (!current || current->unmatchedClosing) return -1;
    const bool forward = openingBrackets.contains(current->character);
    const int direction = forward ? 1 : -1;
    int level = 1;
    for (auto block = document()->findBlock(position); block.isValid();
         block = forward ? block.next() : block.previous()) {
        const auto *data = bracketData(block);
        if (!data) continue;
        const int count = int(data->brackets.size());
        for (int i = forward ? 0 : count - 1; i >= 0 && i < count; i += direction) {
            const auto &bracket = data->brackets[i];
            const int at = block.position() + bracket.offset;
            if ((forward ? at <= position : at >= position) || bracket.unmatchedClosing) continue;
            if (openingBrackets.contains(bracket.character) == forward)
                ++level;
            else if (--level == 0)
                return at;
        }
    }
    return -1;
}

void CodeEditor::refreshOccurrences() {
    if (searchPanel_ && !searchPanel_->isHidden()) {
        searchPanel_->updateResults();
    } else {
        auto selected = textCursor().selectedText();
        if (selected.trimmed().isEmpty() || selected.contains(QChar::ParagraphSeparator) ||
            selected.contains(QChar::LineSeparator))
            selected.clear();
        highlightedOccurrences_ = matchingText(document(), selected, true);
    }
    highlightSelections();
}

void CodeEditor::highlightSelections() {
    QList<QTextEdit::ExtraSelection> selections;
    if (!isReadOnly()) {
        QTextEdit::ExtraSelection active;
        const bool customCpp = language_ == QLatin1String("cpp") && cppCatalogLoaded_;
        active.format.setBackground(
            customCpp
                ? blended(themePalette_.color(QPalette::Base), themePalette_.color(QPalette::Text), 0.055)
                : blended(themePalette_.color(QPalette::Base), themePalette_.color(QPalette::Highlight), 0.3));
        active.format.setProperty(QTextFormat::FullWidthSelection, true);
        active.cursor = textCursor();
        active.cursor.clearSelection();
        selections.append(active);
        // Full-width current-line highlighting wins over syntax backgrounds.
        // Restore its leading groups as selections so the active line keeps
        // the same indentation cues as the surrounding lines.
        const auto block = textCursor().block();
        for (const auto &span : indentationSpans(block.text())) {
            QTextEdit::ExtraSelection indentation;
            indentation.cursor = QTextCursor(block);
            indentation.cursor.setPosition(block.position() + span.start);
            indentation.cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor, span.length);
            indentation.format.setBackground(indentationColor(span.level, lightTheme_));
            selections.append(indentation);
        }
    }
    const auto appendOccurrences = [&](const QList<TextRange> &matches, const QColor &color) {
        const auto cursor = textCursor();
        for (const auto &range : matches) {
            if (range.first == cursor.selectionStart() && range.second == cursor.selectionEnd()) continue;
            QTextEdit::ExtraSelection occurrence;
            occurrence.cursor = cursorForRange(document(), range);
            occurrence.format.setBackground(color);
            selections.append(occurrence);
        }
    };
    if (searchPanel_ && !searchPanel_->isHidden()) {
        appendOccurrences(searchPanel_->matches(), syntaxColor("#594729", "#ffe39c", lightTheme_));
    } else {
        appendOccurrences(highlightedOccurrences_, syntaxColor("#344a66", "#c7e0fa", lightTheme_));
    }
    const auto appendDiagnostic = [&](int line, int start, int end, bool warning=false) {
        const auto block = document()->findBlockByNumber(line - 1);
        if (!block.isValid())
            return;
        QTextEdit::ExtraSelection diagnostic;
        diagnostic.cursor = QTextCursor(block);
        if (start < end) {
            diagnostic.cursor.setPosition(block.position() + start);
            diagnostic.cursor.setPosition(block.position() + end, QTextCursor::KeepAnchor);
        } else {
            diagnostic.cursor.select(QTextCursor::LineUnderCursor);
        }
        diagnostic.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
        const auto color = warning ? syntaxColor("#ffda62","#b78300",lightTheme_) : syntaxColor("#ff8a95", "#a41d3c", lightTheme_);
        diagnostic.format.setUnderlineColor(color);
        diagnostic.format.setBackground(blended(themePalette_.color(QPalette::Base), color, 0.19));
        selections.append(diagnostic);
    };
    for (auto i = diagnostics_.cbegin(); i != diagnostics_.cend(); ++i)
        appendDiagnostic(i.key(), 0, 0);
    for (auto i = pythonDiagnostics_.cbegin(); i != pythonDiagnostics_.cend(); ++i)
        appendDiagnostic(i.key(), i.value().start, i.value().end, i.value().warning);
    int position = textCursor().position();
    if (codeBracketAt(document(), position - 1))
        --position;
    if (codeBracketAt(document(), position)) {
        const int match = matchingBracket(position);
        for (const int at : {position, match}) {
            if (at < 0)
                continue;
            QTextEdit::ExtraSelection bracket;
            bracket.cursor = QTextCursor(document());
            bracket.cursor.setPosition(at);
            bracket.cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
            bracket.format.setBackground(match >= 0 ? syntaxColor("#2c615c", "#bce6dc", lightTheme_)
                                                    : syntaxColor("#793d4d", "#f8d5dd", lightTheme_));
            selections.append(bracket);
        }
    }
    setExtraSelections(selections);
    gutter_->update();
}

QString CodeEditor::completionPrefix() const {
    const auto cursor = textCursor();
    const QString before = cursor.block().text().left(cursor.positionInBlock());
    static const QRegularExpression name(
        QStringLiteral("(?:[A-Za-z_][A-Za-z_0-9]*::)*(?:[A-Za-z_][A-Za-z_0-9]*)?$"));
    if (language_ == QLatin1String("python") || (language_ == QLatin1String("cpp") && cppCatalogLoaded_)) {
        static const QRegularExpression pythonName(
            QStringLiteral("[\\p{L}_][\\p{L}\\p{N}\\p{M}_]*(?:\\.[\\p{L}_][\\p{L}\\p{N}\\p{M}_]*)*\\.?$"));
        return pythonName.match(before).captured();
    }
    return name.match(before).captured();
}

void CodeEditor::insertCompletion(const QString &completion) {
    auto cursor = textCursor();
    const int length = completionPrefix().size();
    cursor.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, length);
    cursor.insertText(completion);
    setTextCursor(cursor);
}

void CodeEditor::showCompletion(bool explicitRequest) {
    if (language_ == QLatin1String("python")) {
        const auto cursor = textCursor();
        const auto line = pythonLine(cursor.block().text().left(cursor.positionInBlock()),
                                     cursor.block().previous().userState());
        if (line.inString || line.inComment) { completer_->popup()->hide(); return; }
    }
    const QString prefix = completionPrefix();
    if(language_=="python" && (explicitRequest || prefix.size()>=2)) {
        auto *model=qobject_cast<QStandardItemModel *>(baseCompletionModel_);
        if(model) {
            while(model->rowCount() && model->item(model->rowCount()-1)->data(Qt::UserRole+77).toBool())
                model->removeRow(model->rowCount()-1);
            if(!prefix.contains('.')){
                QStringList lines;
                for(auto block=document()->begin();block.isValid();block=block.next())
                    lines.append(pythonLine(block.text(),block.previous().userState()).code);
                for(const auto &sym:StudentSymbols::python(lines,textCursor().blockNumber())){
                    if(!sym.startsWith(prefix, Qt::CaseInsensitive)||!model->findItems(sym).isEmpty())continue;
                    auto *item=new QStandardItem(sym);
                    item->setData(sym,Qt::UserRole);item->setData(true,Qt::UserRole+77);
                    model->appendRow(item);
                }
            }
        }
    }
    if(language_=="cpp"&&cppCatalogLoaded_){
        const auto object=prefix.contains('.')?prefix.section('.',0,-2):QString();
        const auto owner=cppOwnerForObject(object);
        const auto key=owner.isEmpty()?QString():object+'|'+owner;
        if(key!=cppCompletionOwner_){
            auto *old=completer_->model();
            if(key.isEmpty())completer_->setModel(baseCompletionModel_);
            else{
                auto *model=new QStandardItemModel(this);QMap<QString,QJsonObject> members;
                for(const auto &value:cppCommands_){const auto record=value.toObject();if(record.value("ownerClass").toString()!=owner)continue;
                    const auto member=record.value("memberName").toString();if(!member.isEmpty())members.insert(object+"."+member,record);
                }
                QStringList names=members.keys();names.sort(Qt::CaseInsensitive);
                for(const auto &name:names){const auto record=members.value(name);auto *item=new QStandardItem(name);item->setData(name,Qt::UserRole);
                    const auto info=commandInfo(record);item->setToolTip(info.signature+"\n"+info.description);
                    item->setIcon(completionIcon(info,colouredCommands_,themePalette_.color(QPalette::Text)));item->setForeground(colouredCommands_?CommandCatalog::displayColor(info.color,lightTheme_):themePalette_.color(QPalette::Text));model->appendRow(item);}
                completer_->setModel(model);
            }
            if(old&&old!=baseCompletionModel_)old->deleteLater();
            cppCompletionOwner_=key;
        }
    }
    if (!explicitRequest && prefix.size() < 2) {
        completer_->popup()->hide();
        return;
    }
    completer_->setCompletionPrefix(prefix);
    auto *popup = completer_->popup();
    popup->setCurrentIndex(completer_->completionModel()->index(0, 0));
    const QRect caret = cursorRect();
    if (!viewport()->rect().intersects(caret)) {
        popup->hide();
        return;
    }
    // cursorRect() uses viewport coordinates, while QCompleter expects editor coordinates.
    QRect anchor(viewport()->mapTo(this, caret.topLeft()), caret.size());
    anchor.adjust(0, -3, 0, 3);
    const int desiredWidth = qMax(250, popup->sizeHintForColumn(0) +
                                      popup->verticalScrollBar()->sizeHint().width() + 10);
    anchor.setWidth(qMin(desiredWidth, viewport()->width()));
    const auto available = screen()->availableGeometry();
    const int roomAbove = mapToGlobal(anchor.topLeft()).y() - available.top();
    const int roomBelow = available.bottom() - mapToGlobal(anchor.bottomLeft()).y();
    const int rowHeight = qMax(fontMetrics().height(), popup->sizeHintForRow(0));
    const int visibleRows = (qMax(roomAbove, roomBelow) - 6) / rowHeight;
    completer_->setMaxVisibleItems(qBound(1, visibleRows, 6));
    completer_->complete(anchor);
}

signature::Index &CodeEditor::signatureIndex() {
    const int revision = document()->revision();
    if (!signatureIndex_ || signatureRevision_ != revision) {
        signatureIndex_ = QSharedPointer<signature::Index>::create(
            toPlainText(), language_ == QLatin1String("python"));
        signatureRevision_ = revision;
    }
    return *signatureIndex_;
}

signature::Variants CodeEditor::signaturesFor(const signature::Call &call) {
    const bool python = language_ == QLatin1String("python");
    const bool nxc = language_ == QLatin1String("nxc");
    const bool basic = language_ == "basic";
    signature::Variants variants;
    auto &index = signatureIndex();
    const auto targets = index.targets(call);
    for (const auto &target : targets) {
        variants = index.find(target);
        if (!variants.isEmpty()) break;
    }

    if (variants.isEmpty()) {
        // Project source tabs are already in memory, including unsaved edits.
        const QTabWidget *tabs = nullptr;
        for (auto *parent = parentWidget(); parent && !tabs; parent = parent->parentWidget())
            tabs = qobject_cast<QTabWidget *>(parent);
        for (int i = 0; tabs && i < tabs->count() && variants.isEmpty(); ++i) {
            auto *editor = qobject_cast<CodeEditor *>(tabs->widget(i));
            if (!editor || editor == this || editor->language() != language_) continue;
            for (auto target : targets) {
                if (python) {
                    auto file = editor->property("path").toString();
                    if (file.isEmpty()) file = tabs->tabText(i);
                    const auto module = QFileInfo(file).completeBaseName();
                    const auto prefix = module + QLatin1Char('.');
                    const int position = target.name.lastIndexOf(prefix);
                    if (position < 0 || (position > 0 && target.name.at(position - 1) != QLatin1Char('.')))
                        continue;
                    target.name.remove(0, position + prefix.size());
                }
                variants = editor->signatureIndex().find(target);
                if (!variants.isEmpty()) break;
            }
        }
    }

    if (variants.isEmpty()) {
        const auto appendCommand = [&](const QJsonObject &command) {
            signature::addVariant(variants, pythonCommandSignature(command), python);
            for (const auto &value : command.value("overloads").toArray())
                signature::addVariant(variants, value.toString(), python);
        };
        if (python || nxc || basic) {
            const auto &commands = basic ? basicCommands_ : python ? pythonCommands_ : nxcCommands_;
            for (const auto &value : commands) {
                const auto command = value.toObject();
                const auto name = pythonCommandName(command);
                if (std::any_of(targets.cbegin(), targets.cend(), [&](const signature::Target &target) {
                        return target.name.compare(name, basic ? Qt::CaseInsensitive : Qt::CaseSensitive) == 0;
                    }))
                    appendCommand(command);
            }
        } else if (cppCatalogLoaded_) {
            for (const auto &target : targets) appendCommand(cppCommandForWord(target.name));
            if (variants.isEmpty()) appendCommand(cppCommandForWord(call.name));
        } else {
            for (const auto &command : CommandCatalog::all()) {
                if (command.id == call.name || command.id.section(QLatin1Char('.'), 0, 0) == call.name)
                    signature::addVariant(variants, command.signature, false);
            }
        }
    }
    return variants;
}

void CodeEditor::updateSignatureHelp() {
    const auto hide = [this] { if (signatureHelp_) signatureHelp_->hide(); };
    const auto cursor = textCursor();
    if (!isVisible() || !hasFocus() || isReadOnly() || cursor.hasSelection()) {
        hide();
        return;
    }
    const auto caret = cursorRect();
    if (!viewport()->rect().intersects(caret)) {
        hide();
        return;
    }

    const bool python = language_ == QLatin1String("python");
    const auto calls = signatureIndex().callsAt(cursor.position());
    signature::Variants variants;
    signature::Call activeCall;
    for (const auto &call : calls) {
        variants = signaturesFor(call);
        if (!variants.isEmpty()) {
            activeCall = call;
            break;
        }
    }
    if (variants.isEmpty()) {
        hide();
        return;
    }

    static const QRegularExpression pythonParameter(QStringLiteral(R"(^\**([\p{L}_][\p{L}\p{N}_]*))"));
    QStringList lines;
    for (const auto &parameters : variants) {
        QStringList rendered;
        int position = 0;
        for (const auto &parameter : parameters) {
            const bool marker = python && (parameter == QStringLiteral("*") || parameter == QStringLiteral("/"));
            const bool variadic = python && parameter.startsWith(QLatin1Char('*')) && !marker;
            const bool active = !marker && (activeCall.keyword.isEmpty()
                ? (position == activeCall.argument || (variadic && position < activeCall.argument))
                : pythonParameter.match(parameter).captured(1) == activeCall.keyword);
            const auto escaped = parameter.simplified().toHtmlEscaped();
            rendered.append(active ? QStringLiteral("<b>%1</b>").arg(escaped) : escaped);
            if (!marker) ++position;
        }
        lines.append(activeCall.name.toHtmlEscaped() + QLatin1Char('(') + rendered.join(QStringLiteral(", ")) + QLatin1Char(')'));
        if (lines.size() == 5) break;
    }

    if (!signatureHelp_) {
        signatureHelp_ = new QLabel(viewport());
        signatureHelp_->setObjectName(QStringLiteral("editorSignatureHelp"));
        signatureHelp_->setAttribute(Qt::WA_TransparentForMouseEvents);
        signatureHelp_->setTextFormat(Qt::RichText);
        signatureHelp_->setWordWrap(true);
    }
    auto *hint = signatureHelp_;
    const auto background = themePalette_.color(QPalette::AlternateBase);
    const auto foreground = themePalette_.color(QPalette::Text);
    const auto style = QStringLiteral("QLabel { background:%1; color:%2; border:1px solid %3; padding:4px 8px; }")
        .arg(background.name(), foreground.name(), blended(background, foreground, 0.3).name());
    if (hint->styleSheet() != style) hint->setStyleSheet(style);
    hint->setFont(font());
    hint->setText(lines.join(QStringLiteral("<br>")));
    const auto area = viewport()->rect();
    const int width = qMin(hint->sizeHint().width(), area.width());
    const int height = hint->heightForWidth(width);
    const int x = qBound(0, caret.left(), qMax(0, area.width() - width));
    const QRect above(x, caret.top() - height - 4, width, height);
    const QRect below(x, caret.bottom() + 5, width, height);
    auto *popup = completer_->popup();
    const QRect completion(viewport()->mapFromGlobal(popup->mapToGlobal(QPoint())), popup->size());
    const auto fits = [&](const QRect &rect) {
        return area.contains(rect) && (!popup->isVisible() || !rect.intersects(completion));
    };
    const auto geometry = fits(above) ? above : fits(below) ? below : QRect();
    if (geometry.isEmpty()) {
        hide();
        return;
    }
    hint->setGeometry(geometry);
    hint->show();
    hint->raise();
}

namespace {
int indentationLength(const QString &s) {
    int n=0;
    while(n<s.size()&&(s.at(n)==' '||s.at(n)=='\t'))++n;
    return n;
}
struct BasicIndent {
    bool close=false,open=false;
};
BasicIndent basicIndent(const QString &text) {
    // Only the leading statement can change the nesting level. Ignore strings,
    // comments, identifiers such as ForEach and single-line conditions.
    static const QRegularExpression first(QStringLiteral(R"(^\s*(EndWhile|EndIf|EndSub|EndFor|ElseIf|Else|While|For|Sub|If)\b)"),
                                           QRegularExpression::CaseInsensitiveOption);
    const auto word=first.match(text).captured(1).toLower();
    if(word.isEmpty())return {};
    if(word.startsWith("end"))return {true,false};
    if(word=="else"||word=="elseif")return {true,true};
    if(word=="if"){
        QString code;
        bool quote=false;
        for(auto ch:text){
            if(ch=='"')quote=!quote;
            if(!quote&&ch=='\'')break;
            if(!quote)code+=ch;
            else code+=QLatin1Char('_');
        }
        if(!code.trimmed().endsWith("Then",Qt::CaseInsensitive))return {};
    }
    return {false,true};
}
struct BraceIndent {
    bool comment=false,continued=false;
    QChar quote;
    QString rawEnd;
    int line(const QString &text,int &level){
        const bool protect=!rawEnd.isEmpty()||!quote.isNull()||continued;
        const bool directive=continued||(!comment&&rawEnd.isEmpty()&&quote.isNull()&&text.trimmed().startsWith('#'));
        continued=directive&&text.endsWith('\\');
        if(directive)return -1;
        int target=level;
        bool leading=true;
        for(int i=0;i<text.size();++i){
            const auto c=text.at(i);
            const auto next=i+1<text.size()?text.at(i+1):QChar();
            if(!rawEnd.isEmpty()){
                if(text.mid(i,rawEnd.size())==rawEnd){i+=rawEnd.size()-1;rawEnd.clear();}
                continue;
            }
            if(comment){if(c=='*'&&next=='/'){comment=false;++i;}continue;}
            if(!quote.isNull()){
                if(c=='\\')++i;
                else if(c==quote)quote=QChar();
                continue;
            }
            if(c=='/'&&next=='/')break;
            if(c=='/'&&next=='*'){comment=true;++i;continue;}
            if(c.isSpace())continue;
            if(c=='}'){level=qMax(0,level-1);if(leading)target=level;continue;}
            leading=false;
            if(c=='R'&&next=='"'){
                const int start=text.indexOf('(',i+2);
                if(start>=i+2&&start<=i+18){rawEnd=')'+text.mid(i+2,start-i-2)+'"';i=start;continue;}
            }
            if(c=='"'||c=='\'')quote=c;
            else if(c=='{')++level;
        }
        if(!text.endsWith('\\'))quote=QChar();
        return protect?-1:target;
    }
};
}

void CodeEditor::formatIndentation() {
    if(isReadOnly()||language_=="python")return;
    int level=0;
    BraceIndent braces;
    auto selection=textCursor();
    QTextCursor edit(document());
    edit.beginEditBlock();
    for(auto line=document()->firstBlock();line.isValid();line=line.next()){
        const auto text=line.text();
        int target;
        if(language_=="basic"){
            const auto rule=basicIndent(text);
            if(rule.close)level=qMax(0,level-1);
            target=level;
            if(rule.open)++level;
        }else target=braces.line(text,level);
        if(target<0||text.trimmed().isEmpty())continue;
        const int length=indentationLength(text);
        const QString spaces(target*4,' ');
        if(text.left(length)==spaces)continue;
        edit.setPosition(line.position());
        edit.setPosition(line.position()+length,QTextCursor::KeepAnchor);
        edit.insertText(spaces);
    }
    edit.endEditBlock();
    setTextCursor(selection);
}

void CodeEditor::indentSelection(bool unindent) {
    auto cursor = textCursor();
    cursor.beginEditBlock();
    const int first = document()->findBlock(cursor.selectionStart()).blockNumber();
    int last = document()->findBlock(cursor.selectionEnd()).blockNumber();
    if (cursor.hasSelection() &&
        document()->findBlock(cursor.selectionEnd()).position() == cursor.selectionEnd())
        --last;
    if (!cursor.hasSelection() && !unindent) {
        cursor.insertText(QString(4 - cursor.positionInBlock() % 4, QLatin1Char(' ')));
    } else {
        for (int number = first; number <= qMax(first, last); ++number) {
            auto block = document()->findBlockByNumber(number);
            QTextCursor line(block);
            if (!unindent)
                line.insertText(QStringLiteral("    "));
            else {
                const QString text = block.text();
                int count = 0;
                if (text.startsWith(QLatin1Char('\t')))
                    count = 1;
                else
                    while (count < 4 && count < text.size() && text[count] == QLatin1Char(' '))
                        ++count;
                line.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor, count);
                line.removeSelectedText();
            }
        }
    }
    cursor.endEditBlock();
    setTextCursor(cursor);
}

void CodeEditor::toggleLineComments() {
    auto cursor = textCursor();
    const int first = document()->findBlock(cursor.selectionStart()).blockNumber();
    int last = document()->findBlock(cursor.selectionEnd()).blockNumber();
    if (cursor.hasSelection() &&
        document()->findBlock(cursor.selectionEnd()).position() == cursor.selectionEnd())
        --last;
    last = qMax(first, last);
    const auto marker = language_ == QLatin1String("python") ? QStringLiteral("#") : QStringLiteral("//");
    bool remove = true;
    for (int number = first; number <= last; ++number) {
        const QString text = document()->findBlockByNumber(number).text().trimmed();
        if (!text.isEmpty() && !text.startsWith(marker))
            remove = false;
    }
    cursor.beginEditBlock();
    for (int number = first; number <= last; ++number) {
        auto block = document()->findBlockByNumber(number);
        const QString text = block.text();
        int spaces = 0;
        while (spaces < text.size() && text[spaces].isSpace())
            ++spaces;
        if (spaces == text.size())
            continue;
        QTextCursor line(block);
        line.setPosition(block.position() + spaces);
        if (remove) {
            line.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor,
                              marker.size() + (text.mid(spaces + marker.size(), 1) == QLatin1String(" ") ? 1 : 0));
            line.removeSelectedText();
        } else
            line.insertText(marker + QLatin1Char(' '));
    }
    cursor.endEditBlock();
}

void CodeEditor::keyPressEvent(QKeyEvent *event) {
    if(!isReadOnly() && language_!="python" && event->key()==Qt::Key_I &&
       event->modifiers()==(Qt::ControlModifier|Qt::ShiftModifier)){
        formatIndentation();
        return;
    }
    if (event->matches(QKeySequence::Find)) {
        openSearch();
        event->accept();
        return;
    }
    const bool zoomIn = event->matches(QKeySequence::ZoomIn) ||
        (event->key() == Qt::Key_Equal && event->modifiers() == Qt::ControlModifier);
    if (zoomIn || event->matches(QKeySequence::ZoomOut)) {
        setPreferredFontSize(preferredFontSize() + (zoomIn ? 1 : -1));
        event->accept();
        return;
    }
    if (completer_->popup()->isVisible()) {
        if (event->key() == Qt::Key_Enter || event->key() == Qt::Key_Return ||
            event->key() == Qt::Key_Escape || event->key() == Qt::Key_Tab ||
            event->key() == Qt::Key_Backtab) {
            event->ignore();
            return;
        }
    }
    if (event->key() == Qt::Key_Escape && searchPanel_ && !searchPanel_->isHidden()) {
        searchPanel_->dismiss();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Escape && signatureHelp_ && signatureHelp_->isVisible()) {
        signatureRefresh_->stop();
        signatureHelp_->hide();
        event->accept();
        return;
    }
    if (event->key() == Qt::Key_Space && event->modifiers().testFlag(Qt::ControlModifier)) {
        showCompletion(true);
        return;
    }
    if (event->key() == Qt::Key_Slash && event->modifiers().testFlag(Qt::ControlModifier)) {
        toggleLineComments();
        return;
    }
    if (event->key() == Qt::Key_Tab || event->key() == Qt::Key_Backtab) {
        indentSelection(event->key() == Qt::Key_Backtab || event->modifiers().testFlag(Qt::ShiftModifier));
        return;
    }
    if (language_ == QLatin1String("python") && event->key() == Qt::Key_Backspace &&
        event->modifiers() == Qt::NoModifier && !textCursor().hasSelection()) {
        auto cursor = textCursor();
        const auto leading = cursor.block().text().left(cursor.positionInBlock());
        if (!leading.isEmpty() && leading.trimmed().isEmpty()) {
            const int count = leading.endsWith(QLatin1Char('\t')) ? 1 : (leading.size() - 1) % 4 + 1;
            cursor.movePosition(QTextCursor::PreviousCharacter, QTextCursor::KeepAnchor, count);
            cursor.removeSelectedText();
            setTextCursor(cursor);
            return;
        }
    }
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        auto cursor = textCursor();
        const QString before = cursor.block().text().left(cursor.positionInBlock());
        QString indentation;
        for (const QChar character : before) {
            if (!character.isSpace())
                break;
            indentation += character;
        }
        const bool python = language_ == QLatin1String("python");
        if(language_=="basic" && !isReadOnly() && !cursor.hasSelection()){
            const auto rule=basicIndent(before);
            cursor.beginEditBlock();
            if(rule.close){
                int level=0;
                for(auto line=document()->firstBlock();line.isValid() && line!=cursor.block();line=line.next()){
                    const auto prev=basicIndent(line.text());
                    if(prev.close)level=qMax(0,level-1);
                    if(prev.open)++level;
                }
                const auto expected=QString(qMax(0,level-1)*4,' ');
                if(expected!=indentation){
                    auto leading=cursor;
                    leading.setPosition(cursor.block().position());
                    leading.setPosition(cursor.block().position()+indentation.size(),QTextCursor::KeepAnchor);
                    leading.insertText(expected);
                    indentation=expected;
                }
            }
            if(rule.open)indentation+=QStringLiteral("    ");
            cursor.insertText('\n'+indentation);
            cursor.endEditBlock();
            setTextCursor(cursor);
            return;
        }
        const auto pyLine = pythonLine(before, cursor.block().previous().userState());
        const bool brace = python ? (!pyLine.inString &&
                                     (pyLine.code.trimmed().endsWith(QLatin1Char(':')) || pyLine.openBrackets > 0))
                                  : before.trimmed().endsWith(QLatin1Char('{'));
        const bool betweenBraces = !python && brace && document()->characterAt(cursor.position()) == QLatin1Char('}');
        cursor.beginEditBlock();
        cursor.insertText(QLatin1Char('\n') + indentation + (brace ? QStringLiteral("    ") : QString()));
        if (betweenBraces) {
            const int position = cursor.position();
            cursor.insertText(QLatin1Char('\n') + indentation);
            cursor.setPosition(position);
        }
        cursor.endEditBlock();
        setTextCursor(cursor);
        return;
    }
    const QString typed = event->text();
    auto cursor = textCursor();
    const bool control = event->modifiers().testFlag(Qt::ControlModifier);
    const bool alt = event->modifiers().testFlag(Qt::AltModifier);
    // AltGr can arrive as Ctrl+Alt on Windows while still producing a bracket.
    if (!isReadOnly() && typed.size() == 1 && control == alt) {
        const QString opening = language_ == QLatin1String("python") ? QStringLiteral("({[\"'") : QStringLiteral("({[\"");
        const QString closing = language_ == QLatin1String("python") ? QStringLiteral(")}]\"'") : QStringLiteral(")}]\"");
        const int pair = static_cast<int>(opening.indexOf(typed[0]));
        const QChar next = document()->characterAt(cursor.position());
        if (QStringLiteral(")}]").contains(typed[0]) && next == typed[0] && !cursor.hasSelection()) {
            completer_->popup()->hide();
            cursor.movePosition(QTextCursor::NextCharacter);
            setTextCursor(cursor);
            return;
        }
        if (pair >= 0 && (cursor.hasSelection() || next.isSpace() || next.isNull() ||
                          next == QChar::ParagraphSeparator || closing.contains(next))) {
            completer_->popup()->hide();
            const QString selected =
                cursor.selectedText().replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
            cursor.beginEditBlock();
            cursor.insertText(typed + selected + closing[pair]);
            cursor.movePosition(QTextCursor::PreviousCharacter);
            cursor.endEditBlock();
            setTextCursor(cursor);
            return;
        }
    }
    QPlainTextEdit::keyPressEvent(event);
    if (!typed.isEmpty() && (typed.back().isLetterOrNumber() || typed.back() == QLatin1Char('_')))
        showCompletion(false);
    else if (event->key() != Qt::Key_Backspace)
        completer_->popup()->hide();
}

void CodeEditor::wheelEvent(QWheelEvent *event) {
    const int delta = event->angleDelta().y();
    if (delta && event->modifiers() == Qt::ControlModifier) {
        setPreferredFontSize(preferredFontSize() + (delta > 0 ? 1 : -1));
        event->accept();
        return;
    }
    QPlainTextEdit::wheelEvent(event);
}

bool CodeEditor::event(QEvent *event) {
    if ((event->type() == QEvent::FocusOut || event->type() == QEvent::Hide) && signatureHelp_)
        signatureHelp_->hide();
    if (event->type() == QEvent::ToolTip) {
        const auto *help = static_cast<QHelpEvent *>(event);
        if (showHelpAt(viewport()->mapFrom(this, help->pos()), help->globalPos()))
            return true;
    }
    const bool handled = QPlainTextEdit::event(event);
    if (!applyingTheme_ &&
        (event->type() == QEvent::PaletteChange || event->type() == QEvent::ApplicationPaletteChange)) {
        lightTheme_ = CommandCatalog::isLightTheme();
        applyTheme();
    }
    return handled;
}

bool CodeEditor::eventFilter(QObject *watched, QEvent *event) {
    if (signatureRefresh_ && (event->type() == QEvent::Show || event->type() == QEvent::Hide) &&
        watched == completer_->popup())
        signatureRefresh_->start();
    if (watched == qApp && event->type() == QEvent::DynamicPropertyChange) {
        const auto *change = static_cast<QDynamicPropertyChangeEvent *>(event);
        if (change->propertyName() == "studioLightTheme")
            setLightTheme(CommandCatalog::isLightTheme());
        else if (change->propertyName() == "studioCodeFontSize")
            applyPreferredFontSize();
    }
    return QPlainTextEdit::eventFilter(watched, event);
}

void CodeEditor::contextMenuEvent(QContextMenuEvent *event) {
    auto *menu = createStandardContextMenu();
    menu->addSeparator();
    menu->addAction(Localization::text("Найти…"), this, [this] { openSearch(); });
    if (!isReadOnly())
        menu->addAction(Localization::text("Заменить…"), this, [this] { openSearch(true); });
    if(!isReadOnly()&&language_!="python"){
        auto *action=menu->addAction(Localization::text("Форматировать код"));
        action->setObjectName("formatCode");
        action->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+I")));
        connect(action,&QAction::triggered,this,&CodeEditor::formatIndentation);
    }
    const auto colors = themePalette_;
    menu->setPalette(colors);
    menu->setStyleSheet(
        QStringLiteral("QMenu { background:%1; color:%2; border:1px solid %3; }"
                       "QMenu::item:selected { background:%4; color:%5; }"
                       "QMenu::item:disabled { color:%6; }")
            .arg(colors.color(QPalette::Base).name(), colors.color(QPalette::Text).name(),
                 blended(colors.color(QPalette::Base), colors.color(QPalette::Text), 0.3).name(),
                 colors.color(QPalette::Highlight).name(), colors.color(QPalette::HighlightedText).name(),
                 blended(colors.color(QPalette::Base), colors.color(QPalette::Text), 0.5).name()));
    const auto command=commandAt(event->pos());
    if(!command.isEmpty()){
        auto *info=new QAction(studio::Localization::text("Информация о команде…"),menu);info->setObjectName("editorCommandInfo");
        menu->insertAction(menu->actions().isEmpty()?nullptr:menu->actions().first(),info);
        connect(info,&QAction::triggered,this,[this,command]{emit commandHelpRequested(command);});
    }
    menu->exec(event->globalPos());
    delete menu;
}

bool CodeEditor::viewportEvent(QEvent *event) {
    if (event->type() == QEvent::ToolTip) {
        const auto *help = static_cast<QHelpEvent *>(event);
        if (showHelpAt(help->pos(), help->globalPos()))
            return true;
    }
    return QPlainTextEdit::viewportEvent(event);
}

bool CodeEditor::showHelpAt(const QPoint &position, const QPoint &globalPosition) {
    auto cursor = cursorForPosition(position);
    const int line = cursor.blockNumber() + 1;
    if (diagnostics_.contains(line)) {
        QToolTip::showText(globalPosition, diagnostics_.value(line), this);
        return true;
    }
    const int column = cursor.positionInBlock();
    for (const auto &diagnostic : pythonDiagnostics_.values(line)) {
        if (column >= diagnostic.start && column <= diagnostic.end) {
            QToolTip::showText(globalPosition, diagnostic.message, this);
            return true;
        }
    }
    cursor.select(QTextCursor::WordUnderCursor);
    QString word = cursor.selectedText();
    if (language_ == QLatin1String("python") || (language_ == QLatin1String("cpp") && cppCatalogLoaded_)) {
        static const QRegularExpression qualified(QStringLiteral("[\\p{L}_][\\p{L}\\p{N}_]*(?:\\.[\\p{L}_][\\p{L}\\p{N}_]*)*"));
        const auto at = cursorForPosition(position).positionInBlock();
        auto matches = qualified.globalMatch(cursor.block().text());
        while (matches.hasNext()) {
            const auto match = matches.next();
            if (at >= match.capturedStart() && at <= match.capturedEnd()) { word = match.captured(); break; }
        }
    }
    const auto command = language_=="cpp"&&cppCatalogLoaded_?commandInfo(commandAt(position)):
        language_!="cpp"?pythonCommandForWord(word,language_ == "basic" ? basicCommands_ : language_ == "nxc" ? nxcCommands_ : pythonCommands_):commandForWord(word);
    if (!command.isValid())
        return false;
    const QString tooltip = QStringLiteral("<b style='color:%1'>%2</b><br><code>%3</code><br><br>%4")
                                .arg((colouredCommands_ ? CommandCatalog::displayColor(command.color, lightTheme_)
                                                       : themePalette_.color(QPalette::Text)).name(),
                                     command.title.toHtmlEscaped(), command.signature.toHtmlEscaped(),
                                     command.description.toHtmlEscaped());
    QToolTip::showText(globalPosition, tooltip, this);
    return true;
}

} // namespace studio
