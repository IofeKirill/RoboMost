#include "editor/CodeEditor.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QCompleter>
#include <QDebug>
#include <QDir>
#include <QFontDatabase>
#include <QImage>
#include <QKeyEvent>
#include <QMouseEvent>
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
    {
        studio::CodeEditor basic;
        basic.setLanguage("basic");
        const QString original="Sub Move\nWhile 1\nIf x Then ' text\nFor i = 1 To 4\nx = \"Else\"\nEndFor\nElseIf y Then\nRem EndWhile\nElse\nx = 0\nEndIf\nEndWhile\nEndSub";
        const QString expected="Sub Move\n    While 1\n        If x Then ' text\n            For i = 1 To 4\n                x = \"Else\"\n            EndFor\n        ElseIf y Then\n            Rem EndWhile\n        Else\n            x = 0\n        EndIf\n    EndWhile\nEndSub";
        basic.setSource(original);
        basic.formatIndentation();
        check(basic.toPlainText()==expected,"BASIC nested indentation and literals");
        basic.formatIndentation();
        basic.undo();
        check(basic.toPlainText()==original,"format once, undo once");
        basic.setSource("For i = 1 To 9");
        basic.moveCursor(QTextCursor::End);
        key(basic,Qt::Key_Return);
        check(basic.toPlainText().endsWith("\n    "),"BASIC auto indent");
        basic.insertPlainText("EndFor");
        key(basic,Qt::Key_Return);
        check(basic.toPlainText().endsWith("\nEndFor\n"),"BASIC close outdent");
        basic.setLanguage("cpp");
        basic.setSource("task main() {\nwriteDebugStream(\"}\"); /* { */\nif(true) {\nrun();\n}\n}");
        basic.formatIndentation();
        check(basic.toPlainText().endsWith("\n    if(true) {\n        run();\n    }\n}"),"brace indentation ignores literal braces");
    }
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
    qInfo() << checks << "editor indentation checks passed";
}
