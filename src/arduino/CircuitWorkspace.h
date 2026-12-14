#pragma once

#include "CircuitDocument.h"
#include "CircuitSolver.h"
#include <QWidget>
#include <memory>

class QUndoStack;

namespace studio { namespace arduino {
class ArduinoToolchain;

// A separate electrical workspace. It never changes the robot scene or its sources.
class CircuitWorkspace : public QWidget {
    Q_OBJECT
public:
    explicit CircuitWorkspace(QWidget *parent = nullptr);
    ~CircuitWorkspace() override;
    CircuitDocument document() const;
    void newProject(const QString &board = {});
    bool setDocument(const CircuitDocument &document, QString *error = nullptr);
    bool saveProject(const QString &path, QString *error = nullptr);
    bool saveProjectInteractive(bool saveAs = false);
    bool loadProject(const QString &path, QString *error = nullptr);
    QString projectPath() const;
    bool isModified() const;
    void setLightTheme(bool light);
    bool isLightTheme() const;
    void setApplicationMenusEnabled(bool enabled);
    bool isCodePage() const;
    void showCode();
    void copySelectionToClipboard();
    void pasteSelectionFromClipboard();
    void setWaterProgramAccess(bool enabled);
    void configureConnection();
    QJsonArray commandCatalog() const;
    void insertCommand(const QString &text);
    QString addComponent(const QString &typeId, const QPointF &position);
    bool connectPins(const PinRef &from, const PinRef &to,
                     const QColor &color = QColor());
    bool setSourceFile(const QString &name, const QString &source);
    QUndoStack *undoStack() const;
    ArduinoToolchain *toolchain() const;
    void applySimulationResult(const CircuitResult &result);
    void setSimulationRunning(bool running);
    void appendLog(const QString &text);

signals:
    void closeRequested();
    void themeToggleRequested();
    void modifiedChanged(bool modified);
    void componentHelpRequested(const QString &typeId);
    void commandHelpRequested(const QJsonObject &command);
    void codePageChanged(bool codePage);
    void commandCatalogChanged();
    void circuitChanged();
    void circuitDocumentReplaced();
    void projectFileAccessed(const QString &path);
    void schematicRequested();
    void robotModelRequested(bool threeDimensional);
    void simulationRequested(const studio::arduino::CircuitDocument &document);
    void stopSimulationRequested();

protected:
    bool eventFilter(QObject *object, QEvent *event) override;

private:
    class Impl;
    std::unique_ptr<Impl> d;
};
}}
