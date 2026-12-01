#pragma once
// Original ZMROBO extension artwork registration and collision outlines.
// Reference data uses cm; native coordinates are mm (10 mm module).
#include <QJsonDocument>
#include <QJsonObject>
namespace studio::ZMArtworkData {
inline const QJsonObject &claws() {
    static const auto value = QJsonDocument::fromJson(R"ZMDATA({"small":{"name":"Малая","pitch":81,"anchor":[803,311],"polygons":[[[227,274],[1384,274],[1384,358],[227,358]],[[83,450],[95,417],[202,283],[259,334],[167,457],[137,484],[100,478]],[[1345,334],[1397,283],[1507,418],[1522,450],[1505,478],[1468,485]]],"image":"claw-small.png","sizeMM":[178,27]},"large":{"name":"Большая","pitch":78.7,"anchor":[800,371],"polygons":[[[250,332],[1349,332],[1349,413],[250,413]],[[45,528],[222,343],[279,400],[140,546]],[[45,526],[141,526],[141,684],[126,715],[82,728],[50,709],[45,683]],[[1319,400],[1377,343],[1556,528],[1455,547]],[[1455,526],[1556,526],[1556,683],[1549,709],[1518,728],[1474,715],[1455,684]]],"image":"claw-large.png","sizeMM":[192,51]},"narrow":{"name":"Узкая","pitch":104.5,"anchor":[774,239],"polygons":[[[454,182],[1088,182],[1088,294],[454,294]],[[19,748],[22,715],[422,195],[509,264],[111,765],[76,781],[40,774]],[[1039,264],[1128,195],[1523,715],[1527,748],[1507,774],[1470,781],[1436,765]]],"image":"claw-narrow.png","sizeMM":[144,58]},"straight":{"name":"Прямая","pitch":80,"anchor":[1173,715],"orientation":180,"image":"claw-straight.png","sizeMM":[151,55],"polygons":[[[227,360],[242,331],[270,321],[1388,321],[1417,332],[1430,361],[1419,389],[1390,405],[268,405],[240,390]],[[889,398],[972,399],[1213,699],[1214,733],[1188,758],[1153,750]]]},"gripper":{"name":"Моторный захват","mechanism":true},"kicker":{"name":"Пиналка","mechanism":true}})ZMDATA").object();
    return value;
}
inline const QJsonObject &kickers() {
    static const auto value = QJsonDocument::fromJson(R"ZMDATA({"short":{"name":"Короткая","image":"beamAngle","file":"beam-angle.png","anchor":[1477,541],"pitch":184,"points":[[0,0],[6,0],[7.298913043478261,1.5978260869565217]]},"medium":{"name":"Средняя","image":"kickerMedium","file":"kicker-medium.png","anchor":[1565,785],"pitch":150,"points":[[0,0],[6,0],[7.833333333333333,1.9666666666666666],[7.833333333333333,3.94]]},"long":{"name":"Длинная","image":"kickerLong","file":"kicker-long.png","anchor":[1680,390],"pitch":115,"points":[[0,0],[10.08695652173913,0],[12.173913043478262,2.0434782608695654],[12.173913043478262,4.043478260869565]],"mirrorY":true},"extraLong":{"name":"Очень длинная","image":"kickerExtraLong","file":"kicker-extra-long.png","anchor":[1775,470],"pitch":100,"points":[[0,0],[14.0,0],[16.1,2.0],[16.1,4.05]],"mirrorY":true}})ZMDATA").object();
    return value;
}
} // namespace studio::ZMArtworkData
