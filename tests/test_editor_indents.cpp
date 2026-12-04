#include "editor/CodeEditor.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCheckBox>
#include <QCompleter>
#include <QDebug>
#include <QDir>
#include <QFontDatabase>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollBar>
#include <QSet>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextLayout>

namespace {
int checks = 0;

void check(bool condition, const char *description) {
    ++checks;
    if (!condition)
        qFatal("Editor indentation check failed: %s", description);
}

QTextCharFormat formatAt(const QTextBlock &block, int position) {
    for (const auto &range : block.layout()->formats())
        if (position >= range.start && position < range.start + range.length)
            return range.format;
    return {};
}

QColor backgroundAt(const QTextBlock &block, int position) {
    const auto brush = formatAt(block, position).background();
    return brush.style() == Qt::NoBrush ? QColor() : brush.color();
}

int diagnostics(const studio::CodeEditor &editor) {
    int count = 0;
    for (const auto &selection : editor.extraSelections())
        if (selection.format.underlineStyle() == QTextCharFormat::WaveUnderline)
            ++count;
    return count;
}

void key(studio::CodeEditor &editor, int code, const QString &text = QString()) {
    QKeyEvent press(QEvent::KeyPress, code, Qt::NoModifier, text);
    QApplication::sendEvent(&editor, &press);
}

void highlight(studio::CodeEditor &editor) {
    for (auto *highlighter : editor.findChildren<QSyntaxHighlighter *>())
        highlighter->rehighlight();
    QApplication::processEvents();
}

QTextBlock blockContaining(studio::CodeEditor &editor, const QString &text) {
    for (auto block = editor.document()->begin(); block.isValid(); block = block.next())
        if (block.text().contains(text))
            return block;
    return {};
}

bool completionContains(const QCompleter &completer, const QString &word) {
    for (int row = 0; row < completer.model()->rowCount(); ++row)
        if (completer.model()->index(row, 0).data(Qt::UserRole).toString() == word)
            return true;
    return false;
}

QColor foregroundAt(const studio::CodeEditor &editor, int position) {
    const auto block = editor.document()->findBlock(position);
    return formatAt(block, position - block.position()).foreground().color();
}

QSet<int> activeBrackets(const studio::CodeEditor &editor) {
    QSet<int> positions;
    for (const auto &selection : editor.extraSelections()) {
        const auto start = selection.cursor.selectionStart();
        if (selection.cursor.selectionEnd() == start + 1)
            positions.insert(start);
    }
    return positions;
}
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    studio::CodeEditor editor;
    editor.resize(1040, 680);
    auto font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    font.setPointSize(13);
    editor.setFont(font);
    editor.setTabStopDistance(editor.fontMetrics().horizontalAdvance(QLatin1Char(' ')) * 4);
    editor.show();
    const QString sample = QString::fromUtf8(R"CPP(int main()
{
    for (int lap = 0; lap < 3; ++lap) {
        if (lap % 2 == 0) {
            while (!ButtonPressed(Enter)) {
                SetMotorSpeed(B, 35);
                SetMotorSpeed(C, 35);
                Wait(10);
            }
        }
    }
                        ScreenText(0, 0, "Six indentation levels");
	if (ReadTouch(S4)) {
		StopAllMotors();
	}
 	 	Wait(5);
    // Comment syntax colors remain intact.
    const char *note = "    spaces inside strings stay uncolored";
    return 0;
}
)CPP");
    editor.setSource(sample);
    QVector<QColor> darkColors;
    for (bool light : {false, true}) {
        editor.setLightTheme(light);
        editor.moveCursor(QTextCursor::Start);
        highlight(editor);
        const auto nested = blockContaining(editor, "Six indentation levels");
        check(nested.isValid(), "deeply indented example is present");
        QSet<QRgb> colors;
        const QImage rendered = editor.viewport()->grab().toImage();
        for (int level = 0; level < 6; ++level) {
            const QColor background = backgroundAt(nested, level * 4);
            check(background.isValid() && background != editor.palette().color(QPalette::Base),
                  "each leading indentation group has a visible background");
            check(backgroundAt(nested, level * 4 + 3) == background,
                  "four spaces form one indentation group");
            colors.insert(background.rgba());
            if (light)
                check(background != darkColors[level], "light theme uses its own indentation colors");
            else
                darkColors.append(background);
            QTextCursor cursor(nested);
            cursor.setPosition(nested.position() + level * 4 + 2);
            const auto caret = editor.cursorRect(cursor);
            const QPoint pixel(caret.left() + editor.fontMetrics().horizontalAdvance(' ') / 2,
                               caret.center().y());
            check(rendered.rect().contains(pixel) && rendered.pixelColor(pixel) == background,
                  "indentation colors are painted in actual editor viewport");
        }
        check(colors.size() == 6, "nested indentation levels have distinct rainbow colors");
        check(!backgroundAt(nested, 24).isValid(), "rainbow stops at the first non-whitespace character");
        const auto tabs = blockContaining(editor, "StopAllMotors");
        check(backgroundAt(tabs, 0) == backgroundAt(nested, 0) &&
                  backgroundAt(tabs, 1) == backgroundAt(nested, 4),
              "tabs use the same visual indentation levels as spaces");
        const auto mixed = blockContaining(editor, "Wait(5)");
        check(backgroundAt(mixed, 0) == backgroundAt(mixed, 1) &&
                  backgroundAt(mixed, 2) == backgroundAt(mixed, 3) &&
                  backgroundAt(mixed, 0) != backgroundAt(mixed, 2),
              "mixed spaces and tabs follow four-column tab stops");
        const auto comment = blockContaining(editor, "Comment syntax");
        check(formatAt(comment, 4).foreground().style() != Qt::NoBrush &&
                  formatAt(comment, 4).foreground() == formatAt(comment, 7).foreground() &&
                  !backgroundAt(comment, 4).isValid(),
              "indentation preserves comment foreground formatting");
        const auto string = blockContaining(editor, "spaces inside strings");
        check(!backgroundAt(string, string.text().indexOf("    spaces")).isValid(),
              "spaces inside string literals are not indentation");
        QTextCursor active(nested);
        active.movePosition(QTextCursor::EndOfBlock);
        editor.setTextCursor(active);
        QApplication::processEvents();
        QTextCursor firstIndent(nested);
        firstIndent.movePosition(QTextCursor::NextCharacter, QTextCursor::MoveAnchor, 2);
        const auto activeIndent = editor.cursorRect(firstIndent);
        const QPoint activePixel(activeIndent.left() + editor.fontMetrics().horizontalAdvance(' ') / 2,
                                 activeIndent.center().y());
        check(editor.viewport()->grab().toImage().pixelColor(activePixel) == backgroundAt(nested, 0),
              "active-line highlight preserves indentation rainbow");
        editor.moveCursor(QTextCursor::Start);
        check(editor.source() == sample && !editor.isModified(),
              "rainbow and theme changes preserve source and saved state");
        if (argc > 1) {
            QDir directory(QString::fromLocal8Bit(argv[1]));
            check(directory.mkpath("."), "screenshot directory is available");
            check(editor.grab().save(
                      directory.filePath(light ? "editor-indents-light.png" : "editor-indents-dark.png")),
                  "actual themed editor screenshot saves");
        }
    }

