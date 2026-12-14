#include "SchematicDrawing.h"
#include "SchematicRouting.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPathStroker>
#include <QPageSize>
#include <QPdfWriter>
#include <QSaveFile>
#include <QSet>
#include <QXmlStreamWriter>
#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

namespace studio::arduino {
namespace {
QFont font(int pixels) {
    QFont result(QStringLiteral("Sans Serif"));
    result.setPixelSize(pixels);
    return result;
}
QString number(double value) { return QString::number(value, 'f', 3); }
QPainterPath polyline(std::initializer_list<QPointF> points, bool closed = false) {
    QPainterPath result(*points.begin());
    for (auto it = points.begin() + 1; it != points.end(); ++it) result.lineTo(*it);
    if (closed) result.closeSubpath();
    return result;
}
bool fail(QString *error, const QString &message) {
    if (error) *error = message;
    return false;
}

SchematicRoute makeEditableRoute(const QList<QPolygonF> &wires, const QList<SchematicDrawing::Anchor> &anchors) {
    std::map<std::pair<qreal, qreal>, int> index;
    SchematicRoute route;
    const auto pointIndex = [&](QPointF position) {
        const auto [it, inserted] = index.emplace(std::pair(position.x(), position.y()), int(route.points.size()));
        if (inserted) route.points.append({position, {}});
        return it->second;
    };
    for (const auto &wire : wires) {
        for (qsizetype i = 1; i < wire.size(); ++i) {
            if (wire[i - 1] == wire[i]) continue;
            const int a = pointIndex(wire[i - 1]), b = pointIndex(wire[i]);
            route.segments.append({a, b});
        }
    }
    if (route.segments.size() + 1 != route.points.size()) return {};
    for (const auto &anchor : anchors) {
        const auto it = index.find({anchor.point.x(), anchor.point.y()});
        if (it == index.end() || !route.points[it->second].terminal.componentId.isEmpty()) return {};
        route.points[it->second].terminal = anchor.pin;
    }
    return route;
}

SchematicRouting::Route drawRoute(const SchematicRoute &stored) {
    SchematicRouting::Route route;
    QVector<int> degree(stored.points.size());
    for (const auto &segment : stored.segments) {
        const auto a = stored.points[segment.first].position;
        const auto b = stored.points[segment.second].position;
        if (a == b) continue;
        route.wires.append(QPolygonF{a, b});
        ++degree[segment.first];
        ++degree[segment.second];
    }
    for (int i = 0; i < stored.points.size(); ++i)
        if (degree[i] >= 3) route.junctions.append(stored.points[i].position);
    return route;
}
}

SchematicDrawing::SchematicDrawing(const SchematicDocument &doc) : m_title(doc.title) {
    QHash<QString, int> pinOwners;
    for (int i = 0; i < doc.nets.size(); ++i) {
        for (const auto &pin : doc.nets[i].pins) {
            m_pinNets.insert(pin.key(), doc.nets[i].id);
            pinOwners.insert(pin.key(), i + 1);
        }
    }
    QHash<QString, QString> pinLabels;
    QSet<QString> groundParts;
    for (const auto &part : doc.parts) {
        if (part.symbol == "ground") groundParts.insert(part.id);
        for (const auto &pin : part.pins) pinLabels.insert(PinRef{part.id, pin.id}.key(), pin.label);
        drawPart(part);
    }
    QList<QRectF> obstacles;
    for (const auto &part : m_parts) obstacles.append(part.second.adjusted(-19, -8, 19, 8));
    for (const auto &entry : m_labels) {
        const QFontMetricsF metrics(font(entry.pixels));
        obstacles.append(QRectF(entry.point - QPointF(0, metrics.ascent()),
            QSizeF(metrics.horizontalAdvance(entry.text), metrics.height())).adjusted(-3, -3, 3, 3));
    }
    SchematicRouting router(obstacles);
    for (auto it = m_anchors.cbegin(); it != m_anchors.cend(); ++it)
        router.reserve({it->point, it->direction}, pinOwners.value(it.key(), -1));
    QHash<QString, SchematicRouting::Route> manualWires;
    for (int i = 0; i < doc.nets.size(); ++i) {
        const auto &net = doc.nets[i];
        if (net.route.isEmpty()) continue;
        const auto route = resolveRoute(net.route);
        m_routes.insert(net.id, route);
        const auto wires = drawRoute(route);
        router.reserveWires(wires.wires, i + 1);
        manualWires.insert(net.id, wires);
    }

    struct Terminals {
        QList<SchematicRouting::Terminal> pins;
        QList<Anchor> anchors;
        double span = 0;
    };
    QList<Terminals> terminals(doc.nets.size());
    QList<int> automatic;
    qsizetype autoPins = 0;
    for (int i = 0; i < doc.nets.size(); ++i) {
        const auto &net = doc.nets[i];
        auto &[pins, anchors, span] = terminals[i];
        QPointF low, high;
        for (const auto &pin : net.pins) {
            const auto it = m_anchors.constFind(pin.key());
            if (it == m_anchors.cend()) continue;
            const auto &point = it->point;
            if (pins.isEmpty()) low = high = point;
            low = {std::min(low.x(), point.x()), std::min(low.y(), point.y())};
            high = {std::max(high.x(), point.x()), std::max(high.y(), point.y())};
            pins.append({point, it->direction});
            anchors.append(*it);
        }
        span = high.x() - low.x() + high.y() - low.y();
        if (net.route.isEmpty()) {
            automatic.append(i);
            autoPins += pins.size();
        }
    }

    const auto plan = [&](const QList<int> &order) {
        auto candidate = router;
        QList<SchematicRouting::Route> routes(doc.nets.size());
        int missing = 0, crossings = 0, bends = 0;
        double length = 0.;
        for (const int index : order) {
            auto route = candidate.connect(terminals[index].pins, index + 1);
            if (route.wires.isEmpty()) ++missing;
            crossings += route.crossings;
            bends += route.bends;
            for (const auto &wire : route.wires)
                for (qsizetype i = 1; i < wire.size(); ++i) length += QLineF(wire[i - 1], wire[i]).length();
            routes[index] = std::move(route);
        }
        return std::pair(std::tuple(missing, crossings, length + bends * 24.), std::move(routes));
    };
    auto best = plan(automatic);
    // Reserve tight local connections and long shared trunks in different
    // orders. One arrangement may free a corridor blocked by another.
    if (manualWires.isEmpty() && automatic.size() > 1 && automatic.size() <= 24 && autoPins <= 96 &&
        (std::get<0>(best.first) != 0 || std::get<1>(best.first) != 0)) {
        auto localFirst = automatic;
        std::stable_sort(localFirst.begin(), localFirst.end(), [&](int a, int b) {
            return terminals[a].span < terminals[b].span;
        });
        const auto tryOrder = [&](const QList<int> &order) {
            auto alternative = plan(order);
            if (alternative.first < best.first) best = std::move(alternative);
        };
        if (localFirst != automatic) tryOrder(localFirst);
        if (std::get<1>(best.first) != 0) {
            auto trunksFirst = automatic;
            std::stable_sort(trunksFirst.begin(), trunksFirst.end(), [&](int a, int b) {
                return std::pair(terminals[a].pins.size(), terminals[a].span) >
                       std::pair(terminals[b].pins.size(), terminals[b].span);
            });
            if (trunksFirst != automatic && trunksFirst != localFirst) tryOrder(trunksFirst);
        }
        if (std::get<0>(best.first) != 0 || std::get<1>(best.first) != 0) {
            auto conflictsFirst = localFirst;
            std::stable_sort(conflictsFirst.begin(), conflictsFirst.end(), [&](int a, int b) {
                const auto &first = best.second[a];
                const auto &second = best.second[b];
                return std::pair(first.wires.isEmpty(), first.crossings) >
                       std::pair(second.wires.isEmpty(), second.crossings);
            });
            if (conflictsFirst != automatic && conflictsFirst != localFirst) tryOrder(conflictsFirst);
        }
    }

    struct Caption { QString text, net; QList<QPolygonF> wires; bool ground; };
    QList<Caption> captions;
    for (int i = 0; i < doc.nets.size(); ++i) {
        const auto &net = doc.nets[i];
        const auto &pins = terminals.at(i).pins;
        const auto &anchors = terminals.at(i).anchors;
        const auto routed = net.route.isEmpty() ? best.second[i] : manualWires.value(net.id);
        if (!routed.wires.isEmpty()) {
            if (net.route.isEmpty()) {
                const auto editable = makeEditableRoute(routed.wires, anchors);
                if (!editable.isEmpty()) m_routes.insert(net.id, editable);
            }
            for (const auto &wire : routed.wires) {
                QPainterPath path;
                path.addPolygon(wire);
                stroke(path, net.id);
                for (qsizetype j = 1; j < wire.size(); ++j)
                    obstacles.append(QRectF(wire[j - 1], wire[j]).normalized().adjusted(-2, -2, 2, 2));
            }
            for (const auto &point : routed.junctions) {
                QPainterPath dot;
                dot.addEllipse(point, 3.8, 3.8);
                stroke(dot, net.id, true);
            }
            const bool ground = net.name == "GND" || net.name.startsWith("GND_");
            if (ground && std::none_of(net.pins.cbegin(), net.pins.cend(), [&](const auto &pin) {
                return groundParts.contains(pin.componentId);
            })) captions.append({net.name, net.id, routed.wires, true});
            else if (!net.name.isEmpty() && !ground && std::none_of(net.pins.cbegin(), net.pins.cend(), [&](const auto &pin) {
                    const auto caption = pinLabels.value(pin.key());
                    return caption == net.name || caption.endsWith(" · " + net.name);
                })) captions.append({net.name, net.id, routed.wires, false});
            continue;
        }
        // Overlapping symbols in a manually edited diagram can leave a pin
        // physically trapped. Preserve that connection with matching labels.
        const auto caption = net.name.isEmpty() ? net.id : net.name;
        for (const auto &pin : pins) {
            const QPointF end = pin.point + QPointF(pin.direction * 22., 0.);
            line(pin.point, end, net.id);
            const QFontMetricsF metrics(font(12));
            const double width = metrics.horizontalAdvance(caption);
            const double x = pin.direction < 0 ? end.x() - width - 4 : end.x() + 4;
            label({x, end.y() + 4.}, caption, 12, net.id);
        }
    }
    for (const auto &caption : captions)
        if (!caption.ground || !markGround(caption.text, caption.net, caption.wires, obstacles))
            labelRoute(caption.text, caption.net, caption.wires, obstacles);
    if (m_bounds.isEmpty()) m_bounds = QRectF(0, 35, 800, 480);
    const auto header = m_bounds.topLeft() - QPointF(0., doc.note.isEmpty() ? 32. : 54.);
    label(header, doc.title, 22);
    label(header + QPointF(0, 25), doc.note, 14);
    m_bounds.adjust(-30, -24, 30, 27);
}

SchematicRoute SchematicDrawing::resolveRoute(const SchematicRoute &stored) const {
    SchematicRoute result;
    result.points = stored.points;
    for (auto &point : result.points) {
        if (point.terminal.componentId.isEmpty()) continue;
        const auto it = m_anchors.constFind(point.terminal.key());
        if (it != m_anchors.cend()) point.position = it->point;
    }
    for (const auto &segment : stored.segments) {
        const auto a = result.points[segment.first];
        const auto b = result.points[segment.second];
        if (!qFuzzyCompare(a.position.x(), b.position.x()) && !qFuzzyCompare(a.position.y(), b.position.y())) {
            const bool leaveHorizontally = !a.terminal.componentId.isEmpty() || b.terminal.componentId.isEmpty();
            const QPointF turn = leaveHorizontally ? QPointF(b.position.x(), a.position.y())
                                                  : QPointF(a.position.x(), b.position.y());
            const int corner = int(result.points.size());
            result.points.append({turn, {}});
            result.segments.append({segment.first, corner});
            result.segments.append({corner, segment.second});
        } else {
            result.segments.append(segment);
        }
    }
    return result;
}

void SchematicDrawing::labelRoute(const QString &text, const QString &net, const QList<QPolygonF> &wires,
                                  QList<QRectF> &obstacles) {
    const QFontMetricsF metrics(font(12));
    const double width = metrics.horizontalAdvance(text);
    QPointF best;
    QRectF bounds;
    double bestLength = -1.;
    for (const auto &wire : wires) {
        for (qsizetype i = 1; i < wire.size(); ++i) {
            const QLineF segment(wire[i - 1], wire[i]);
            const bool horizontal = qFuzzyIsNull(segment.dy());
            const double length = segment.length();
            if (length < (horizontal ? width + 8. : metrics.height() + 8.)) continue;
            const auto near = horizontal ? QPointF(-width / 2., -5.) : QPointF(6., 4.);
            const auto far = horizontal ? QPointF(-width / 2., metrics.ascent() + 5.) : QPointF(-width - 6., 4.);
            for (double fraction : {0.5, 0.25, 0.75}) {
                for (const auto &offset : {near, far}) {
                    const auto point = segment.pointAt(fraction) + offset;
                    const QRectF rect(point - QPointF(0, metrics.ascent()), QSizeF(width, metrics.height()));
                    const double score = length + (horizontal ? 30. : 0.);
                    if (score <= bestLength || std::any_of(obstacles.cbegin(), obstacles.cend(),
                        [&](const auto &obstacle) { return rect.intersects(obstacle); })) continue;
                    bestLength = score;
                    best = point;
                    bounds = rect;
                }
            }
        }
    }
    if (bestLength < 0.) {
        const auto mid = wires.last().boundingRect().center();
        best = mid + QPointF(6., -5.);
        bounds = QRectF(best - QPointF(0, metrics.ascent()), QSizeF(width, metrics.height()));
    }
    label(best, text, 12, net);
    obstacles.append(bounds.adjusted(-3, -3, 3, 3));
}

bool SchematicDrawing::markGround(const QString &text, const QString &net, const QList<QPolygonF> &wires,
                                  QList<QRectF> &obstacles) {
    const QFontMetricsF metrics(font(12));
    const double halfWidth = metrics.horizontalAdvance(text) / 2.;
    const double padding = std::max(14., halfWidth + 4.);
    QPointF source, symbol;
    QRectF symbolSpace, leadSpace;
    double best = -1.;
    for (const auto &wire : wires) {
        for (qsizetype i = 1; i < wire.size(); ++i) {
            const QLineF segment(wire[i - 1], wire[i]);
            const bool horizontal = qFuzzyIsNull(segment.dy());
            const double length = segment.length();
            if (length < 36.) continue;
            for (double fraction : {0.5, 0.25, 0.75}) {
                const auto point = segment.pointAt(fraction);
                for (double offset : horizontal ? QList<double>{0.} : QList<double>{padding + 9., -padding - 9.}) {
                    const auto end = point + QPointF(offset, 0.);
                    const QRectF space(end + QPointF(-padding, 4.), QSizeF(padding * 2., 32. + metrics.height()));
                    QRectF lead;
                    if (offset > 0.) lead.setCoords(point.x() + 4., point.y() - 3., end.x(), point.y() + 3.);
                    if (offset < 0.) lead.setCoords(end.x(), point.y() - 3., point.x() - 4., point.y() + 3.);
                    const double score = length + (horizontal ? 120. : 0.);
                    if (score <= best || std::any_of(obstacles.cbegin(), obstacles.cend(), [&](const QRectF &obstacle) {
                        return space.intersects(obstacle) || lead.intersects(obstacle);
                    })) continue;
                    best = score;
                    source = point;
                    symbol = end;
                    symbolSpace = space;
                    leadSpace = lead;
                }
            }
        }
    }
    if (best < 0.) return false;
    if (source != symbol) line(source, symbol);
    line(symbol, symbol + QPointF(0., 14.));
    for (int i = 0; i < 3; ++i) {
        const double half = 11. - 4. * i;
        const double y = 14. + 4. * i;
        line(symbol + QPointF(-half, y), symbol + QPointF(half, y));
    }
    label(symbol + QPointF(-halfWidth, 27. + metrics.ascent()), text, 12, net);
    obstacles.append(symbolSpace);
    if (!leadSpace.isNull()) obstacles.append(leadSpace);
    return true;
}

void SchematicDrawing::stroke(const QPainterPath &path, const QString &net, bool filled, const QColor &fillColor) {
    m_strokes.append({path, net, filled, fillColor});
    m_bounds |= path.boundingRect().adjusted(-2, -2, 2, 2);
}

void SchematicDrawing::line(QPointF a, QPointF b, const QString &net) {
    stroke(polyline({a, b}), net);
}

void SchematicDrawing::label(QPointF point, const QString &text, int pixels, const QString &net) {
    if (text.isEmpty()) return;
    m_labels.append({point, text, pixels, net});
    const QFontMetricsF metrics(font(pixels));
    m_bounds |= QRectF(point - QPointF(0, metrics.ascent()), QSizeF(metrics.horizontalAdvance(text), metrics.height()));
}

void SchematicDrawing::drawPart(const SchematicPart &part) {
    const auto position = part.position;
    const QRectF box(position, schematicPartSize(part));
    m_parts.append({part.id, box});
    const auto middle = box.center();
    const double x = middle.x(), y = middle.y();
    const auto relative = [&](double dx, double dy) { return QPointF{x + dx, y + dy}; };
    const bool module = part.symbol == "module";
    const auto firstSymbolStroke = m_strokes.size();
    if (module) {
        label(box.topLeft() + QPointF(7., -8.), part.reference + "  " + part.label, 15);
        label(box.bottomLeft() + QPointF(7., 17.), part.value, 14);
        QPainterPath p;
        p.addRoundedRect(box.adjusted(0, 0, 0, -4), 5, 5);
        stroke(p);
    } else if (part.symbol == "resistor" || part.symbol == "potentiometer" || part.symbol == "light-resistor") {
        QPainterPath p;
        p.addRect(QRectF(relative(-19, -7), QSizeF(38,14)));
        stroke(p);
        if (part.symbol == "light-resistor") {
            for (int i : {-12, 3}) {
                auto ray = polyline({relative(i-9,-28), relative(i+2,-17), relative(i-5,-18)});
                ray.moveTo(relative(i+2,-17)); ray.lineTo(relative(i+2,-24));
                stroke(ray);
            }
        }
        if (part.symbol == "potentiometer") {
            stroke(polyline({relative(5,-28), relative(5,-9), relative(1,-15)}));
            line(relative(5,-9), relative(9,-15));
        }
    } else if (part.symbol == "capacitor" || part.symbol == "battery") {
        const int plate = part.symbol == "battery" ? 14 : 10;
        line(relative(-5,-plate),relative(-5,plate));
        line(relative(5,-9),relative(5,9));
        if (part.type == "capacitor-polarized" || part.symbol == "battery") {
            line(relative(-16,-15), relative(-8,-15));
            line(relative(-12,-19), relative(-12,-11));
        }
    } else if (part.symbol == "diode" || part.symbol == "zener" || part.symbol == "led") {
        stroke(polyline({relative(-10,-10), relative(10,0), relative(-10,10)}, true));
        line(relative(10,-11), relative(10,11));
        if (part.symbol == "zener") {
            line(relative(10,-11), relative(15,-11));
            line(relative(10,11), relative(5,11));
        }
        if (part.symbol == "led") {
            for (int i : {-8, 4}) {
                stroke(polyline({relative(i,-13), relative(i+10,-24), relative(i+4,-23)}));
                line(relative(i+10,-24),relative(i+9,-18));
            }
        }
    } else if (part.symbol == "switch") {
        line(relative(-15,0), relative(12,-13));
        QPainterPath p;
        for (int i : {-17, 17}) p.addEllipse(relative(i,0), 2, 2);
        stroke(p);
    } else if (part.symbol == "inductor") {
        QPainterPath p(relative(-20,0));
        for (int i = 0; i < 4; ++i)
            p.cubicTo(relative(-20 + i*10,-13), relative(-10 + i*10,-13), relative(-10 + i*10,0));
        stroke(p);
    } else if (part.symbol == "ground") {
        line(relative(-20,0), relative(0,0));
        line(relative(0,-12), relative(0,12));
        line(relative(5,-8), relative(5,8));
        line(relative(10,-4), relative(10,4));
    } else if (part.symbol == "dc-motor") {
        QPainterPath circle;
        circle.addEllipse(middle, 19, 19);
        stroke(circle);
        label(relative(-7,6), "M", 16);
    }
    if (!module) {
        QRectF symbol;
        for (qsizetype i = firstSymbolStroke; i < m_strokes.size(); ++i)
            symbol |= m_strokes[i].path.boundingRect().adjusted(-0.5, -0.5, 0.5, 0.5);
        const QFontMetricsF reference(font(15)), value(font(14));
        if (part.symbol == "ground") {
            label({x - value.horizontalAdvance("GND") / 2., symbol.bottom() + 6. + value.ascent()}, "GND", 14);
        } else {
            label({x - reference.horizontalAdvance(part.reference) / 2., symbol.top() - 6. - reference.descent()},
                  part.reference, 15);
            const QColor led(part.symbol == "led" ? part.value : QString());
            const double swatch = led.isValid() ? 15. : 0.;
            const double left = x - (value.horizontalAdvance(part.value) + swatch) / 2.;
            const double baseline = symbol.bottom() + 6. + value.ascent();
            if (swatch > 0.) {
                QPainterPath sample;
                sample.addRoundedRect(QRectF(left, baseline - 10., 10., 10.), 2., 2.);
                stroke(sample, {}, true, led);
            }
            label({left + swatch, baseline}, part.value, 14);
        }
    }
    const int half = (part.pins.size() + 1) / 2;
    const bool rightOnly = schematicPinsOnRight(part);
    const bool leftOnly = part.type.isEmpty();
    for (int i = 0; i < part.pins.size(); ++i) {
        const auto &pin = part.pins[i];
        const bool centerPin = !module && part.symbol == "potentiometer" && part.pins.size() == 3 &&
            (pin.id == "w" || i == 1);
        const int dir = module ? (pin.side != 0 ? pin.side : (leftOnly || (!rightOnly && i < half) ? -1 : 1))
                               : (i == 0 || (part.symbol == "ground") ? -1 : 1);
        const int row = pin.row >= 0 ? pin.row : (rightOnly || leftOnly ? i : i % half);
        const double py = module ? box.top() + 25 + 24 * row : centerPin ? y - 28 : y;
        const QPointF end{dir < 0 ? box.left() - 17 : box.right() + 17, py};
        if (module) {
            line(end, {dir < 0 ? box.left() : box.right(), py});
            const QFontMetricsF metrics(font(13));
            label({dir < 0 ? box.left() + 6 : box.right() - 6 - metrics.horizontalAdvance(pin.label), py + 4},
                  pin.label, 13);
        } else {
            const int stub = part.symbol == "capacitor" || part.symbol == "battery" ? 5 :
                part.symbol == "diode" || part.symbol == "zener" || part.symbol == "led" ? 10 :
                part.symbol == "switch" ? 19 : 20;
            line(end, centerPin ? relative(5,-28) : relative(dir * stub, 0));
            // Explicit labels preserve polarity and the identity of multi-lead symbols.
            if (part.symbol != "ground" && part.symbol != "led" && part.symbol != "resistor")
                label({end.x() - (dir < 0 ? 0 : QFontMetricsF(font(11)).horizontalAdvance(pin.label)), py - 7},
                      pin.label, 11);
        }
        const PinRef ref{part.id, pin.id};
        if (!m_pinNets.contains(ref.key())) {
            QPainterPath terminal;
            terminal.addEllipse(end, 2.2, 2.2);
            stroke(terminal);
        }
        m_anchors.insert(ref.key(), {ref, end, dir});
    }
}

void SchematicDrawing::paint(QPainter &painter, const QColor &ink, const QColor &accent,
                             const QString &selectedNet) const {
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::TextAntialiasing);
    const auto draw = [&](const auto &stroke, bool selected) {
        const auto color = selected ? accent.lighter(138) : stroke.net.isEmpty() ? ink : accent;
        painter.setPen(QPen(color, selected ? 3.5 : stroke.net.isEmpty() ? 1.7 : 2.2,
                            Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(stroke.filled ? QBrush(stroke.fillColor.isValid() ? stroke.fillColor : color) : Qt::NoBrush);
        painter.drawPath(stroke.path);
    };
    for (const auto &stroke : m_strokes)
        if (selectedNet.isEmpty() || selectedNet != stroke.net) draw(stroke, false);
    if (!selectedNet.isEmpty())
        for (const auto &stroke : m_strokes)
            if (selectedNet == stroke.net) draw(stroke, true);
    for (const auto &label : m_labels) {
        painter.setFont(font(label.pixels));
        painter.setPen(label.net.isEmpty() ? ink : accent);
        painter.drawText(label.point, label.text);
    }
}

SchematicDrawing::Anchor SchematicDrawing::pinAt(QPointF point, double radius) const {
    Anchor found{};
    for (const auto &entry : m_anchors) {
        const double distance = QLineF(point, entry.point).length();
        if (distance <= radius) { found = entry; radius = distance; }
    }
    return found;
}
QString SchematicDrawing::partAt(QPointF point) const {
    for (auto it = m_parts.crbegin(); it != m_parts.crend(); ++it)
        if (it->second.adjusted(-12., -22., 12., 22.).contains(point)) return it->first;
    return {};
}
QString SchematicDrawing::netAt(QPointF point, double radius) const {
    for (const auto &label : m_labels) if (!label.net.isEmpty()) {
        const QFontMetricsF metrics(font(label.pixels));
        const QRectF box(label.point - QPointF(0, metrics.ascent()), QSizeF(metrics.horizontalAdvance(label.text), metrics.height()));
        if (box.adjusted(-radius,-radius,radius,radius).contains(point)) return label.net;
    }
    QPainterPathStroker hit;
    hit.setWidth(2 * radius);
    for (const auto &stroke : m_strokes)
        if (!stroke.net.isEmpty() && stroke.path.boundingRect().adjusted(-radius,-radius,radius,radius).contains(point) &&
            hit.createStroke(stroke.path).contains(point)) return stroke.net;
    return {};
}
QString SchematicDrawing::netFor(const PinRef &pin) const { return m_pinNets.value(pin.key()); }
QPointF SchematicDrawing::anchor(const PinRef &pin) const { return m_anchors.value(pin.key()).point; }

SchematicDrawing::RouteHit SchematicDrawing::routePointAt(QPointF point, double radius, const QString &net) const {
    RouteHit hit;
    const auto route = m_routes.constFind(net);
    if (route == m_routes.cend()) return hit;
    for (int i = 0; i < route->points.size(); ++i) {
        const auto &item = route->points[i];
        if (!item.terminal.componentId.isEmpty()) continue;
        const double distance = QLineF(point, item.position).length();
        if (distance > radius) continue;
        radius = distance;
        hit = {net, i, item.position};
    }
    return hit;
}

SchematicDrawing::RouteHit SchematicDrawing::routeSegmentAt(QPointF point, double radius, const QString &preferredNet) const {
    RouteHit hit;
    for (auto it = m_routes.cbegin(); it != m_routes.cend(); ++it) {
        for (int i = 0; i < it->segments.size(); ++i) {
            const auto segment = it->segments[i];
            const auto a = it->points[segment.first].position, b = it->points[segment.second].position;
            if (a == b) continue;
            const auto vector = b - a;
            const double fraction = std::clamp(QPointF::dotProduct(point - a, vector) /
                QPointF::dotProduct(vector, vector), 0., 1.);
            const auto onWire = a + fraction * vector;
            const double distance = QLineF(point, onWire).length();
            if (distance > radius || (distance == radius && hit.index >= 0 &&
                (hit.net == preferredNet || (it.key() != preferredNet && it.key() >= hit.net)))) continue;
            radius = distance;
            hit = {it.key(), i, onWire};
        }
    }
    return hit;
}

bool SchematicDrawing::exportSvg(const QString &path, QString *error) const {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return fail(error, file.errorString());
    QXmlStreamWriter xml(&file);
    xml.setAutoFormatting(true);
    xml.writeStartDocument();
    xml.writeStartElement("svg");
    xml.writeDefaultNamespace("http://www.w3.org/2000/svg");
    xml.writeAttribute("viewBox", number(m_bounds.x()) + ' ' + number(m_bounds.y()) + ' ' +
                       number(m_bounds.width()) + ' ' + number(m_bounds.height()));
    xml.writeAttribute("width", number(m_bounds.width()));
    xml.writeAttribute("height", number(m_bounds.height()));
    xml.writeTextElement("title", m_title);
    for (const auto &stroke : m_strokes) {
        QString d;
        for (int i = 0; i < stroke.path.elementCount(); ++i) {
            const auto e = stroke.path.elementAt(i);
            const auto coords = [](auto p) { return number(p.x) + ' ' + number(p.y) + ' '; };
            if (e.isMoveTo()) d += "M " + coords(e);
            else if (e.isLineTo()) d += "L " + coords(e);
            else if (e.type == QPainterPath::CurveToElement && i + 2 < stroke.path.elementCount()) {
                d += "C " + coords(e) + coords(stroke.path.elementAt(i + 1)) + coords(stroke.path.elementAt(i + 2));
                i += 2;
            }
        }
        const QString color = stroke.net.isEmpty() ? "#14262b" : "#21685e";
        xml.writeEmptyElement("path");
        xml.writeAttribute("d", d);
        xml.writeAttribute("stroke", color);
        xml.writeAttribute("fill", stroke.filled ? (stroke.fillColor.isValid() ? stroke.fillColor.name() : color)
                                                : QString("none"));
        xml.writeAttribute("stroke-width", stroke.net.isEmpty() ? "1.7" : "2.2");
        xml.writeAttribute("stroke-linecap", "round");
        xml.writeAttribute("stroke-linejoin", "round");
        if (!stroke.net.isEmpty()) {
            xml.writeAttribute("data-net", stroke.net);
            if (stroke.filled) xml.writeAttribute("data-junction", "true");
        }
    }
    for (const auto &label : m_labels) {
        xml.writeStartElement("text");
        xml.writeAttribute("x", number(label.point.x()));
        xml.writeAttribute("y", number(label.point.y()));
        xml.writeAttribute("font-family", "sans-serif");
        xml.writeAttribute("font-size", QString::number(label.pixels));
        xml.writeAttribute("fill", label.net.isEmpty() ? "#14262b" : "#21685e");
        xml.writeCharacters(label.text);
        xml.writeEndElement();
    }
    xml.writeEndElement();
    xml.writeEndDocument();
    if (xml.hasError() || !file.commit()) return fail(error, "Не удалось сохранить SVG: " + file.errorString());
    return true;
}

bool SchematicDrawing::exportPdf(const QString &path, QString *error) const {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return fail(error, file.errorString());
    {
        QPdfWriter pdf(&file);
        pdf.setTitle(m_title);
        pdf.setCreator("RoboMost");
        pdf.setResolution(144);
        pdf.setPageSize(QPageSize(QPageSize::A4));
        pdf.setPageOrientation(m_bounds.width() > m_bounds.height() ? QPageLayout::Landscape : QPageLayout::Portrait);
        pdf.setPageMargins(QMarginsF(10.,10.,10.,10.), QPageLayout::Millimeter);
        QPainter painter(&pdf);
        if (!painter.isActive()) return fail(error, "Не удалось создать PDF.");
        const auto view = painter.viewport();
        const double scale = std::min(view.width() / m_bounds.width(), view.height() / m_bounds.height());
        painter.translate((view.width() - m_bounds.width() * scale) / 2.,
                          (view.height() - m_bounds.height() * scale) / 2.);
        painter.scale(scale, scale);
        painter.translate(-m_bounds.topLeft());
        paint(painter, QColor("#14262b"), QColor("#21685e"));
    }
    if (!file.commit()) return fail(error, file.errorString());
    return true;
}
}
