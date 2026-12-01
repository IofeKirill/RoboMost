#pragma once

#include "CircuitDocument.h"

namespace studio::arduino {
// Returns the path of the main tab in a separate Arduino-compatible folder.
QString exportSketch(const CircuitDocument &document, const QString &directory, QString *error);
QString stageSketch(const CircuitDocument &document, const QString &cache, QString *error);
}