    const QString broken = "int main()\n{\n    broken();\n    return 0;\n}\n";
    editor.setSource(broken);
    editor.setDiagnostic(3, "Unknown command: broken");
    editor.setDiagnostic(4, "Another error from the same compiler run");
    check(diagnostics(editor) == 2, "compiler diagnostics are visibly marked");
    editor.goToLine(3);
    check(diagnostics(editor) == 2, "cursor movement preserves current compiler diagnostics");
    editor.setLightTheme(false);
    highlight(editor);
    check(diagnostics(editor) == 2, "theme and syntax rehighlight preserve current diagnostics");
    editor.setPortAliases({"driveLeft"});
    highlight(editor);
    check(diagnostics(editor) == 2, "completion and alias refresh preserve current diagnostics");
    auto cursor = editor.textCursor();
    cursor.movePosition(QTextCursor::EndOfBlock);
    editor.setTextCursor(cursor);
    key(editor, Qt::Key_Backspace);
    check(editor.source() != broken && diagnostics(editor) == 0,
          "editing erroneous source clears stale compiler markings");
    editor.undo();
    check(editor.source() == broken && diagnostics(editor) == 0,
          "undo restores edited source without resurrecting stale diagnostics");
    editor.setDiagnostic(3, "Unknown command: broken");
    cursor = editor.textCursor();
    cursor.setPosition(editor.source().indexOf("broken"));
    cursor.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor, 6);
    cursor.insertText("Wait");
    check(diagnostics(editor) == 0, "paste or programmatic replacement also clears stale diagnostics");

    editor.setSource("int main() {}");
    cursor = editor.textCursor();
    cursor.setPosition(editor.source().indexOf('}'));
    editor.setTextCursor(cursor);
    key(editor, Qt::Key_Return, "\n");
    check(editor.source() == "int main() {\n    \n}", "newline still creates an indented brace block");
    editor.undo();
    check(editor.source() == "int main() {}", "automatic indentation remains one undo operation");
    auto *completer = editor.findChild<QCompleter *>();
    check(completer && completionContains(*completer, "SetMotorSpeed") &&
              completionContains(*completer, "driveLeft"),
          "command and configured alias completion remain available");

    const QString cppBrackets = QString::fromUtf8(R"CPP({
auto x = a([
    1'000, /* } ]
    ), ( */ "}", R"tag(
    )]"})tag",
    b(2)
]);
}
)CPP");
    editor.setSource(cppBrackets);
    highlight(editor);
    const int outerOpening = 0;
    const int outerClosing = int(cppBrackets.lastIndexOf('}'));
    const int arrayOpening = int(cppBrackets.indexOf('['));
    const int arrayClosing = int(cppBrackets.lastIndexOf(']'));
    const int stringBrace = int(cppBrackets.indexOf("\"}\"")) + 1;
    const int rawBracket = int(cppBrackets.indexOf(")]\"}")) + 1;
    for (bool light : {false, true}) {
        editor.setLightTheme(light);
        highlight(editor);
        check(foregroundAt(editor, outerOpening) == foregroundAt(editor, outerClosing) &&
                  foregroundAt(editor, arrayOpening) == foregroundAt(editor, arrayClosing) &&
                  foregroundAt(editor, outerOpening) != foregroundAt(editor, arrayOpening),
              "multiline bracket pairs share a color and nested levels differ in both themes");
        check(foregroundAt(editor, stringBrace) == foregroundAt(editor, stringBrace - 1) &&
                  foregroundAt(editor, rawBracket) == foregroundAt(editor, rawBracket + 1),
              "regular and raw C++ strings keep their syntax color at brackets");
    }
    auto placeCaret = [&](int position) {
        auto cursor = editor.textCursor();
        cursor.setPosition(position);
        editor.setTextCursor(cursor);
    };
    placeCaret(outerClosing + 1);
    check(activeBrackets(editor) == QSet<int>{outerOpening, outerClosing},
          "the active pair skips brackets inside strings and multiline comments");
    placeCaret(rawBracket);
    check(activeBrackets(editor).isEmpty(), "a bracket inside a raw string does not highlight a pair");
    const auto beforeEdit = foregroundAt(editor, arrayOpening);
    placeCaret(0);
    editor.insertPlainText("[");
    QApplication::processEvents();
    check(foregroundAt(editor, arrayOpening + 1) != beforeEdit,
          "an edit on an earlier line refreshes nesting colors without a full rehighlight");
    editor.undo();
    QApplication::processEvents();
    check(foregroundAt(editor, arrayOpening) == beforeEdit && editor.source() == cppBrackets,
          "undo restores text and bracket nesting colors");

    editor.setLanguage("python");
    const QString pythonBrackets = QString::fromUtf8(
        "values = [\n ('''(\n ]\n )''', # ]\n  3)\n]\n");
    editor.setSource(pythonBrackets);
    highlight(editor);
    const int pythonOpening = int(pythonBrackets.indexOf('['));
    const int pythonClosing = int(pythonBrackets.lastIndexOf(']'));
    const int tripleBracket = int(pythonBrackets.indexOf(']', pythonOpening + 1));
    check(foregroundAt(editor, pythonOpening) == foregroundAt(editor, pythonClosing) &&
              foregroundAt(editor, pythonOpening) != foregroundAt(editor, tripleBracket),
          "Python triple-quoted strings and comments do not change bracket nesting");
    placeCaret(pythonClosing);
    check(activeBrackets(editor) == QSet<int>{pythonOpening, pythonClosing},
          "matching Python brackets are highlighted across lines");

    auto *minimap = editor.findChild<QWidget *>("codeMinimap");
    const auto codeArea = editor.viewport()->geometry();
    check(minimap && minimap->isHidden(), "the full-width editor starts with its minimap closed");
    editor.setMinimapVisible(true);
    check(minimap->isVisible() && codeArea.contains(minimap->geometry()) && editor.viewport()->geometry() == codeArea,
          "the minimap overlays the upper right without reducing the code area");
    const auto pointer = [&](QEvent::Type type, int y, Qt::MouseButton button, Qt::MouseButtons buttons) {
        const QPoint pos(minimap->width() / 2, y);
        QMouseEvent event(type, QPointF(pos), minimap->mapToGlobal(pos), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(minimap, &event);
    };
    for (const auto &language : {QStringLiteral("cpp"), QStringLiteral("python"), QStringLiteral("nxc")}) {
        editor.setLanguage(language);
        const auto longSource = (language == "python" ? QStringLiteral("    print(123)\n")
                                                       : QStringLiteral("    int value = 123;\n")).repeated(650);
        editor.setSource(longSource);
        editor.moveCursor(QTextCursor::Start);
        highlight(editor);
        auto *scroll = editor.verticalScrollBar();
        scroll->setValue(0);
        const auto beforeClick = minimap->grab().toImage();
        pointer(QEvent::MouseButtonPress, minimap->height() / 2, Qt::LeftButton, Qt::LeftButton);
        const int clicked = scroll->value();
        check(clicked > 200 && clicked < 400, "clicking the minimap jumps to the corresponding region");
        check(minimap->grab().toImage() != beforeClick, "the minimap updates its visible range on navigation");
        pointer(QEvent::MouseMove, minimap->height() * 3 / 4, Qt::NoButton, Qt::LeftButton);
        pointer(QEvent::MouseButtonRelease, minimap->height() * 3 / 4, Qt::LeftButton, Qt::NoButton);
        check(scroll->value() > clicked + 100, "dragging the minimap scrolls further in the same direction");
        check(editor.source() == longSource && !editor.isModified() && editor.textCursor().position() == 0,
              "minimap navigation preserves source, caret and saved state");
    }
    editor.setMinimapVisible(false);
    check(minimap->isHidden(), "closing the minimap leaves the code visible");

    editor.setLanguage("cpp");
    const QString searchSource = QStringLiteral("lap LAP lapCount\nlap _lap lap3\n++ ++\n");
    editor.setSource(searchSource);
    auto selection = editor.textCursor();
    selection.setPosition(0);
    selection.setPosition(1, QTextCursor::KeepAnchor);
    editor.setTextCursor(selection);
    QApplication::processEvents();
    check(activeBrackets(editor) == QSet<int>{8, 17, 22, 26},
          "selecting one letter highlights its other exact occurrences throughout the document");
    selection.setPosition(3, QTextCursor::KeepAnchor);
    editor.setTextCursor(selection);
    QApplication::processEvents();
    const auto matchesOfLength = [&editor](int length) {
        QSet<int> starts;
        for (const auto &item : editor.extraSelections())
            if (item.cursor.selectionEnd() - item.cursor.selectionStart() == length)
                starts.insert(item.cursor.selectionStart());
        return starts;
    };
    check(matchesOfLength(3) == QSet<int>{8, 17, 22, 26}, "selected words also highlight exact repetitions");
    const auto codeViewport = editor.viewport()->geometry();
    QKeyEvent find(QEvent::KeyPress, Qt::Key_F, Qt::ControlModifier);
    QApplication::sendEvent(&editor, &find);
    auto *panel = editor.findChild<QWidget *>("codeSearchPanel");
    auto *query = editor.findChild<QLineEdit *>("codeSearchQuery");
    auto *count = editor.findChild<QLabel *>("codeSearchCount");
    auto *caseSensitive = editor.findChild<QCheckBox *>("codeSearchCaseSensitive");
    auto *wholeWords = editor.findChild<QCheckBox *>("codeSearchWholeWords");
    check(panel && panel->isVisible() && editor.viewport()->geometry().top() > codeViewport.top() &&
              query && query->text() == "lap" && count && count->text().endsWith('6'),
          "opening find uses the selected word and shows the total matches above the code");
    check(matchesOfLength(3) == QSet<int>{4, 8, 17, 22, 26}, "find highlights all matches including other lines");
    wholeWords->setChecked(true);
    check(count->text().endsWith('3') && matchesOfLength(3) == QSet<int>{4, 17},
          "whole-word find excludes adjacent letters, digits and underscores");
    caseSensitive->setChecked(true);
    check(count->text().endsWith('2') && matchesOfLength(3) == QSet<int>{17},
          "case-sensitive find excludes capitalization variants");
    const auto searchKey = [](QWidget *widget, int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QKeyEvent press(QEvent::KeyPress, key, modifiers);
        QApplication::sendEvent(widget, &press);
    };
    searchKey(query, Qt::Key_Return);
    check(editor.textCursor().selectionStart() == 17 && editor.source() == searchSource,
          "Enter moves to the next match without editing the document");
    searchKey(query, Qt::Key_F3);
    check(editor.textCursor().selectionStart() == 0, "F3 wraps to the first match");
    searchKey(query, Qt::Key_F3, Qt::ShiftModifier);
    check(editor.textCursor().selectionStart() == 17, "Shift+F3 wraps backwards");
    searchKey(query, Qt::Key_H, Qt::ControlModifier);
    auto *replacement = editor.findChild<QLineEdit *>("codeSearchReplacement");
    auto *replace = editor.findChild<QPushButton *>("codeSearchReplace");
    auto *replaceAll = editor.findChild<QPushButton *>("codeSearchReplaceAll");
    check(replacement && replacement->isVisible() && replace && replaceAll, "Ctrl+H opens replacement controls");
    replacement->setText("step");
    replace->click();
    check(editor.source().contains("\nstep _lap") && editor.textCursor().selectionStart() == 0,
          "replacing one match leaves other matches intact and advances the search");
    replaceAll->click();
    check(editor.source().startsWith("step LAP lapCount") && !replaceAll->isEnabled(),
          "replace all updates every filtered match and refreshes the total");
    editor.undo();
    editor.undo();
    check(editor.source() == searchSource, "each replacement can be undone");
    wholeWords->setChecked(false);
    query->setText("+");
    replacement->setText("++");
    replaceAll->click();
    check(editor.source().endsWith("++++ ++++\n"), "replace all handles adjacent literal matches in one pass");
    editor.undo();
    check(editor.source() == searchSource, "one undo restores the entire replace-all operation");
    searchKey(query, Qt::Key_Escape);
    check(panel->isHidden() && editor.viewport()->geometry() == codeViewport, "Esc closes the find bar");
    qInfo() << checks << "editor indentation checks passed";
}
