#pragma once
#include "../sim/World.h"
#include <QJsonArray>
#include <array>
#include <cmath>

namespace studio {
// Bounded straight-line controller. Each invocation samples the current World,
// writes motor commands in order and leaves the physics clock to the scheduler.
struct ControlScan {
    QJsonArray instructions, inputs, outputs, result;
    int remaining = 0;
    double period = 0;

    bool load(const QJsonArray &args) {
        if (args.size()!=5) return false;
        period=args.at(0).toDouble();
        remaining=args.at(1).toInt();
        instructions=args.at(2).toArray();
        inputs=args.at(3).toArray();
        outputs=args.at(4).toArray();
        return remaining>=1 && remaining<=16 && period>=.001 && period<=.004 &&
               remaining*period<=.016001 && !instructions.empty() && instructions.size()<=96 &&
               inputs.size()<=96 && outputs.size()<=24;
    }

    bool execute(World &world, int id, QString &error) {
        std::array<double,96> values{};
        int n=0;
        for (const auto &encoded:std::as_const(instructions)) {
            const auto op=encoded.toArray();
            if (op.size()!=2 && op.size()!=3) return false;
            const auto name=op.at(0).toString();
            const auto a=op.at(1).toInt(-1);
            const auto b=op.size()==3 ? op.at(2).toInt(-1) : -1;
            double v=0;
            if (name=="light") {
                const auto light=world.zmCommand(id,"read",{a,"light"},&error);
                if (!error.isEmpty() || !light.isDouble()) return false;
                v=light.toDouble();
            } else if (name=="num" && op.at(1).isDouble()) v=op.at(1).toDouble();
            else if (name=="in" && a>=0 && a<inputs.size() && inputs.at(a).isDouble()) v=inputs.at(a).toDouble();
            else if (name=="motor" && b>=0 && b<n) {
                world.zmCommand(id,"motor",{a,values[b]},&error);
                if (!error.isEmpty()) return false;
            } else if (a>=0 && b>=0 && a<n && b<n) {
                if (name=="+") v=values[a]+values[b];
                else if (name=="-") v=values[a]-values[b];
                else if (name=="*") v=values[a]*values[b];
                else if (name=="/" && values[b]!=0) v=values[a]/values[b];
                else return false;
            } else return false;
            if (!std::isfinite(v)) return false;
            values[n++]=v;
        }
        if (--remaining==0) {
            for (const auto &reg:std::as_const(outputs)) {
                const int idx=reg.toInt(-1);
                if (idx<0 || idx>=n) return false;
                result.append(values[idx]);
            }
        }
        return true;
    }
};
}
