#pragma once
#include "CircuitDocument.h"
#include <QPair>
#include <QSet>

namespace studio { namespace arduino {
// The same contact graph is used by the electrical solver and by hover feedback.
// Crossing wires and overlapping component bodies do not create connections.
class CircuitConnectivity {
public:
    using Link = QPair<PinRef, PinRef>;
    // Keyed five-contact motor plugs mate only with their matching ULN2003
    // header, and only as a complete one-plug/one-socket assembly.
    static bool isConnectorPair(const QString &firstTypeId, const QString &secondTypeId);
    static QList<Link> connectorContacts(const CircuitDocument &document, double tolerance = .75);
    static QList<Link> physicalContacts(const CircuitDocument &document, double tolerance = .75);
    static QList<Link> conductiveLinks(const CircuitDocument &document, bool includePhysical = true);
    static QSet<QString> connectedPins(const CircuitDocument &document, const PinRef &pin);
    static QSet<QString> groundedPins(const CircuitDocument &document);
    static QPointF snapPlacement(const CircuitDocument &document, const QString &componentId,
                                const QPointF &proposedPosition, double maximumDistance = 7.25);
};
}}
