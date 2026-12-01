#include "arduino/ComponentReference.h"
#include "arduino/ComponentCatalog.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QSet>
#include <cstdlib>
#include <iostream>

using namespace studio::arduino;
namespace {
int checks = 0;
void require(bool ok, const QString &message)
{
    ++checks;
    if (!ok) { std::cerr << "FAIL: " << qPrintable(message) << '\n'; std::exit(1); }
}
}

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    int visible = 0, pins = 0;
    QSet<QString> uniqueSummaries;
    for (const auto &definition : ComponentCatalog::all()) {
        if (!definition.catalogVisible) continue;
        ++visible;
        const auto entry = ComponentReference::entry(definition.id);
        require(entry.value("contentAvailable").toBool(), definition.id + ": dedicated help is present");
        require(entry.value("title").toString() == definition.name, definition.id + ": live catalog name is preserved");
        require(entry.value("summary").toString().size() > 35, definition.id + ": meaningful individual purpose");
        uniqueSummaries.insert(entry.value("summary").toString());
        require(!entry.value("connection").toArray().isEmpty(), definition.id + ": actual connection instructions");
        require(entry.value("power").toString().size() > 20, definition.id + ": power and polarity explained");
        require(!entry.value("notes").toArray().isEmpty(), definition.id + ": device-specific gotchas");
        require(entry.value("model").toString().size() > 35, definition.id + ": honest simulation limits");
        const auto explanations = entry.value("pins").toObject();
        require(explanations.size() == definition.pins.size(), definition.id + ": no contact omitted or invented");
        for (const auto &pin : definition.pins) {
            require(explanations.contains(pin.id), definition.id + ": exact contact " + pin.id);
            require(explanations.value(pin.id).toString().size() >= 8, definition.id + ": contact has meaningful purpose " + pin.id);
            ++pins;
        }
        const auto dark = ComponentReference::helpHtml(definition.id, false);
        const auto light = ComponentReference::helpHtml(definition.id, true);
        require(dark != light, definition.id + ": both themes receive appropriate help colors");
        require(dark.contains(definition.name.toHtmlEscaped()), definition.id + ": title is escaped into rendered help");
        require(dark.contains(QStringLiteral("Подключение")) && dark.contains(QStringLiteral("В симуляторе")), definition.id + ": full help is available");
        require(!dark.contains("Модель доступна</p>"), definition.id + ": help is more than a generic model status");
        if (definition.model == "breadboard") require(dark.size() < 6000, "Breadboard help groups equivalent holes instead of producing hundreds of repeated table rows");
    }
    require(visible == 102 && ComponentReference::allIds().size() == visible, "All102 selectable components have dedicated reference data");
    require(uniqueSummaries.size() >= 98, "Individual component cards are not replaced by generic category text");
    const auto nanoPins = ComponentReference::entry("arduino-nano").value("pins").toObject();
    require(nanoPins.value("A6").toString().contains(QStringLiteral("не работают как цифровые")), "Classic Nano A6 remains analog-only");
    require(ComponentReference::entry("arduino-mega").value("pins").toObject().value("D20").toString().contains("SDA"), "Mega I2C location is not confused withUno");
    require(ComponentReference::helpHtml("microbit", false).contains(QStringLiteral("Прошивка micro:bit")), "Manual microbit model is explicit");
    require(ComponentReference::helpHtml("attiny-unspecified", false).contains(QStringLiteral("прошивка ATtiny")), "Unspecified ATtiny never claims AVR execution");
    require(ComponentReference::helpHtml("piezo", false).contains(QStringLiteral("звук в этой сборке не воспроизводится")), "Piezo help does not promise audio");
    const auto driverLibraries = ComponentReference::entry("stepper-driver-a4988").value("libraries").toArray();
    require(!driverLibraries.contains("Stepper") && driverLibraries.contains("AccelStepper"), "STEP/DIR help lists compatible APIs rather than4wire-only Stepper");
    const auto displayLibraries = ComponentReference::entry("seven-segment-four").value("libraries").toArray();
    require(!displayLibraries.contains("SevSeg") && displayLibraries.contains("Wire: команды HT16K33"), "I2C HT16K33 is not mislabeled as a direct-drive display");
    require(ComponentReference::helpHtml("stepper-28byj48", false).contains(QStringLiteral("без отдельных")) ||
            ComponentReference::helpHtml("stepper-28byj48", false).contains(QStringLiteral("сразу все пять")), "Motor help explains its actual five-pin plug");
    require(ComponentReference::entry("not-a-component").isEmpty(), "Unknown ids cannot borrow another device's help");
    require(!ComponentReference::entry("switch").isEmpty(), "Previously saved hidden components retain a fallback reference");
    require(ComponentReference::helpHtml("not-a-component", true).contains(QStringLiteral("Компонент не найден")), "Unknown-component help stays readable");
    require(ComponentReference::entry("resistor").value("defaultParameters").toArray().contains(QStringLiteral("Сопротивление — 1000 Ом")),
            "A resistor's default value comes from the model catalog");
    require(ComponentReference::helpHtml("capacitor", false).contains(QStringLiteral("Ёмкость — 1 мкФ")),
            "Capacitor help shows its default in microfarads");
    std::cout << "PASS component_reference_tests " << checks << " checks, " << visible << " components, " << pins << " contacts\n";
}
