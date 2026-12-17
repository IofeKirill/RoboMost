#include "CircuitSolver.h"
#include "ComponentCatalog.h"
#include "CircuitConnectivity.h"
#include "DamageProfiles.h"
#include <QHash>
#include <QQueue>
#include <QSet>
#include <QVector>
#include <QScopedValueRollback>
#include <algorithm>
#include <cmath>

namespace studio { namespace arduino {
namespace {
struct UnionFind {
    QVector<int> parent;
    int add() { const int n=parent.size(); parent.append(n); return n; }
    int root(int a) { while(parent[a]!=a) { parent[a]=parent[parent[a]]; a=parent[a]; } return a; }
    void join(int a,int b) { a=root(a); b=root(b); if(a!=b) parent[b]=a; }
};
struct Element { const CircuitComponent *component; const ComponentDefinition *definition; QJsonObject parameters; };
struct Source { int a,b; double voltage; QString name; double resistance=0; QString owner,plus,minus; double currentLimit=0; };
double number(const QJsonObject &p,const char *key,double fallback) { return p.value(QLatin1String(key)).toDouble(fallback); }
bool finiteParameter(const QJsonObject &p,const char *key,double fallback,double minimum,bool positive=true) {
    if(p.contains(QLatin1String(key))&&!p.value(QLatin1String(key)).isDouble()) return false;
    const double v=number(p,key,fallback); return std::isfinite(v) && (positive ? v>minimum : v>=minimum);
}
bool linearSolve(QVector<QVector<double>> a,QVector<double> b,QVector<double> *solution) {
    const int n=b.size();
    for(int col=0;col<n;++col) {
        int pivot=col;
        for(int row=col+1;row<n;++row) if(std::abs(a[row][col])>std::abs(a[pivot][col])) pivot=row;
        if(std::abs(a[pivot][col])<1e-18) return false;
        if(pivot!=col) { a.swapItemsAt(pivot,col); b.swapItemsAt(pivot,col); }
        for(int row=col+1;row<n;++row) {
            const double scale=a[row][col]/a[col][col];
            if(scale==0) continue;
            a[row][col]=0;
            for(int j=col+1;j<n;++j) a[row][j]-=scale*a[col][j];
            b[row]-=scale*b[col];
        }
    }
    solution->fill(0,n);
    for(int row=n-1;row>=0;--row) {
        double value=b[row]; for(int j=row+1;j<n;++j) value-=a[row][j]*(*solution)[j];
        (*solution)[row]=value/a[row][row]; if(!std::isfinite((*solution)[row])) return false;
    }
    return true;
}
}
// An output PWM signal repeatedly visits the same DC operating points. Cache
// only memoryless circuits. Thermal damage is integrated on every visit.
static bool sameWiring(const CircuitDocument &a,const CircuitDocument &b) {
    if(a.physicalContactsEnabled!=b.physicalContactsEnabled||a.boardId!=b.boardId||
       a.components.size()!=b.components.size()||a.wires.size()!=b.wires.size())return false;
    for(int i=0;i<a.components.size();++i){
        const auto &x=a.components[i],&y=b.components[i];
        if(x.id!=y.id||x.typeId!=y.typeId||x.version!=y.version||x.rotation!=y.rotation||
           x.position.x()!=y.position.x()||x.position.y()!=y.position.y()||x.parameters!=y.parameters)return false;
    }
    for(int i=0;i<a.wires.size();++i){
        const auto &x=a.wires[i],&y=b.wires[i];
        if(x.id!=y.id||!(x.from==y.from)||!(x.to==y.to)||x.route!=y.route)return false;
    }
    return true;
}
struct CircuitSolver::DriveFrame {
    QMap<QString,double> drives,pullups,sourceCurrents;
    QMap<QString,DamageProfile> components,wires;
    CircuitResult result;
};
void CircuitSolver::reset() { driveFrames_.clear(); driveCircuit_={}; capacitorVoltages_.clear(); inductorCurrents_.clear(); previousVoltages_.clear(); lastExternalDrives_.clear(); lastExternalPullups_.clear(); previousSourceCurrents_.clear(); modelMemory_.clear(); wireDamage_.clear(); elapsedTime_=0; }
CircuitResult CircuitSolver::settle(const CircuitDocument &document, const QMap<QString,double> &externalDrives,
                                    const QMap<QString,double> &externalPullups) {
    QScopedValueRollback<bool> hold(holdingReactiveState_, true);
    return solve(document, externalDrives, 0, externalPullups);
}
CircuitResult CircuitSolver::solve(const CircuitDocument &document,const QMap<QString,double> &externalDrives,double dt,
                                   const QMap<QString,double> &externalPullups) {
    CircuitResult result;
    if(!std::isfinite(dt)||dt<0) { result.error=QStringLiteral("Некорректный шаг расчёта схемы."); return result; }
    QSharedPointer<DriveFrame> capture;
    const auto staticCircuit = [&] {
        bool board=false;
        for (const auto &part:document.components) {
            const auto *def=ComponentCatalog::find(part.typeId);
            if(!def || part.typeId=="ac-source")return false;
            const auto &m=def->model;
            if(m=="arduino")board=true;
            else if(m!="breadboard"&&m!="ground"&&m!="voltage-source"&&m!="resistor"&&
                    m!="analog-bjt-npn"&&m!="analog-bjt-pnp"&&m!="analog-darlington"&&
                    m!="peripheral-lamp"&&m!="led"&&m!="oscilloscope"&&m!="junction"&&
                    m!="diode"&&m!="zener")return false;
        }
        return board;
    };
    if(staticCircuit()) {
        if(!sameWiring(driveCircuit_,document)){driveFrames_.clear();driveCircuit_=document;}
        for(const auto &frame:driveFrames_) {
            if(frame->drives!=externalDrives||frame->pullups!=externalPullups)continue;
            bool failedNow=false;
            for(auto it=frame->components.cbegin();it!=frame->components.cend();++it)
                failedNow|=updateDamage(modelMemory_[it.key()],it.value(),dt);
            for(auto it=frame->wires.cbegin();it!=frame->wires.cend();++it)
                failedNow|=updateDamage(wireDamage_[it.key()],it.value(),dt);
            elapsedTime_+=dt;
            if(failedNow){
                driveFrames_.clear();
                return settle(document,externalDrives,externalPullups);
            }
            previousSourceCurrents_=frame->sourceCurrents;
            previousVoltages_=frame->result.voltages;
            lastExternalDrives_=externalDrives;
            lastExternalPullups_=externalPullups;
            return frame->result;
        }
        capture=QSharedPointer<DriveFrame>::create();
        capture->drives=externalDrives;capture->pullups=externalPullups;
    } else {
        if(!driveFrames_.isEmpty()){ driveFrames_.clear(); driveCircuit_={}; }
    }
    UnionFind sets; QHash<QString,int> endpoints; QList<Element> elements;
    int totalPins=0;
    for(const auto &c:document.components) {
        const auto *d=ComponentCatalog::find(c.typeId);
        if(!d || !d->implemented || c.version!=d->version) {
            result.error=QStringLiteral("Для компонента «%1» нет модели версии %2: %3").arg(d?d->name:c.typeId).arg(c.version).arg(d?d->status:QStringLiteral("неизвестный компонент")); return result;
        }
        QJsonObject p=d->defaults; for(auto i=c.parameters.constBegin();i!=c.parameters.constEnd();++i) p.insert(i.key(),i.value());
        for (auto parameter=p.constBegin();parameter!=p.constEnd();++parameter) {
            if (parameter.value().isDouble() && !std::isfinite(parameter.value().toDouble())) {
                result.error=QStringLiteral("Параметр «%1» детали «%2» должен быть конечным числом.").arg(parameter.key(),d->name);
                return result;
            }
        }
        totalPins+=d->pins.size();
        if(totalPins>20000) { result.error=QStringLiteral("Слишком много контактов схемы: предел 20000."); return result; }
        if(d->model=="breadboard") for(const auto &key:QStringList{"rows","railSplitAt","rails","railHoles"}) {
            if(p.value(key)!=d->defaults.value(key)) { result.error=QStringLiteral("Топология макетной платы задаётся её моделью и не может изменяться параметрами."); return result; }
        }
        elements.append({&c,d,p});
        for(const auto &pin:d->pins) {
            const auto key=PinRef{c.id,pin.id}.key();
            if(endpoints.contains(key)) { result.error=QStringLiteral("Повторяется идентификатор компонента: ")+c.id; return result; }
            endpoints.insert(key,sets.add());
        }
    }
    auto endpoint=[&](const CircuitComponent &c,const QString &pin) { return endpoints.value(PinRef{c.id,pin}.key(),-1); };
    for(const auto &w:document.wires) {
        const int a=endpoints.value(w.from.key(),-1),b=endpoints.value(w.to.key(),-1);
        if(a<0||b<0) { result.error=QStringLiteral("Провод %1 подключён к отсутствующему выводу.").arg(w.id); return result; }
    }
    QMap<QString,bool> resistancePowered;
    CircuitDocument passiveProbeDocument=document;QStringList resistanceMeters;
    for(const auto &e:elements)if(e.definition->model=="multimeter"&&e.parameters.value("mode").toString("voltage")=="resistance") {
        resistanceMeters.append(e.component->id);
        passiveProbeDocument.component(e.component->id)->parameters["mode"]="voltage";
    }
    if(!resistanceMeters.isEmpty()) {
        CircuitSolver passiveProbe;
        const auto baseline=passiveProbe.solve(passiveProbeDocument,externalDrives,0,externalPullups);
        for(const auto &id:resistanceMeters)
            resistancePowered[id]=!baseline.success||std::abs(baseline.voltages.value(PinRef{id,"p"}.key())-baseline.voltages.value(PinRef{id,"n"}.key()))>.01;
    }
    const auto failed=[&](const QString &id) { return modelMemory_.value(id).numbers.value("damage/failed")>0; };
    CircuitDocument conductingDocument=document;
    for(int i=conductingDocument.wires.size()-1;i>=0;--i)
        if(wireDamage_.value(conductingDocument.wires[i].id).numbers.value("damage/failed")>0) conductingDocument.wires.removeAt(i);
    // Wire paths, physical insertion and editor hover all use one contact graph.
    const auto conductingLinks=CircuitConnectivity::conductiveLinks(conductingDocument);
    QVector<QPair<int,int>> linkEndpoints(conductingLinks.size(),{-1,-1});
    for (int linkIndex=0;linkIndex<conductingLinks.size();++linkIndex) {
        const auto &link=conductingLinks[linkIndex];
        if(linkIndex>=conductingDocument.wires.size() && link.first.componentId==link.second.componentId && failed(link.first.componentId)) continue;
        const int a = endpoints.value(link.first.key(), -1), b = endpoints.value(link.second.key(), -1);
        if (a >= 0 && b >= 0) { sets.join(a, b);linkEndpoints[linkIndex]={a,b}; }
    }
    int reference = -1;
    for (const auto &e : elements) if (e.definition->model == "ground") {
        reference = endpoint(*e.component, "gnd"); break;
    }
    if(reference<0) for(const auto &e:elements) if(e.definition->model=="arduino") { reference=endpoint(*e.component,"GND"); break; }
    if(reference<0) for(const auto &e:elements) if(e.definition->model=="voltage-source"||e.definition->model=="signal-generator"||e.definition->model=="analog-solar-cell") { reference=endpoint(*e.component,"n"); break; }
    if(reference<0) for(const auto &e:elements) if(e.definition->model.startsWith("peripheral-microbit")&&e.parameters.value("usbPowered").toBool(true)) { reference=endpoint(*e.component,"GND"); break; }
    if(reference<0)for(const auto &e:elements)if(e.definition->model=="multimeter") {reference=endpoint(*e.component,"n");break;}
    if(endpoints.isEmpty()) { result.success=true; return result; }
    if(reference<0) {
        result.error=QStringLiteral("Добавь землю или источник питания: у схемы нет опорного потенциала."); return result;
    }
    reference=sets.root(reference);
    // An unused breadboard strip has no stamped element and is fixed at zero
    // only by gmin. Eliminating those isolated rows gives exactly the same
    // solution while avoiding a dense matrix for hundreds of empty sockets.
    QSet<int> activeRoots;
    for(const auto &e:elements)if(e.definition->model!="breadboard")
        for(const auto &pin:e.definition->pins)activeRoots.insert(sets.root(endpoint(*e.component,pin.id)));
    for(auto it=externalDrives.cbegin();it!=externalDrives.cend();++it)if(endpoints.contains(it.key()))activeRoots.insert(sets.root(endpoints.value(it.key())));
    for(auto it=externalPullups.cbegin();it!=externalPullups.cend();++it)if(endpoints.contains(it.key()))activeRoots.insert(sets.root(endpoints.value(it.key())));
    QHash<int,int> nodeForRoot; nodeForRoot.insert(reference,-1); int count=0;
    for(auto i=endpoints.constBegin();i!=endpoints.constEnd();++i) {
        const int root=sets.root(i.value());
        if(!nodeForRoot.contains(root))nodeForRoot.insert(root,activeRoots.contains(root)?count++:-1);
    }
    auto node=[&](const CircuitComponent &c,const QString &pin) { const int index=endpoint(c,pin); return index<0?-2:nodeForRoot.value(sets.root(index),-2); };
    auto pinNode=[&](const QString &pin) { const int index=endpoints.value(pin,-1); return index<0?-2:nodeForRoot.value(sets.root(index),-2); };
    QList<Source> sources;
    auto addSource=[&](int a,int b,double v,const QString &name,double resistance=0,const QString &owner=QString(),const QString &plus=QStringLiteral("p"),const QString &minus=QStringLiteral("n"),double currentLimit=0) {
        if(a==b&&resistance==0) {
            if(std::abs(v)>1e-9) {
                // A timed run measures overload rather than aborting before damage
                // can occur. DC editing retains its clear short-circuit diagnosis.
                if(currentLimit>0) { /* Explicit current-limited bench short: CC mode below. */ }
                else if(dt>0 || holdingReactiveState_) resistance=.1;
                else { result.error=QStringLiteral("Короткое замыкание источника питания «%1».").arg(name);return; }
            } else return;
        }
        for(auto &s:sources) {
            const bool same=s.a==a&&s.b==b,opposite=s.a==b&&s.b==a;
            if(same&&s.resistance==resistance&&resistance==0&&std::abs(s.voltage-v)<1e-9)return;
            if((dt>0||holdingReactiveState_)&&(same||opposite)&&std::abs(s.voltage-(same?v:-v))>1e-9) {
                if(s.resistance==0)s.resistance=.1;
                if(resistance==0)resistance=.1;
            }
        }
        sources.append({a,b,v,name,resistance,owner.isEmpty()?name:owner,plus,minus,currentLimit});
    };
    for(const auto &e:elements) {
        const auto &c=*e.component; const auto m=e.definition->model; const auto &p=e.parameters;
        if((m=="resistor"||m=="potentiometer")&&!finiteParameter(p,"resistance",1000,0)) result.error=QStringLiteral("Сопротивление должно быть положительным: ")+c.id;
        if(m=="resistor"&&p.contains("powerRating")&&!finiteParameter(p,"powerRating",5,0)) result.error=QStringLiteral("Допустимая мощность резистора должна быть положительной: ")+c.id;
        if(m=="capacitor"&&!finiteParameter(p,"capacitance",1e-6,0)) result.error=QStringLiteral("Ёмкость должна быть положительной: ")+c.id;
        if(m=="inductor"&&!finiteParameter(p,"inductance",0.001,0)) result.error=QStringLiteral("Индуктивность должна быть положительной: ")+c.id;
        if(failed(c.id)) continue;
        if(m=="inductor"&&dt==0&&!holdingReactiveState_) addSource(node(c,"p"),node(c,"n"),0,c.id);
        if(m=="capacitor"&&dt==0&&holdingReactiveState_) {
            addSource(node(c,"p"),node(c,"n"),capacitorVoltages_.value(c.id,number(p,"initialVoltage",0)),c.id);
        }
        if((m=="led"||m=="diode"||m=="zener")&&(!finiteParameter(p,"forwardVoltage",m=="led"?2:0.7,0,false)||!finiteParameter(p,"onResistance",10,0))) result.error=QStringLiteral("Некорректные параметры диода: ")+c.id;
        if(m=="zener"&&!finiteParameter(p,"zenerVoltage",5.1,0)) result.error=QStringLiteral("Напряжение стабилизации должно быть положительным: ")+c.id;
        if(m=="potentiometer"&&(!std::isfinite(number(p,"position",0.5))||number(p,"position",0.5)<0||number(p,"position",0.5)>1)) result.error=QStringLiteral("Положение потенциометра должно быть в диапазоне 0…1.");
        if(m=="voltage-source") {
            double v=ComponentCatalog::fixedBattery(c.typeId) ? number(e.definition->defaults,"voltage",5) : number(p,"voltage",5);
            if(c.typeId=="ac-source") {
                const double rms=number(p,"rmsVoltage",220);
                if(!finiteParameter(p,"rmsVoltage",220,0,false)||rms>220) {
                    result.error=QStringLiteral("Действующее напряжение должно быть от 0 до 220 В.");
                    return result;
                }
                v=rms*std::sqrt(2.0)*std::sin(std::remainder(elapsedTime_+dt,.02)*314.1592653589793);
            }
            const double limit=c.typeId=="voltage-source"?number(p,"currentLimit",2):0;
            if(!std::isfinite(v)||std::abs(v)>100000)result.error=QStringLiteral("Недопустимое напряжение источника: ")+c.id;
            else if(c.typeId=="voltage-source"&&(!finiteParameter(p,"currentLimit",2,0)||limit>1000))result.error=QStringLiteral("Ограничение тока должно быть положительным: ")+c.id;
            else if(p.value("enabled").toBool(true))addSource(node(c,"p"),node(c,"n"),v,c.id,0,c.id,"p","n",limit);
        }
        if(m=="multimeter"&&!QStringList{"voltage","current","resistance","rms"}.contains(p.value("mode").toString("voltage")))result.error=QStringLiteral("Мультиметр: выбери напряжение, ток или сопротивление.");
        if(m=="signal-generator"&&p.value("enabled").toBool(true)) {
            const double frequency=number(p,"frequency",1),amplitude=number(p,"amplitude",2.5),offset=number(p,"offset",2.5),resistance=number(p,"outputResistance",50);
            const auto waveform=p.value("waveform").toString("sine");
            if(!finiteParameter(p,"frequency",1,0)||frequency>1e8||!finiteParameter(p,"amplitude",2.5,0,false)||amplitude>100000||
               !std::isfinite(offset)||std::abs(offset)>100000||!finiteParameter(p,"outputResistance",50,0,false)||!QStringList{"sine","square","triangle"}.contains(waveform))
                result.error=QStringLiteral("Недопустимые параметры генератора сигналов.");
            else {
                const double phase=(elapsedTime_+dt)*frequency;
                const double fraction=phase-std::floor(phase);
                const double wave=waveform=="square"?(fraction<0.5?1:-1):waveform=="triangle"?1-4*std::abs(fraction-0.5):std::sin(phase*6.2831853071795864769);
                addSource(node(c,"p"),node(c,"n"),offset+amplitude*wave,c.id,resistance);
            }
        }
        if(m=="arduino"&&p.value("usbPowered").toBool(true)) {
            const QString expected=document.boardId=="mega"?"arduino-mega":document.boardId.startsWith("nano")?"arduino-nano":"arduino-uno";
            if(c.typeId!=expected) result.error=QStringLiteral("Плата на схеме не совпадает с выбранным профилем Arduino.");
            // An externally driven power rail must be measured before damage
            // evaluation. Two conflicting ideal sources made the DC preview
            // singular and prevented the timed damage model from starting.
            bool externalRail=false;
            for(const auto &supply:elements) {
                if(supply.component->id==c.id || supply.definition->model!="voltage-source" ||
                   !supply.parameters.value("enabled").toBool(true) || failed(supply.component->id)) continue;
                const auto &source=*supply.component;
                externalRail |= (node(source,"p")==node(c,"5V") && node(source,"n")==node(c,"GND")) ||
                                (node(source,"n")==node(c,"5V") && node(source,"p")==node(c,"GND"));
            }
            if(!externalRail) addSource(node(c,"5V"),node(c,"GND"),5,c.id+"/5V",0,c.id,"5V","GND");
            addSource(node(c,"3V3"),node(c,"GND"),3.3,c.id+"/3V3",0,c.id,"3V3","GND");
        }
    }
    for(auto i=externalDrives.constBegin();i!=externalDrives.constEnd();++i) {
        if(pinNode(i.key())< -1||!std::isfinite(i.value())) result.error=QStringLiteral("Недопустимый контакт внешнего сигнала: ")+i.key();
    }
    for(auto i=externalPullups.constBegin();i!=externalPullups.constEnd();++i) {
        if(pinNode(i.key())< -1||!std::isfinite(i.value())) result.error=QStringLiteral("Недопустимый контакт подтяжки: ")+i.key();
    }
    if(!result.error.isEmpty()) return result;
    const int dimension=count+sources.size();
    if(dimension>1200) { result.error=QStringLiteral("Схема превышает ограничение текущего решателя: 1200 узлов."); return result; }
    QVector<double> estimate(dimension,0),solution;
    for(auto i=endpoints.constBegin();i!=endpoints.constEnd();++i) { const int n=nodeForRoot.value(sets.root(i.value())); if(n>=0) estimate[n]=previousVoltages_.value(i.key(),0); }
    for(int i=0;i<sources.size();++i)estimate[count+i]=previousSourceCurrents_.value(sources[i].name,0);
    auto value=[&](const QVector<double> &v,int n) { return n<0?0.0:v[n]; };
    using Matrix=QVector<QVector<double>>;
    bool needsLineSearch=false;
    for(const auto &e:elements) {
        const auto model=e.definition->model;
        if(model.startsWith("stepper-") || model=="analog-opamp"||model.startsWith("analog-mosfet-")||model.startsWith("analog-bjt-")||model=="analog-darlington"||model=="analog-optocoupler"||model=="analog-regulator") needsLineSearch=true;
    }
    bool measuringCurrents=false;
    QMap<QString,QMap<QString,double>> terminalCurrents;
    const auto assemble=[&](const QVector<double> &working,Matrix &a,QVector<double> &b) {
        a=QVector<QVector<double>>(dimension,QVector<double>(dimension,0)); b=QVector<double>(dimension,0);
        // A very small conductance anchors otherwise unused contacts, without creating visible power.
        for(int n=0;n<count;++n) a[n][n]=1e-12;
        auto resistor=[&](int na,int nb,double g) { if(na>=0) a[na][na]+=g; if(nb>=0) a[nb][nb]+=g; if(na>=0&&nb>=0) { a[na][nb]-=g; a[nb][na]-=g; } };
        auto current=[&](int na,int nb,double amps) { if(na>=0) b[na]-=amps; if(nb>=0) b[nb]+=amps; };
        auto transconductance=[&](int na,int nb,int ca,int cb,double gm) {
            if(na>=0&&ca>=0) a[na][ca]+=gm;
            if(na>=0&&cb>=0) a[na][cb]-=gm;
            if(nb>=0&&ca>=0) a[nb][ca]-=gm;
            if(nb>=0&&cb>=0) a[nb][cb]+=gm;
        };
        for(int i=0;i<sources.size();++i) {
            const auto &s=sources[i];const int k=count+i;
            if(s.a>=0)a[s.a][k]+=1;if(s.b>=0)a[s.b][k]-=1;
            const double amps=working[k],terminal=value(working,s.a)-value(working,s.b)-s.resistance*amps;
            double limited=0;bool currentMode=false;
            if(s.currentLimit>0) {
                const double tolerance=std::max(1e-12,s.currentLimit*1e-8);
                if(s.a==s.b&&std::abs(s.voltage)>1e-12) {limited=-std::copysign(s.currentLimit,s.voltage);currentMode=true;}
                else if(amps < -s.currentLimit-tolerance || (amps<=-s.currentLimit+tolerance&&terminal<s.voltage-1e-8)) {limited=-s.currentLimit;currentMode=true;}
                else if(amps > s.currentLimit+tolerance || (amps>=s.currentLimit-tolerance&&terminal>s.voltage+1e-8)) {limited=s.currentLimit;currentMode=true;}
            }
            if(currentMode) {a[k][k]=1;b[k]=limited;}
            else {if(s.a>=0)a[k][s.a]+=1;if(s.b>=0)a[k][s.b]-=1;a[k][k]=-s.resistance;b[k]=s.voltage;}
        }
        for(const auto &e:elements) {
            const auto &c=*e.component; const auto m=e.definition->model; const auto &p=e.parameters;
            if(failed(c.id)) continue;
            auto record=[&](const QString &pa,const QString &pb,double amps) {
                if(measuringCurrents) {terminalCurrents[c.id][pa]+=amps;terminalCurrents[c.id][pb]-=amps;}
            };
            auto branch=[&](const QString &pa,const QString &pb,double g) {
                resistor(node(c,pa),node(c,pb),g);record(pa,pb,g*(value(working,node(c,pa))-value(working,node(c,pb))));
            };
            auto flow=[&](const QString &pa,const QString &pb,double amps) {
                current(node(c,pa),node(c,pb),amps);record(pa,pb,amps);
            };
            if(m=="resistor") branch("a","b",1/number(p,"resistance",1000));
            else if(m=="multimeter"&&p.value("mode").toString("voltage")=="resistance"&&!resistancePowered.value(c.id)) {
                branch("p","n",.001);flow("p","n",-.001); // Bounded 1 V / 1 kOhm test battery.
            }
            else if(m=="multimeter"||m=="ammeter"||m=="oscilloscope")branch("p","n",
                m=="ammeter"||(m=="multimeter"&&p.value("mode").toString("voltage")=="current")?100.0:m=="oscilloscope"?1e-6:1e-7);
            else if(m=="switch") branch("a","b",p.value("closed").toBool(false)?1/0.05:1e-12);
            else if(m=="potentiometer") { const double r=number(p,"resistance",10000),position=number(p,"position",0.5); branch("a","w",1/std::max(0.01,r*position)); branch("w","b",1/std::max(0.01,r*(1-position))); }
            else if(m=="led"||m=="diode"||m=="zener") {
                const int na=node(c,"p"),nb=node(c,"n"); const double vf=number(p,"forwardVoltage",m=="led"?2:0.7),ron=number(p,"onResistance",10);
                if(value(working,na)-value(working,nb)>vf) { branch("p","n",1/ron); flow("p","n",-vf/ron); }
                else if(m=="zener"&&value(working,na)-value(working,nb)<-number(p,"zenerVoltage",5.1)) { branch("p","n",1/ron); flow("p","n",number(p,"zenerVoltage",5.1)/ron); }
                else branch("p","n",1e-10);
            } else if(m=="capacitor"&&dt>0) {
                const double g=number(p,"capacitance",1e-6)/dt;
                branch("p","n",g);
                flow("p","n",-g*capacitorVoltages_.value(c.id,number(p,"initialVoltage",0)));
            } else if(m=="inductor"&&dt>0) {
                branch("p","n",dt/number(p,"inductance",0.001));
                flow("p","n",inductorCurrents_.value(c.id,number(p,"initialCurrent",0)));
            } else if(m=="inductor"&&holdingReactiveState_) {
                flow("p","n",inductorCurrents_.value(c.id,number(p,"initialCurrent",0)));
            } else if(m.startsWith("logic-")) {
                const int gnd=node(c,"GND"),vcc=node(c,"VCC"); const double supply=value(working,vcc)-value(working,gnd);
                const bool av=value(working,node(c,"A"))-value(working,gnd)>supply*0.5;
                const bool bv=m=="logic-not"?false:value(working,node(c,"B"))-value(working,gnd)>supply*0.5;
                bool output=false;
                if(m=="logic-not") output=!av; else if(m=="logic-and") output=av&&bv; else if(m=="logic-or") output=av||bv;
                else if(m=="logic-nand") output=!(av&&bv); else if(m=="logic-nor") output=!(av||bv); else if(m=="logic-xor") output=av!=bv;
                if(supply>=2&&supply<=6) { branch("Y","GND",1.0/25); flow("Y","GND",-(output?supply:0)/25); }
            }
            CircuitModelContext context{c,*e.definition,p,dt,elapsedTime_+dt,modelMemory_[c.id],result,
                [&](const QString &pin) { return value(working,node(c,pin)); },
                [&](const QString &pa,const QString &pb,double g) { if(std::isfinite(g)) branch(pa,pb,g); else result.error=QStringLiteral("Некорректная проводимость модели: ")+c.id; },
                [&](const QString &pa,const QString &pb,double amps) { if(std::isfinite(amps)) flow(pa,pb,amps); else result.error=QStringLiteral("Некорректный ток модели: ")+c.id; },
                [&](const QString &pa,const QString &pb,const QString &pc,const QString &pd,double gm) { if(std::isfinite(gm)) {transconductance(node(c,pa),node(c,pb),node(c,pc),node(c,pd),gm);record(pa,pb,gm*(value(working,node(c,pc))-value(working,node(c,pd))));} else result.error=QStringLiteral("Некорректный управляемый источник: ")+c.id; },
                &document};
            stampAnalogModel(context);
            stampDigitalModel(context);
            stampPeripheralModel(context);
            stampStepperModel(context);
            if(!result.error.isEmpty()) return false;
        }
        for(auto i=externalDrives.constBegin();i!=externalDrives.constEnd();++i) { if(failed(i.key().section(':',0,0)))continue; const int n=pinNode(i.key()); resistor(n,-1,1.0/25); current(n,-1,-i.value()/25); }
        for(auto i=externalPullups.constBegin();i!=externalPullups.constEnd();++i) { if(failed(i.key().section(':',0,0)))continue; const int n=pinNode(i.key()); resistor(n,-1,1.0/30000); current(n,-1,-i.value()/30000); }
        return result.error.isEmpty();
    };
    const auto residual=[](const Matrix &a,const QVector<double> &point,const QVector<double> &b) {
        double largest=0;
        for(int row=0;row<b.size();++row) {
            double error=-b[row];
            for(int col=0;col<point.size();++col) error+=a[row][col]*point[col];
            largest=std::max(largest,std::abs(error));
        }
        return largest;
    };
    // A regulated stepper is a constant-power load above UVLO. When a bench
    // supply enters CC, ordinary Newton can follow its unphysical high-voltage
    // branch beyond the supply setting. Seed only that affected supply near
    // the driver's continuous UVLO envelope and continue on the low-V branch.
    QMap<int,double> stepperSupplyMinimum;
    for(const auto &e:elements) {
        const auto model=e.definition->model;
        if(model!="stepper-a4988"&&model!="stepper-drv8825"&&model!="stepper-s2210")continue;
        const int supplyNode=node(*e.component,model=="stepper-s2210"?"VM":"VMOT");
        for(int i=0;i<sources.size();++i)if(sources[i].a==supplyNode&&sources[i].currentLimit>0) {
            const double minimum=model=="stepper-s2210"?4.5:model=="stepper-drv8825"?8.2:8.0;
            stepperSupplyMinimum[i]=std::min(stepperSupplyMinimum.value(i,minimum),minimum);
        }
    }
    QSet<int> seededStepperSupplies;
    bool converged=false;
    for(int iteration=0;iteration<100;++iteration) {
        Matrix a;QVector<double> b;
        if(!assemble(estimate,a,b)) return result;
        if(!linearSolve(a,b,&solution)) { result.error=QStringLiteral("Сеть не имеет однозначного решения: проверь соединения и конфликтующие источники питания."); return result; }
        bool reseeded=false;
        for(auto it=stepperSupplyMinimum.cbegin();it!=stepperSupplyMinimum.cend();++it) {
            const int index=it.key();const auto &source=sources[index];
            if(seededStepperSupplies.contains(index)||source.a<0||source.voltage<=it.value()+.1)continue;
            const double proposed=value(solution,source.a)-value(solution,source.b);
            if(proposed>source.voltage+.05 && estimate[count+index]<=-source.currentLimit+std::max(1e-12,source.currentLimit*1e-8)) {
                estimate[source.a]=value(estimate,source.b)+it.value()+.3;
                estimate[count+index]=-source.currentLimit;
                seededStepperSupplies.insert(index);reseeded=true;
            }
        }
        if(reseeded)continue;
        double change=0;for(int i=0;i<dimension;++i)change=std::max(change,std::abs(solution[i]-estimate[i]));
        if(change<1e-7) { estimate=solution;converged=true;break; }
        if(needsLineSearch) {
            const double before=residual(a,estimate,b);
            const auto fullStep=solution;
            double alpha=1;
            for(int trial=0;trial<24;++trial) {
                for(int i=0;i<dimension;++i) solution[i]=estimate[i]+alpha*(fullStep[i]-estimate[i]);
                Matrix candidateMatrix;QVector<double> candidateRhs;
                if(!assemble(solution,candidateMatrix,candidateRhs)) return result;
                const double after=residual(candidateMatrix,solution,candidateRhs);
                if(after<before || after<1e-12 || alpha<1e-7) break;
                alpha*=.5;
            }
        }
        estimate=solution;
    }
    if(!converged) { result.error=QStringLiteral("Не удалось найти устойчивую рабочую точку схемы. Проверь обратные связи и питание."); return result; }
    measuringCurrents=true;
    { Matrix measuredMatrix;QVector<double> measuredRhs; if(!assemble(solution,measuredMatrix,measuredRhs))return result; }
    for(int i=0;i<sources.size();++i) {
        const auto &source=sources[i];
        terminalCurrents[source.owner][source.plus]+=solution[count+i];
        terminalCurrents[source.owner][source.minus]-=solution[count+i];
    }
    for(auto it=externalDrives.cbegin();it!=externalDrives.cend();++it) if(!failed(it.key().section(':',0,0))) {
        const double amps=(value(solution,pinNode(it.key()))-it.value())/25.0;
        terminalCurrents[it.key().section(':',0,0)][it.key().section(':',1)]+=amps;
        terminalCurrents[it.key().section(':',0,0)]["GND"]-=amps;
    }
    for(auto it=terminalCurrents.cbegin();it!=terminalCurrents.cend();++it)
        for(auto pin=it.value().cbegin();pin!=it.value().cend();++pin)result.pinCurrents[PinRef{it.key(),pin.key()}.key()]=pin.value();
    for(auto i=endpoints.constBegin();i!=endpoints.constEnd();++i) result.voltages.insert(i.key(),value(solution,nodeForRoot.value(sets.root(i.value()))));
    for(int i=0;i<sources.size();++i) result.currents.insert(sources[i].name,solution[count+i]);
    for(const auto &e:elements) {
        const auto &c=*e.component; const auto m=e.definition->model; const auto &p=e.parameters;
        auto voltage=[&](const QString &pin) { return result.voltages.value(PinRef{c.id,pin}.key()); };
        if(failed(c.id)) {
            result.currents[c.id]=0;result.states[c.id]=0;result.states[c.id+":failed"]=1;
            if(m=="peripheral-dc-motor"||m=="peripheral-gearmotor"||m=="peripheral-encoder-motor"||m=="peripheral-vibration-motor")
                result.states[c.id+"/shaftAngleDegrees"]=modelMemory_[c.id].numbers.value("motor/shaftAngleDegrees");
            if(m=="stepper-unipolar"||m=="stepper-bipolar") {
                const double angle=modelMemory_[c.id].numbers.value("stepper/motorSteps")*360.0/number(p,"stepsPerRevolution",m=="stepper-unipolar"?2048:200);
                result.states[c.id+"/shaftAngleDegrees"]=angle-360.0*std::floor(angle/360.0);
            }
            if(m=="peripheral-micro-servo")result.states[c.id+"/servoAngleDegrees"]=modelMemory_[c.id].numbers.value("servo/angle",90);
            result.texts[c.id+":failure"]=modelMemory_.value(c.id).strings.value("damage/reason");continue;
        }
        if(m=="resistor") {
            const double amps=(voltage("a")-voltage("b"))/number(p,"resistance",1000);
            result.currents.insert(c.id,amps);
            if(p.contains("powerRating")&&amps*amps*number(p,"resistance",1000)>number(p,"powerRating",5))
                result.warnings.append(QStringLiteral("Рассеиваемая мощность резистора %1 превышает %2 Вт.").arg(c.id).arg(number(p,"powerRating",5)));
        }
        else if(m=="voltage-source") {
            const double amps=std::abs(result.currents.value(c.id));
            result.states[c.id+"/outputVolts"]=voltage("p")-voltage("n");
            result.states[c.id+"/currentAmperes"]=amps;
            result.states[c.id+"/currentLimited"]=p.value("enabled").toBool(true)&&c.typeId=="voltage-source"&&amps>=number(p,"currentLimit",2)*(1-1e-7)?1:0;
            result.states[c.id]=p.value("enabled").toBool(true)?1:0;
        }
        else if(m=="multimeter"&&p.value("mode").toString("voltage")=="resistance") {
            const double v=voltage("p")-voltage("n"),testCurrent=.001-v/1000;
            const bool powered=resistancePowered.value(c.id),open=testCurrent<=1e-9||v<-.000001;
            result.currents[c.id]=powered?v/1e7:-testCurrent;
            result.states[c.id+"/overrange"]=powered||open?1:0;
            result.states[c.id+"/measurementInvalid"]=powered?1:0;
            result.states[c.id]=powered||open?0:std::max(0.0,v/testCurrent);
            if(powered) {result.texts[c.id]=QStringLiteral("Отключи питание схемы для измерения сопротивления");result.warnings.append(result.texts[c.id]);}
            else if(open)result.texts[c.id]=QStringLiteral("Обрыв");
        }
        else if(m=="multimeter"||m=="ammeter"||m=="oscilloscope") {
            const bool measuresCurrent=m=="ammeter"||(m=="multimeter"&&p.value("mode").toString("voltage")=="current");
            const double v=voltage("p")-voltage("n"); const double amps=v/(measuresCurrent?0.01:m=="oscilloscope"?1e6:1e7);
            result.currents.insert(c.id,amps); result.states.insert(c.id,measuresCurrent?amps:v);
            // Integrate squared voltage over actual model time, including partial periods at GPIO edges.
            if(m=="multimeter" && p.value("mode").toString()=="rms") {
                auto &mem=modelMemory_[c.id].numbers;
                double left=dt;
                while(left>1e-12) {
                    const double take=std::min(left,.020-mem["rmsTime"]);
                    mem["rmsSum"]+=v*v*take;
                    mem["rmsTime"]+=take;
                    left-=take;
                    if(mem["rmsTime"]>=.020-1e-12) {
                        mem["rmsValue"]=std::sqrt(mem["rmsSum"]/.020);
                        mem["rmsSum"]=mem["rmsTime"]=0;
                    }
                }
                result.states[c.id]=mem.value("rmsValue",0);
            } else if(m=="multimeter") {
                auto &mem=modelMemory_[c.id].numbers;
                mem.remove("rmsValue");mem.remove("rmsSum");mem.remove("rmsTime");
            }
            if(measuresCurrent&&std::abs(amps)>1) result.warnings.append(QStringLiteral("Ток измерителя %1 превышает 1 А.").arg(c.id));
        } else if(m=="signal-generator") result.states.insert(c.id,voltage("p")-voltage("n"));
        else if(m=="led"||m=="diode"||m=="zener") {
            const double diff=voltage("p")-voltage("n"),vf=number(p,"forwardVoltage",m=="led"?2:0.7);
            const double amps=diff>vf?(diff-vf)/number(p,"onResistance",10):
                m=="zener"&&diff<-number(p,"zenerVoltage",5.1)?(diff+number(p,"zenerVoltage",5.1))/number(p,"onResistance",10):diff*1e-10;
            result.currents.insert(c.id,amps); result.states.insert(c.id,std::clamp(amps/0.02,0.0,1.0));
            if(m=="led"&&amps>0.04) result.warnings.append(QStringLiteral("Ток светодиода %1 превышает 40 мА: нужен ограничивающий резистор.").arg(c.id));
            if(m!="zener"&&diff< -5) result.warnings.append(QStringLiteral("Опасное обратное напряжение диода %1.").arg(c.id));
        } else if(m=="capacitor") {
            const double diff=voltage("p")-voltage("n");
            if(dt>0) { result.currents.insert(c.id,number(p,"capacitance",1e-6)*(diff-capacitorVoltages_.value(c.id,number(p,"initialVoltage",0)))/dt); capacitorVoltages_.insert(c.id,diff); }
        } else if(m=="inductor"&&dt>0) {
            const double amps=inductorCurrents_.value(c.id,number(p,"initialCurrent",0))+dt/number(p,"inductance",0.001)*(voltage("p")-voltage("n"));
            result.currents.insert(c.id,amps); inductorCurrents_.insert(c.id,amps);
        } else if(m=="inductor"&&holdingReactiveState_) {
            result.currents.insert(c.id,inductorCurrents_.value(c.id,number(p,"initialCurrent",0)));
        } else if(m.startsWith("logic-")) {
            const double supply=voltage("VCC")-voltage("GND");
            if(supply<2||supply>6) result.warnings.append(QStringLiteral("Логический элемент %1: питание вне диапазона модели 2–6 В.").arg(c.id));
            result.states.insert(c.id,voltage("Y")-voltage("GND")>supply/2?1:0);
        }
        CircuitModelContext context{c,*e.definition,p,dt,elapsedTime_+dt,modelMemory_[c.id],result,
            voltage,{},{},{},&document};
        updateAnalogModel(context);
        updateDigitalModel(context);
        updatePeripheralModel(context);
        updateStepperModel(context);
        if(!result.error.isEmpty()) return result;
    }
    for(auto i=externalDrives.constBegin();i!=externalDrives.constEnd();++i) if(std::abs((i.value()-result.voltages.value(i.key()))/25)>0.04) result.warnings.append(QStringLiteral("Ток вывода %1 превышает 40 мА.").arg(i.key()));
    bool newFailure=false;
    for(const auto &e:elements) {
        const auto &c=*e.component;
        const auto voltage=[&](const QString &pin){return result.voltages.value(PinRef{c.id,pin}.key());};
        CircuitModelContext context{c,*e.definition,e.parameters,dt,elapsedTime_+dt,modelMemory_[c.id],result,voltage,{},{},{},&document};
        const bool wasFailed=failed(c.id);
        if(e.definition->model=="breadboard")continue;
        const auto profile=damageProfile(context,terminalCurrents.value(c.id));
        if(capture)capture->components.insert(c.id,profile);
        if(updateDamage(modelMemory_[c.id],profile,dt)) {
            capture.clear();
            result.states[c.id+":failed"]=1;result.texts[c.id+":failure"]=modelMemory_[c.id].strings.value("damage/reason");
            result.states[c.id]=0;newFailure|=!wasFailed;
            result.warnings.append(QStringLiteral("%1: %2. Останови и запусти модель после исправления схемы.").arg(e.definition->name,result.texts.value(c.id+":failure")));
        }
    }
    // Recover actual ideal-link currents from KCL. A spanning tree chooses one
    // valid flow when parallel perfect conductors make the split unknowable.
    // Reuse integer endpoint identities from the electrical union. Avoiding
    // hundreds of temporary QString-keyed graph maps matters on every MCU step.
    QVector<QVector<QPair<int,int>>> adjacency(endpoints.size());
    for(int index=0;index<linkEndpoints.size();++index) {
        const auto link=linkEndpoints[index];if(link.first<0||link.second<0)continue;
        adjacency[link.first].append({link.second,index});adjacency[link.second].append({link.first,index});
    }
    QVector<bool> visited(endpoints.size(),false);
    QVector<int> parent(endpoints.size(),-1),parentEdge(endpoints.size(),-1);
    QVector<double> injection(endpoints.size(),0),linkCurrents(conductingLinks.size(),0);
    for(auto pin=result.pinCurrents.cbegin();pin!=result.pinCurrents.cend();++pin) {
        const int index=endpoints.value(pin.key(),-1);if(index>=0)injection[index]=pin.value();
    }
    for(int seed=0;seed<adjacency.size();++seed) {
        if(visited[seed]||adjacency[seed].isEmpty())continue;
        QVector<int> order{seed};visited[seed]=true;
        for(int n=0;n<order.size();++n)for(const auto &next:adjacency[order[n]])if(!visited[next.first]) {
            visited[next.first]=true;parent[next.first]=order[n];parentEdge[next.first]=next.second;order.append(next.first);
        }
        for(int n=order.size()-1;n>0;--n) {const int key=order[n];linkCurrents[parentEdge[key]]=std::abs(injection[key]);injection[parent[key]]+=injection[key];}
    }
    QMap<QString,double> boardTraceCurrents,wireCurrents;
    for(int index=0;index<conductingLinks.size();++index) {
        const double amps=linkCurrents[index];
        if(index<conductingDocument.wires.size()) {wireCurrents[conductingDocument.wires[index].id]=amps;continue;}
        if(amps==0)continue;
        const auto &link=conductingLinks[index];
        if(link.first.componentId==link.second.componentId) {
            const auto *part=document.component(link.first.componentId);const auto *def=part?ComponentCatalog::find(part->typeId):nullptr;
            if(def&&def->model=="breadboard")boardTraceCurrents[part->id]=std::max(boardTraceCurrents.value(part->id),amps);
        }
    }
    for(const auto &part:document.components) {
        const auto *definition=ComponentCatalog::find(part.typeId);if(!definition||definition->model!="breadboard")continue;
        auto &memory=modelMemory_[part.id];DamageProfile profile;profile.kind="contact-strip";
        profile.stress={{boardTraceCurrents.value(part.id),1,QStringLiteral("Перегрев контактов макетной платы")}};
        if(capture)capture->components.insert(part.id,profile);
        const bool before=failed(part.id);if(updateDamage(memory,profile,dt)){newFailure|=!before;capture.clear();}
    }
    for(const auto &wire:document.wires) {
        auto &memory=wireDamage_[wire.id];DamageProfile profile;profile.kind="jumper-wire";
        profile.stress={{wireCurrents.value(wire.id)/.5,1,QStringLiteral("Перегрев провода")}};
        if(capture)capture->wires.insert(wire.id,profile);
        const bool before=memory.numbers.value("damage/failed")>0;if(updateDamage(memory,profile,dt)){newFailure|=!before;capture.clear();}
        result.currents["wire:"+wire.id]=wireCurrents.value(wire.id);
    }
    for(const auto &wire:document.wires)if(wireDamage_.value(wire.id).numbers.value("damage/failed")>0) {
        result.states["wire:"+wire.id+":failed"]=1;result.texts["wire:"+wire.id+":failure"]=wireDamage_.value(wire.id).strings.value("damage/reason");
    }
    // The failure takes effect electrically before returning this frame. A
    // zero-time settle preserves capacitor charge and cannot accrue more heat.
    if(newFailure) {
        driveFrames_.clear();
        elapsedTime_+=dt;
        return settle(document,externalDrives,externalPullups);
    }
    previousSourceCurrents_.clear();for(const auto &source:sources)previousSourceCurrents_[source.name]=result.currents.value(source.name);
    previousVoltages_=result.voltages; lastExternalDrives_=externalDrives; lastExternalPullups_=externalPullups;
    elapsedTime_+=dt; result.success=true;
    if(capture) {
        // Only a memoryless operating point within every rating may reuse
        // its AVR inputs. Overloaded circuits keep synchronous feedback.
        const auto withinLimits=[](const auto &profiles){
            for(const auto &profile:profiles)
                for(const auto &stress:profile.stress)if(!(stress.ratio<=1))return false;
            return true;
        };
        result.repeatableInputs=withinLimits(capture->components)&&withinLimits(capture->wires);
        capture->result=result;
        capture->sourceCurrents=previousSourceCurrents_;
        if(driveFrames_.size()>=4)driveFrames_.removeFirst();
        driveFrames_.append(capture);
    }
    return result;
}
QJsonObject CircuitSolver::transferI2c(const CircuitDocument &document, const QString &boardComponentId,
                                     const QJsonObject &request)
{
    QJsonObject reply{{"ack", false}, {"data", 255}};
    const auto condition = request.value("condition").toString();
    const int address = request.value("address").toInt(-1);
    const int data = request.value("data").toInt(0);
    if (!QStringList{"start", "write", "read", "stop"}.contains(condition) ||
        address < 0 || address > 127 || data < 0 || data > 255) return reply;
    const auto *board = document.component(boardComponentId);
    const auto *boardDefinition = board ? ComponentCatalog::find(board->typeId) : nullptr;
    if (!boardDefinition || boardDefinition->model != "arduino" || modelMemory_.value(boardComponentId).numbers.value("damage/failed")>0 || previousVoltages_.isEmpty()) return reply;
    const bool mega = board->typeId == QLatin1String("arduino-mega");
    CircuitDocument conductingDocument=document;
    for(int i=conductingDocument.wires.size()-1;i>=0;--i)
        if(wireDamage_.value(conductingDocument.wires[i].id).numbers.value("damage/failed")>0)conductingDocument.wires.removeAt(i);
    QMap<QString,QStringList> adjacency;
    const auto conductingLinks=CircuitConnectivity::conductiveLinks(conductingDocument);
    for(int linkIndex=0;linkIndex<conductingLinks.size();++linkIndex) {
        const auto &link=conductingLinks[linkIndex];
        if(linkIndex>=conductingDocument.wires.size()&&link.first.componentId==link.second.componentId&&modelMemory_.value(link.first.componentId).numbers.value("damage/failed")>0)continue;
        adjacency[link.first.key()].append(link.second.key());adjacency[link.second.key()].append(link.first.key());
    }
    const auto connected=[&](const PinRef &pin) {
        QSet<QString> found;QStringList queue{pin.key()};found.insert(pin.key());
        for(int i=0;i<queue.size();++i)for(const auto &next:adjacency.value(queue[i]))if(!found.contains(next)){found.insert(next);queue.append(next);}
        return found;
    };
    const auto dataNet = connected({boardComponentId, mega ? "D20" : "A4"});
    const auto clockNet = connected({boardComponentId, mega ? "D21" : "A5"});
    if (dataNet.isEmpty() || clockNet.isEmpty() || dataNet.contains(boardComponentId + (mega ? ":D21" : ":A5")))
        return reply;
    bool acknowledged = false;
    int received = 255;
    for (const auto &component : document.components) {
        const auto *definition = ComponentCatalog::find(component.typeId);
        if (!definition || !definition->implemented || modelMemory_.value(component.id).numbers.value("damage/failed")>0) continue;
        QJsonObject parameters = definition->defaults;
        for (auto it = component.parameters.begin(); it != component.parameters.end(); ++it)
            parameters.insert(it.key(), it.value());
        // Bus pin identities are model metadata, not editable port choices.
        const auto sda = definition->defaults.value("_i2cSda").toString();
        const auto scl = definition->defaults.value("_i2cScl").toString();
        if (sda.isEmpty() || scl.isEmpty() ||
            !dataNet.contains(PinRef{component.id, sda}.key()) ||
            !clockNet.contains(PinRef{component.id, scl}.key())) continue;
        CircuitResult transferResult;
        transferResult.voltages = previousVoltages_;
        const auto voltage = [&](const QString &pin) {
            return previousVoltages_.value(PinRef{component.id, pin}.key(), 0.0);
        };
        const auto noStamp = [](const QString &, const QString &, double) {};
        const auto noDependentStamp = [](const QString &, const QString &, const QString &, const QString &, double) {};
        CircuitModelContext context{component, *definition, parameters, 0, elapsedTime_, modelMemory_[component.id],
            transferResult, voltage, noStamp, noStamp, noDependentStamp, &document};
        auto deviceReply = transferDigitalI2c(context, request);
        if (deviceReply.isEmpty()) deviceReply = transferPeripheralI2c(context, request);
        if (deviceReply.value("ack").toBool(false)) {
            acknowledged = true;
            received &= deviceReply.value("data").toInt(255) & 255;
        }
    }
    reply.insert("ack", acknowledged);
    reply.insert("data", received);
    // A register write can change output voltages before the next byte is read
    // in the same Wire transaction. Re-solve without advancing simulated time.
    if (acknowledged) {
        const auto settled = settle(document, lastExternalDrives_, lastExternalPullups_);
        if (!settled.success) reply.insert("ack", false);
    }
    return reply;
}
}}
