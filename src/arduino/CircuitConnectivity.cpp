#include "CircuitConnectivity.h"
#include "ComponentCatalog.h"
#include <QHash>
#include <QRegularExpression>
#include <QTransform>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <limits>

namespace studio { namespace arduino {
namespace {
struct Socket { PinRef ref; QPointF position; };
using SocketIndex = QHash<QString, QList<Socket>>;
bool finitePoint(const QPointF &p) {
    return std::isfinite(p.x()) && std::isfinite(p.y()) && std::abs(p.x()) < 1e9 && std::abs(p.y()) < 1e9;
}
QString cell(const QPointF &p, double size) {
    return QString::number(qint64(std::floor(p.x() / size))) + QLatin1Char(',') +
           QString::number(qint64(std::floor(p.y() / size)));
}
SocketIndex sockets(const CircuitDocument &document, double size) {
    SocketIndex result;
    for (const auto &component : document.components) {
        const auto *definition = ComponentCatalog::find(component.typeId);
        if (!definition || definition->model != QLatin1String("breadboard")) continue;
        QTransform rotation; rotation.rotate(component.rotation);
        for (const auto &pin : definition->pins) {
            const QPointF position = component.position + rotation.map(pin.position);
            if (finitePoint(position)) result[cell(position, size)].append({{component.id, pin.id}, position});
        }
    }
    return result;
}
QList<Socket> nearby(const SocketIndex &index, const QPointF &p, double size) {
    QList<Socket> result;
    if (!finitePoint(p)) return result;
    for (int dx = -1; dx <= 1; ++dx)
        for (int dy = -1; dy <= 1; ++dy)
            result.append(index.value(cell(p + QPointF(dx * size, dy * size), size)));
    return result;
}
double squaredDistance(const QPointF &a, const QPointF &b) {
    const QPointF delta = a - b; return delta.x() * delta.x() + delta.y() * delta.y();
}
bool motorPlug(const QString &type) {return type==QLatin1String("stepper-28byj48");}
bool motorSocket(const QString &type) {return type==QLatin1String("stepper-driver-uln2003");}
const QStringList &plugPins() {static const QStringList pins{"A","B","C","D","COM"};return pins;}
const QStringList &socketPins() {static const QStringList pins{"OUT1","OUT2","OUT3","OUT4","COM"};return pins;}
bool keyedOrientation(const CircuitComponent &a,const CircuitComponent &b) {
    return std::isfinite(a.rotation)&&std::isfinite(b.rotation)&&
        std::abs(std::remainder(a.rotation-b.rotation,360.0))<=.5;
}
bool connectorPositions(const CircuitComponent &component,QList<QPointF> *positions) {
    const auto *definition=ComponentCatalog::find(component.typeId);
    if(!definition||!finitePoint(component.position)||!std::isfinite(component.rotation))return false;
    const auto &wanted=motorPlug(component.typeId)?plugPins():socketPins();
    QTransform rotation;rotation.rotate(component.rotation);
    for(const auto &id:wanted) {
        const auto pin=std::find_if(definition->pins.cbegin(),definition->pins.cend(),[&](const PinDefinition &p){return p.id==id;});
        if(pin==definition->pins.cend())return false;
        const auto point=component.position+rotation.map(pin->position);
        if(!finitePoint(point))return false;
        positions->append(point);
    }
    return positions->size()==5;
}
struct ConnectorCandidate {
    QString motor,driver;
    double distance=0;
};
QList<ConnectorCandidate> connectorCandidates(const CircuitDocument &document,double tolerance) {
    QList<ConnectorCandidate> candidates;
    for(const auto &motor:document.components)if(motorPlug(motor.typeId)) {
        QList<QPointF> plug;if(!connectorPositions(motor,&plug))continue;
        for(const auto &driver:document.components)if(motorSocket(driver.typeId)&&keyedOrientation(motor,driver)) {
            QList<QPointF> socket;if(!connectorPositions(driver,&socket))continue;
            bool complete=true;double total=0;
            for(int i=0;i<5;++i) {
                const double distance=squaredDistance(plug[i],socket[i]);
                if(distance>tolerance*tolerance){complete=false;break;}
                total+=distance;
            }
            if(complete)candidates.append({motor.id,driver.id,total});
        }
    }
    std::sort(candidates.begin(),candidates.end(),[](const ConnectorCandidate &a,const ConnectorCandidate &b){
        if(a.distance!=b.distance)return a.distance<b.distance;
        if(a.motor!=b.motor)return a.motor<b.motor;
        return a.driver<b.driver;
    });
    return candidates;
}
bool snapConnector(const CircuitDocument &document,const CircuitComponent &moving,
                   const QPointF &proposed,double maximumDistance,QPointF *position) {
    if(!motorPlug(moving.typeId)&&!motorSocket(moving.typeId))return false;
    const auto occupied=CircuitConnectivity::connectorContacts(document);
    QSet<QString> reserved;
    for(const auto &link:occupied)if(link.first.componentId!=moving.id&&link.second.componentId!=moving.id) {
        reserved.insert(link.first.componentId);reserved.insert(link.second.componentId);
    }
    auto proposedComponent=moving;proposedComponent.position=proposed;
    QList<QPointF> movingPins;if(!connectorPositions(proposedComponent,&movingPins))return false;
    double bestDistance=std::numeric_limits<double>::max();QString bestTarget;QPointF bestPosition;
    for(const auto &target:document.components) {
        if(target.id==moving.id||reserved.contains(target.id)||
           !CircuitConnectivity::isConnectorPair(moving.typeId,target.typeId)||!keyedOrientation(moving,target))continue;
        QList<QPointF> targetPins;if(!connectorPositions(target,&targetPins))continue;
        QPointF offset;for(int i=0;i<5;++i)offset+=targetPins[i]-movingPins[i];offset/=5.;
        const double distance=squaredDistance(offset,QPointF());
        if(distance>maximumDistance*maximumDistance)continue;
        bool complete=true;for(int i=0;i<5&&complete;++i)complete=squaredDistance(movingPins[i]+offset,targetPins[i])<=.75*.75;
        if(!complete)continue;
        CircuitDocument candidate=document;candidate.component(moving.id)->position=proposed+offset;
        int links=0;
        for(const auto &link:CircuitConnectivity::connectorContacts(candidate))
            if((link.first.componentId==moving.id&&link.second.componentId==target.id)||
               (link.second.componentId==moving.id&&link.first.componentId==target.id))++links;
        if(links!=5)continue;
        if(distance<bestDistance-1e-12||(std::abs(distance-bestDistance)<=1e-12&&(bestTarget.isEmpty()||target.id<bestTarget))) {
            bestDistance=distance;bestTarget=target.id;bestPosition=proposed+offset;
        }
    }
    if(bestTarget.isEmpty())return false;
    *position=bestPosition;return true;
}
bool insertable(const ComponentDefinition &definition) {
    // Female board sockets and instrument binding posts are not male leads. They
    // still connect normally through explicit wires. Only insertable leads join
    // breadboard holes through placement.
    const auto &model = definition.model;
    return definition.implemented && (definition.insertable || model == "resistor" || model == "capacitor" ||
        model == "diode" || model == "zener" || model == "led" || model == "inductor" ||
        model == "switch" || model == "potentiometer" || model.startsWith("logic-"));
}
QString supplyGroup(const QString &pin) {
    static const QRegularExpression expression(QStringLiteral("^(GND|5V|3V3)(?:[._-]?\\d+)?$"),
                                                QRegularExpression::CaseInsensitiveOption);
    const auto match = expression.match(pin); return match.hasMatch() ? match.captured(1).toUpper() : QString();
}
struct DisjointSet {
    QVector<int> parent;
    int add() { const int value = parent.size(); parent.append(value); return value; }
    int root(int value) { while (parent[value] != value) { parent[value] = parent[parent[value]]; value = parent[value]; } return value; }
    void join(int a, int b) { a = root(a); b = root(b); if (a != b) parent[b] = a; }
};
}

bool CircuitConnectivity::isConnectorPair(const QString &firstTypeId,const QString &secondTypeId) {
    return (motorPlug(firstTypeId)&&motorSocket(secondTypeId))||(motorSocket(firstTypeId)&&motorPlug(secondTypeId));
}

QList<CircuitConnectivity::Link> CircuitConnectivity::connectorContacts(const CircuitDocument &document,double tolerance) {
    QList<Link> result;
    if(!document.physicalContactsEnabled||!std::isfinite(tolerance)||tolerance<=0||tolerance>2)return result;
    QSet<QString> motors,drivers;
    for(const auto &candidate:connectorCandidates(document,tolerance)) {
        if(motors.contains(candidate.motor)||drivers.contains(candidate.driver))continue;
        motors.insert(candidate.motor);drivers.insert(candidate.driver);
        for(int i=0;i<5;++i)result.append({{candidate.motor,plugPins()[i]},{candidate.driver,socketPins()[i]}});
    }
    return result;
}

QList<CircuitConnectivity::Link> CircuitConnectivity::physicalContacts(const CircuitDocument &document, double tolerance) {
    QList<Link> result;
    if (!document.physicalContactsEnabled || !std::isfinite(tolerance) || tolerance <= 0 || tolerance > 2) return result;
    result=connectorContacts(document,tolerance);
    const auto index = sockets(document, tolerance);
    if (index.isEmpty()) return result;
    for (const auto &component : document.components) {
        const auto *definition = ComponentCatalog::find(component.typeId);
        if (!definition || !insertable(*definition)) continue;
        QTransform rotation; rotation.rotate(component.rotation);
        for (const auto &pin : definition->pins) {
            const QPointF position = component.position + rotation.map(pin.position);
            for (const auto &socket : nearby(index, position, tolerance))
                if (squaredDistance(position, socket.position) <= tolerance * tolerance)
                    result.append({{component.id, pin.id}, socket.ref});
        }
    }
    return result;
}

QList<CircuitConnectivity::Link> CircuitConnectivity::conductiveLinks(const CircuitDocument &document, bool includePhysical) {
    QList<Link> result;
    for (const auto &wire : document.wires) result.append({wire.from, wire.to});
    PinRef firstGround;
    for (const auto &component : document.components) {
        const auto *definition = ComponentCatalog::find(component.typeId);
        if (!definition) continue;
        QSet<QString> pins;
        for (const auto &pin : definition->pins) pins.insert(pin.id);
        const auto join = [&](const QString &a, const QString &b) {
            if (a != b && pins.contains(a) && pins.contains(b)) result.append({{component.id, a}, {component.id, b}});
        };
        const auto &model = definition->model;
        if (model == "ground" && pins.contains("gnd")) {
            const PinRef ground{component.id, "gnd"};
            if (firstGround.componentId.isEmpty()) firstGround = ground;
            else result.append({firstGround, ground});
        } else if (model == "switch") {
            join("a", "a2"); join("b", "b2");
        } else if (model == "arduino") {
            QMap<QString, QString> first;
            for (const auto &pin : definition->pins) {
                const auto group = supplyGroup(pin.id); if (group.isEmpty()) continue;
                if (first.contains(group)) join(first.value(group), pin.id);
                else first.insert(group, pin.id);
            }
            const bool mega = component.typeId == QLatin1String("arduino-mega");
            join("SDA", mega ? "D20" : "A4");
            join("SCL", mega ? "D21" : "A5");
            join("RX", "D0"); join("TX", "D1");
            join("IOREF", "5V");
            // Some physical boards label an analogue GPIO by both numbering
            // conventions. Join only aliases which actually exist in the map.
            for (int channel = 0; channel < (mega ? 16 : 8); ++channel)
                join(QStringLiteral("A%1").arg(channel), QStringLiteral("D%1").arg((mega ? 54 : 14) + channel));
        } else if (model == "analog-relay-spdt") {
            // The LU module exposes its one common contact at both right pads.
            join("COM","COM2");
        } else if (model == "breadboard") {
            // Topology belongs to the immutable catalog version, never editable
            // row parameters supplied by a project.
            const int rows = definition->defaults.value("rows").toInt();
            const int split = definition->defaults.value("railSplitAt").toInt();
            const int railHoles = definition->defaults.value("railHoles").toInt(rows);
            for (int row = 1; row <= rows; ++row) {
                const auto suffix = QString::number(row);
                for (const auto &group : {QStringLiteral("ABCDE"), QStringLiteral("FGHIJ")})
                    for (int column = 1; column < group.size(); ++column)
                        join(QString(group[0]) + suffix, QString(group[column]) + suffix);
            }
            for (const auto &rail : {QStringLiteral("L+"), QStringLiteral("L-"), QStringLiteral("R+"), QStringLiteral("R-")})
                for (int row = 2; row <= railHoles; ++row)
                    if (row != split) join(rail + QString::number(row - 1), rail + QString::number(row));
        }
    }
    if (includePhysical) result.append(physicalContacts(document));
    return result;
}

namespace {
QSet<QString> pinsConnectedTo(const CircuitDocument &document, const QSet<QString> &targetPins) {
    if (targetPins.isEmpty()) return {};
    DisjointSet sets; QHash<QString, int> indices;
    for (const auto &component : document.components) {
        const auto *definition = ComponentCatalog::find(component.typeId); if (!definition) continue;
        for (const auto &known : definition->pins) indices.insert(PinRef{component.id, known.id}.key(), sets.add());
    }
    for (const auto &link : CircuitConnectivity::conductiveLinks(document)) {
        const int a = indices.value(link.first.key(), -1), b = indices.value(link.second.key(), -1);
        if (a >= 0 && b >= 0) sets.join(a, b);
    }
    QSet<int> roots;
    for (const auto &pin : targetPins) {
        const int index = indices.value(pin, -1);
        if (index >= 0) roots.insert(sets.root(index));
    }
    QSet<QString> result;
    for (auto it = indices.cbegin(); it != indices.cend(); ++it)
        if (roots.contains(sets.root(it.value()))) result.insert(it.key());
    return result;
}
}

QSet<QString> CircuitConnectivity::connectedPins(const CircuitDocument &document, const PinRef &pin) {
    return pinsConnectedTo(document, {pin.key()});
}

QSet<QString> CircuitConnectivity::groundedPins(const CircuitDocument &document) {
    QSet<QString> ground;
    for (const auto &component : document.components) {
        const auto *definition = ComponentCatalog::find(component.typeId);
        if (!definition) continue;
        for (const auto &pin : definition->pins) {
            const auto id = pin.id.toUpper();
            if (id.startsWith("GND") || id == "AGND" || id == "DGND" || id == "PGND")
                ground.insert(PinRef{component.id, pin.id}.key());
        }
    }
    return pinsConnectedTo(document, ground);
}

QPointF CircuitConnectivity::snapPlacement(const CircuitDocument &document, const QString &componentId,
                                          const QPointF &proposedPosition, double maximumDistance) {
    const auto *component = document.component(componentId);
    const auto *definition = component ? ComponentCatalog::find(component->typeId) : nullptr;
    if (!document.physicalContactsEnabled || !definition ||
        !finitePoint(proposedPosition) || !std::isfinite(maximumDistance) || maximumDistance <= 0 || maximumDistance > 8) return proposedPosition;
    QPointF connectorPosition;
    if(snapConnector(document,*component,proposedPosition,maximumDistance,&connectorPosition))return connectorPosition;
    if(!insertable(*definition))return proposedPosition;
    const auto index = sockets(document, maximumDistance); if (index.isEmpty()) return proposedPosition;
    QTransform rotation; rotation.rotate(component->rotation);
    QList<QPointF> tips;
    for (const auto &pin : definition->pins) tips.append(proposedPosition + rotation.map(pin.position));
    QPointF best; int bestMatches = 0; double bestDistance = std::numeric_limits<double>::max();
    for (const auto &tip : tips) for (const auto &socket : nearby(index, tip, maximumDistance)) {
        const QPointF offset = socket.position - tip;
        const double distance = offset.x() * offset.x() + offset.y() * offset.y();
        if (distance > maximumDistance * maximumDistance) continue;
        int matches = 0;
        for (const auto &otherTip : tips) {
            bool match = false;
            for (const auto &otherSocket : nearby(index, otherTip + offset, maximumDistance))
                if (squaredDistance(otherTip + offset, otherSocket.position) <= .75 * .75) { match = true; break; }
            if (match) ++matches;
        }
        if (matches > bestMatches || (matches == bestMatches && distance < bestDistance)) {
            best = offset; bestMatches = matches; bestDistance = distance;
        }
    }
    return proposedPosition + best;
}
}}
