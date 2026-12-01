#pragma once

#include "SchematicDocument.h"

#include <QWidget>
#include <memory>

namespace studio::arduino {
class SchematicWorkspace final : public QWidget {
    Q_OBJECT
public:
    explicit SchematicWorkspace(bool readOnly, QWidget *parent = nullptr);
    ~SchematicWorkspace() override;
    void setLightTheme(bool light);
    SchematicDocument document() const;
    void setLinkedDocument(const SchematicDocument &document);
    bool startCopy(const SchematicDocument &document);
    bool openPath(const QString &path);
    bool confirmChanges();
    bool saveInteractive(bool saveAs = false);

signals:
    void copyRequested();
private:
    class Impl;
    std::unique_ptr<Impl> d;
};
}
