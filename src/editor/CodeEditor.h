#pragma once

#include <QMap>
#include <QHash>
#include <QSet>
#include <QJsonArray>
#include <QJsonObject>
#include <QPalette>
#include <QPlainTextEdit>
#include <QSharedPointer>
#include <QStringList>

class QCompleter;
class QContextMenuEvent;
class QPaintEvent;
class QResizeEvent;
class QKeyEvent;
class QLabel;
class QWheelEvent;
class QSyntaxHighlighter;
class QAbstractItemModel;
class QTimer;

namespace studio {

class CodeMinimap;
class CodeSearchPanel;
namespace signature {
class Index;
struct Call;
}

class CodeEditor : public QPlainTextEdit {
    Q_OBJECT
  public:
    explicit CodeEditor(QWidget *parent = nullptr);
    static int preferredFontSize();
    static void setPreferredFontSize(int points);
    static constexpr int minimumFontSize = 8;
    static constexpr int maximumFontSize = 32;
    QString source() const;
    void setSource(const QString &text);
    void formatIndentation();
    void setDeviceConfiguration(const QJsonObject &configuration);
    bool isModified() const;
    void markSaved();
    void goToLine(int line);
    void setDiagnostic(int line, const QString &message);
    void clearDiagnostics();
    void setPythonDiagnostics(quint64 revision, const QJsonArray &diagnostics);
    int gutterWidth() const;
    void paintGutter(QPaintEvent *event);
    void setPortAliases(const QStringList &aliases);
    QStringList portAliases() const;
    void setLightTheme(bool lightTheme);
    bool isLightTheme() const;
    void setColouredCommands(bool enabled);
    bool colouredCommands() const;
    void setLanguage(const QString &language);
    QString language() const;
    void setMinimapVisible(bool visible);
    bool minimapVisible() const;
    void openSearch(bool replace = false);
    // Pass a controller-filtered catalog when the selected robot changes.
    void setPythonCommands(const QJsonArray &commands);
    void setBasicCommands(const QJsonArray &commands);
    void setNXCCommands(const QJsonArray &commands);
    // Optional API catalog for plain C++ workspaces (for example Arduino).
    // This keeps C++ syntax and replaces the default robot command suggestions.
    void setCppCommands(const QJsonArray &commands);
    QJsonObject commandAt(const QPoint &viewportPosition) const;

  signals:
    void commandHelpRequested(const QJsonObject &command);
    void pythonDiagnosticsRequested(quint64 revision, const QString &source, const QStringList &commands);
    void deviceConfigurationChanged();

  protected:
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    bool event(QEvent *event) override;
    bool viewportEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;
    void contextMenuEvent(QContextMenuEvent *event) override;

  private:
    friend class CodeMinimap;
    friend class CodeSearchPanel;
    QWidget *gutter_ = nullptr;
    CodeMinimap *minimap_ = nullptr;
    CodeSearchPanel *searchPanel_ = nullptr;
    QList<QPair<int, int>> highlightedOccurrences_;
    QTimer *occurrenceRefresh_ = nullptr;
    QCompleter *completer_ = nullptr;
    QLabel *signatureHelp_ = nullptr;
    QTimer *signatureRefresh_ = nullptr;
    QSharedPointer<signature::Index> signatureIndex_;
    int signatureRevision_ = -1;
    QSyntaxHighlighter *highlighter_ = nullptr;
    QStringList portAliases_;
    QString language_ = QStringLiteral("cpp");
    QJsonObject programDevices_, savedProgramDevices_;
    QJsonArray pythonCommands_, nxcCommands_, cppCommands_, basicCommands_;
    QHash<QString,QJsonObject> cppLookup_;
    QSet<QString> cppOwners_;
    mutable QHash<QString,QString> cppInstances_;
    mutable int cppInstanceRevision_ = -1;
    QAbstractItemModel *baseCompletionModel_ = nullptr;
    QString cppCompletionOwner_;
    bool cppCatalogLoaded_ = false;
    bool pythonCatalogLoaded_ = false;
    bool lightTheme_ = false;
    bool colouredCommands_ = true;
    bool applyingTheme_ = false;
    bool showMinimap_ = false;
    QPalette themePalette_;
    QMap<int, QString> diagnostics_;
    QString diagnosticSource_;
    struct PythonDiagnostic {
        int start;
        int end;
        QString message;
        bool warning = false;
    };
    QMultiMap<int, PythonDiagnostic> pythonDiagnostics_;
    QTimer *pythonDiagnosticsTimer_ = nullptr;
    quint64 pythonDiagnosticsRevision_ = 0;
    QString pythonDiagnosticSource_;
    void schedulePythonDiagnostics();
    void updateGutterWidth();
    void updateGutter(const QRect &rect, int dy);
    void highlightSelections();
    void refreshOccurrences();
    void applyTheme();
    void applyPreferredFontSize();
    void refreshLanguage();
    void insertCompletion(const QString &completion);
    void showCompletion(bool explicitRequest);
    signature::Index &signatureIndex();
    QList<QStringList> signaturesFor(const signature::Call &call);
    void updateSignatureHelp();
    QString completionPrefix() const;
    void indentSelection(bool unindent);
    void toggleLineComments();
    int matchingBracket(int position) const;
    bool showHelpAt(const QPoint &position, const QPoint &globalPosition);
    QJsonObject cppCommandForWord(const QString &word) const;
    QString cppOwnerForObject(const QString &object) const;
};

} // namespace studio
