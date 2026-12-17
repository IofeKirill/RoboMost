#include "arduino/ComponentCatalog.h"
#include "arduino/ComponentAppearance.h"
#include "arduino/CircuitDocument.h"
#include "arduino/CircuitConnectivity.h"
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QSaveFile>
#include <QLineF>
#include <QSet>
#include <cmath>
#include <iostream>

using namespace studio::arduino;
int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    int failures = 0, supplied = 0, visible = 0;
    auto check = [&](bool value, const QString &message) {
        if (!value) { ++failures; std::cerr << message.toStdString() << '\n'; }
    };
    QFile file(QStringLiteral(STUDIO_SOURCE_DIR) + "/resources/arduino/components/manifest.json");
    check(file.open(QIODevice::ReadOnly), "supplied artwork inventory loads");
    const auto artwork = QJsonDocument::fromJson(file.readAll()).object().value("components").toObject();
    check(artwork.size() > 90, "complete supplied artwork inventory is available");
    const QSet<QString> duplicateImages{"ammeter", "transistor-npn-single"};
    const QSet<QString> confirmedVectorParts{"resistor", "potentiometer"};
    QSet<QString> ids;
    QJsonArray inventory;
    CircuitDocument document;
    for (const auto &definition : ComponentCatalog::all()) {
        check(!ids.contains(definition.id), "duplicate catalog type: " + definition.id);
        ids.insert(definition.id);
        inventory.append(QJsonObject{{"id", definition.id}, {"name", definition.name},
            {"category", definition.category}, {"model", definition.model},
            {"implemented", definition.implemented}, {"visible", definition.catalogVisible},
            {"insertable", definition.insertable}, {"pinCount", definition.pins.size()},
            {"status", definition.status}, {"defaults", definition.defaults}});
        if (!definition.catalogVisible) continue;
        ++visible;
        check(definition.implemented, "selectable part has no model: " + definition.id);
        check(artwork.contains(definition.id) || confirmedVectorParts.contains(definition.id) ||
              (definition.id=="ac-source" && artwork.contains("voltage-source") && ComponentAppearance::has(definition.id)),
              "unsupplied part is selectable: " + definition.id);
        check(!duplicateImages.contains(definition.id), "duplicate artwork alias is selectable: " + definition.id);
        const bool leaded = definition.insertable || QStringList{"resistor", "capacitor", "diode", "zener",
            "led", "inductor", "switch", "potentiometer"}.contains(definition.model);
        if (leaded && !definition.pins.isEmpty()) {
            const auto origin = definition.pins.first().position;
            for (const auto &pin : definition.pins) {
                const auto delta = pin.position - origin;
                check(std::abs(delta.x() - std::round(delta.x()/10)*10) <= .75 &&
                      std::abs(delta.y() - std::round(delta.y()/10)*10) <= .75,
                      "insertable contact is off the breadboard grid: " + definition.id + ":" + pin.id);
            }
            CircuitDocument footprint;
            CircuitComponent board; board.id = "socket-board"; board.typeId = "breadboard-mini";
            CircuitComponent part; part.id = "leaded-part"; part.typeId = definition.id;
            footprint.components = {board, part};
            const auto *socketBoard = ComponentCatalog::find(board.typeId);
            bool fitted = false;
            for (const auto &anchor : socketBoard->pins) {
                const auto offset = anchor.position - origin;
                bool fits = true;
                for (const auto &pin : definition.pins) {
                    bool found = false;
                    for (const auto &socket : socketBoard->pins)
                        if (QLineF(pin.position + offset, socket.position).length() <= .75) { found = true; break; }
                    if (!found) { fits = false; break; }
                }
                if (!fits) continue;
                footprint.components[1].position = offset;
                QSet<QString> connected;
                for (const auto &contact : CircuitConnectivity::physicalContacts(footprint))
                    if (contact.first.componentId == part.id) connected.insert(contact.first.pinId);
                check(connected.size() == definition.pins.size(), "translated placement loses lead contacts: " + definition.id);
                const QPointF coarse(std::round(offset.x()/10)*10, std::round(offset.y()/10)*10);
                footprint.components[1].position = CircuitConnectivity::snapPlacement(footprint, part.id, coarse);
                connected.clear();
                for (const auto &contact : CircuitConnectivity::physicalContacts(footprint))
                    if (contact.first.componentId == part.id) connected.insert(contact.first.pinId);
                check(connected.size() == definition.pins.size(), "coarse palette placement cannot snap the complete footprint: " + definition.id);
                fitted = true;
                break;
            }
            check(fitted, "insertable footprint cannot enter a breadboard: " + definition.id);
        }
    }
    for (auto it = artwork.begin(); it != artwork.end(); ++it) {
        if (duplicateImages.contains(it.key())) continue;
        ++supplied;
        const auto *definition = ComponentCatalog::find(it.key());
        check(definition && definition->catalogVisible && definition->implemented,
              "supplied part is missing or unavailable: " + it.key());
        if (!definition) continue;
        check(!definition->pins.isEmpty() || it.key() == "ir-remote",
              "part has no electrical contacts: " + it.key());
        QSet<QString> pinIds;
        for (const auto &pin : definition->pins) {
            check(!pin.id.isEmpty() && !pinIds.contains(pin.id), "duplicate/empty pin: " + it.key() + ":" + pin.id);
            check(!pin.label.isEmpty(), "pin has no readable label: " + it.key() + ":" + pin.id);
            check(std::isfinite(pin.position.x()) && std::isfinite(pin.position.y()),
                  "non-finite pin position: " + it.key() + ":" + pin.id);
            pinIds.insert(pin.id);
        }
        CircuitComponent component;
        component.id = "test-" + it.key(); component.typeId = it.key();
        component.version = definition->version;
        component.parameters = definition->defaults;
        document.components.append(component);
    }
    CircuitDocument restored;
    QString error;
    check(CircuitDocument::fromJson(document.toJson(), &restored, &error),
          "complete supplied inventory document roundtrips: " + error);
    check(restored.components.size() == document.components.size(), "roundtrip loses supplied components");
    const auto reportPath = qEnvironmentVariable("ROBOMOST_CATALOG_REPORT");
    if (!reportPath.isEmpty()) {
        QSaveFile report(reportPath);
        const auto bytes = QJsonDocument(QJsonObject{{"suppliedImageModels", supplied},
            {"visibleModels", visible}, {"failures", failures}, {"components", inventory}}).toJson(QJsonDocument::Indented);
        check(report.open(QIODevice::WriteOnly) && report.write(bytes) == bytes.size() && report.commit(),
              "catalog proof is written atomically");
    }
    std::cout << "Supplied image models: " << supplied << ", selectable parts: " << visible
              << ", failures: " << failures << '\n';
    return failures ? 1 : 0;
}
