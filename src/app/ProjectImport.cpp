#include "ProjectImport.h"
#include "ProjectBundle.h"
#include "ProjectResources.h"
#include "ControllerProfile.h"
#include "UserPaths.h"
#include "../blocks/BlocksEditor.h"
#include "../sim/World.h"
#include "../sim/ZMRobotData.h"
#include "../sim/LegoModelData.h"
#include "../sim/FieldGeometry.h"
#include "../sim/RobotGeometry.h"
#include "../device/SensorGeometry.h"
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPainterPathStroker>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTemporaryDir>
#include <QUuid>
#include <algorithm>
#include <cmath>
#include <functional>

namespace studio::ProjectImport {
namespace {
bool fail(QString *error, const QString &message) {
    if (error) *error = message;
    return false;
}
bool inside(const QString &root, const QString &path) {
    const auto base = QDir::fromNativeSeparators(QFileInfo(root).canonicalFilePath());
    const auto file = QDir::fromNativeSeparators(QFileInfo(path).canonicalFilePath());
    if (base.isEmpty() || file.isEmpty()) return false;
#ifdef Q_OS_WIN
    return file.compare(base, Qt::CaseInsensitive) == 0 || file.startsWith(base + '/', Qt::CaseInsensitive);
#else
    return file == base || file.startsWith(base + '/');
#endif
}
bool sourceFile(const QString &name) {
    return !VisualProgram::fileKind(name).isEmpty() ||
           QStringList{"cpp", "cc", "cxx", "c", "h", "hpp", "hh", "hxx", "py", "nxc", "nqh"}.contains(QFileInfo(name).suffix().toLower());
}
QJsonObject robotFor(const QString &controller) {
    if (ZMRobotData::supportedController(controller))
        return ZMRobotData::defaults(controller, controller == "M6" ? "m6" : "e6-standard", 0);
    auto robot = World::defaultScene("empty")["robots"].toArray().first().toObject();
    robot["platform"] = "ev3"; robot["controller"] = controller;
    if (controller == "NXT" || controller == "SPIKE") {
        const auto geometry = controller == "NXT" ? LegoModelData::nxtGeometryDefaults() : LegoModelData::spikeGeometryDefaults();
        for (auto it = geometry.begin(); it != geometry.end(); ++it) robot[it.key()] = it.value();
        robot["name"] = controller + " 1"; robot["sensors"] = QJsonArray{};
        robot.remove("motorTypes"); robot.remove("motorDevices");
    }
    return robot;
}
bool load(const QString &path, const QString &temporary, QJsonObject *manifest,
          QString *sourceDirectory, bool *bundle, QString *error) {
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink()) return fail(error, "Не найден файл проекта: " + path);
    *bundle = ProjectBundle::isBundle(path);
    if (*bundle) {
        *sourceDirectory = QDir(temporary).filePath("original");
        return ProjectBundle::open(path, *sourceDirectory, manifest, error);
    }
    *sourceDirectory = info.absolutePath();
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly)) return fail(error, input.errorString());
    if (input.size() > 128ll * 1024 * 1024) return fail(error, "Файл проекта больше 128 МБ.");
    const auto bytes = input.readAll();
    const auto suffix = info.suffix().toLower();
    if (QStringList{"cpp", "cc", "cxx", "c", "py", "nxc"}.contains(suffix)) {
        const auto text = QString::fromUtf8(bytes);
        const bool spike = suffix == "py" && QRegularExpression("(^|\\n)\\s*(from\\s+(hub|spike)\\b|import\\s+(hub|motor_pair|runloop)\\b)").match(text).hasMatch();
        const bool nativeZm = QStringList{"c", "cpp", "cc", "cxx"}.contains(suffix) && text.contains("zmrobo.h");
        const auto controller = nativeZm ? QString("E6") : suffix == "nxc" ? QString("NXT") : suffix == "py" ? (spike ? QString("SPIKE") : QString("E6")) : QString("EV3");
        auto scene = World::defaultScene("empty"); scene["robots"] = QJsonArray{robotFor(controller)};
        const auto kind = suffix == "c" && nativeZm ? "c" : suffix == "py" ? "python" : suffix == "nxc" ? "nxc" : "cpp";
        *manifest = {{"format", "ev3-studio-project"}, {"version", 2}, {"scene", scene}, {"language", kind},
                     {"entry", info.fileName()}, {"files", QJsonArray{info.fileName()}},
                     {"programs", QJsonArray{QJsonObject{{"robot", 0}, {"file", info.fileName()}, {"kind", kind}}}}};
        return true;
    }
    QJsonParseError parse;
    const auto document = QJsonDocument::fromJson(bytes, &parse);
    if (parse.error != QJsonParseError::NoError || !document.isObject())
        return fail(error, "Не удалось прочитать проект: " + parse.errorString());
    *manifest = document.object();
    if (const auto visualKind = VisualProgram::fileKind(path); !visualKind.isEmpty()) {
        if (!BlocksEditor::validateProject(*manifest, error)) return false;
        if (visualKind != VisualProgram::kind(*manifest)) return fail(error, "Расширение файла не соответствует формату программы.");
        const auto controller = manifest->value("controller").toString("E6");
        auto scene = World::defaultScene("empty"); scene["robots"] = QJsonArray{robotFor(controller)};
        const auto block = *manifest;
        auto program = QJsonObject{{"robot", 0}, {"kind", visualKind}, {"blockProject", block}};
        if (visualKind == "diagram") program["blockFile"] = info.fileName();
        *manifest = {{"format", "ev3-studio-project"}, {"version", 2}, {"scene", scene}, {"language", visualKind},
                     {"programs", QJsonArray{program}}};
    } else if (manifest->value("format") == "robomost-folder-project") {
        const auto field = manifest->value("field2D").toString();
        const auto absoluteField = info.dir().filePath(field);
        if (manifest->value("version").toInt() != 1 || !ProjectResources::safeRelativePath(field) ||
            !inside(*sourceDirectory, absoluteField) || QFileInfo(absoluteField).isSymLink())
            return fail(error, "Не удалось открыть поле из проекта RoboMost.");
        QFile sceneFile(absoluteField);
        if (!sceneFile.open(QIODevice::ReadOnly) || sceneFile.size() > 32ll * 1024 * 1024)
            return fail(error, "Не удалось прочитать поле проекта RoboMost.");
        auto scene = QJsonDocument::fromJson(sceneFile.readAll()).object();
        if (scene.isEmpty()) return fail(error, "Некорректное поле проекта RoboMost.");
        scene["robots"] = manifest->value("scene").toObject().value("robots");
        (*manifest)["scene"] = scene;
        (*manifest)["format"] = "ev3-studio-project";
    }
    if (manifest->value("format").toString() != "ev3-studio-project")
        return fail(error, "Выбери проект RoboMost, файл программы или файл блоков.");
    return true;
}
double radius(const QJsonObject &robot) {
    auto polygons = RobotGeometry::bodyParts(robot, RobotGeometry::drive(robot)["initialSteeringAngle"].toDouble(),
                                             robot["mechanism"].toObject()["initialAngle"].toDouble());
    if (!ZMRobotData::isZM(robot))
        for (const auto &sensor : robot["sensors"].toArray())
            for (const auto &polygon : SensorGeometry::mountedBody(sensor.toObject()).toSubpathPolygons()) polygons.append(polygon);
    double extent = 30;
    for (const auto &polygon : polygons)
        for (const auto &point : polygon) extent = std::max(extent, std::hypot(point.x(), point.y()));
    return extent + 10;
}
QList<QPainterPath> solids(const QJsonObject &scene) {
    QList<QPainterPath> result;
    for (const auto &value : scene["items"].toArray()) {
        const auto item = value.toObject(); const auto type = item["type"].toString();
        if (type != "wall" && type != "curvedWall" && type != "can" && type != "ball" && !item["solid"].toBool()) continue;
        auto path = World::itemPath(item);
        if (type == "curvedWall") path = FieldGeometry::curvedWallSolid(item);
        else if (type == "line" || type == "curve" || (item.contains("x2") && !item.contains("height"))) {
            QPainterPathStroker stroke; stroke.setWidth(item["strokeWidth"].toDouble(item["width"].toDouble(20)));
            path = stroke.createStroke(path);
        }
        result.append(path);
    }
    return result;
}
bool place(QJsonObject *robot, const QJsonObject &scene, const QJsonArray &present, const QList<QPainterPath> &obstacles) {
    const double r = radius(*robot);
    const QRectF arena(scene["fieldOriginX"].toDouble(), scene["fieldOriginY"].toDouble(), scene["width"].toDouble(), scene["height"].toDouble());
    const auto clear = [&](const QPointF &point) {
        if (!arena.contains(QRectF(point.x()-r, point.y()-r, r*2, r*2))) return false;
        for (const auto &value : present) {
            const auto other = value.toObject();
            if (std::hypot(point.x()-other["x"].toDouble(), point.y()-other["y"].toDouble()) < r+radius(other)) return false;
        }
        QPainterPath probe; probe.addEllipse(point, r, r);
        for (const auto &wall : obstacles) if (wall.intersects(probe) || wall.contains(point)) return false;
        return true;
    };
    QPointF chosen(robot->value("x").toDouble(), robot->value("y").toDouble());
    if (!clear(chosen)) {
        bool found = false;
        const auto step = std::max(80., r * .8);
        for (double y = arena.top()+r; !found && y <= arena.bottom()-r; y += step)
            for (double x = arena.left()+r; x <= arena.right()-r; x += step)
                if (clear({x,y})) { chosen = {x,y}; found = true; break; }
        if (!found) return false;
    }
    (*robot)["x"] = chosen.x(); (*robot)["y"] = chosen.y(); return true;
}
}

bool mergeRobots(const QJsonObject &currentScene, const QJsonObject &incomingScene,
                 const QMap<int, int> &knownIds, SceneMerge *result, QString *error) {
    if (error) error->clear();
    if (!result) return fail(error, "Не задан результат открытия программы.");
    World validation;
    if (!validation.loadScene(incomingScene, error)) return false;
    const auto incoming = validation.scene()["robots"].toArray();
    auto present = currentScene["robots"].toArray();
    QSet<int> used; QSet<QString> names;
    for (const auto &entry : present) {
        const auto robot = entry.toObject();
        used.insert(robot["id"].toInt()); names.insert(robot["name"].toString());
    }
    SceneMerge prepared;
    const auto obstacles = solids(currentScene);
    for (const auto &entry : incoming) {
        auto robot = entry.toObject(); const int original = robot["id"].toInt();
        if (knownIds.contains(original) && used.contains(knownIds.value(original))) {
            prepared.robotIds[original] = knownIds.value(original);
            continue;
        }
        if (present.size() >= 8) return fail(error, "На поле допускается до восьми роботов. Удали ненужного робота перед открытием новой программы.");
        int id = 0; while (used.contains(id)) ++id;
        robot["id"] = id; used.insert(id); prepared.robotIds[original] = id;
        const auto name = robot["name"].toString(ControllerProfile::title(robot));
        auto unique = name;
        for (int n = 2; names.contains(unique); ++n) unique = name + " (" + QString::number(n) + ")";
        robot["name"] = unique; names.insert(unique);
        if (!place(&robot, currentScene, present, obstacles))
            return fail(error, "На текущем поле не хватает свободного места для робота. Измени поле или расположение роботов.");
        present.append(robot); prepared.addedRobots.append(id);
    }
    prepared.scene = currentScene; prepared.scene["robots"] = present;
    if (!validation.loadScene(prepared.scene, error)) return false;
    prepared.scene = validation.scene();
    *result = prepared;
    return true;
}

bool prepare(const QString &path, const QString &projectDirectory, const QJsonObject &currentScene,
             Prepared *result, QString *error) {
    if (error) error->clear();
    if (!result) return fail(error, "Не задан результат добавления проекта.");
    QTemporaryDir readTemporary;
    if (!readTemporary.isValid()) return fail(error, "Не удалось подготовить проект.");
    QJsonObject manifest; QString original; bool bundled = false;
    if (!load(path, readTemporary.path(), &manifest, &original, &bundled, error)) return false;
    auto importedScene = manifest["scene"].toObject();
    if (importedScene.isEmpty()) importedScene = World::defaultScene("empty");
    World imported;
    if (!imported.loadScene(importedScene, error)) return false;
    importedScene = imported.scene();
    const auto importedRobots = importedScene["robots"].toArray();
    if (importedRobots.isEmpty()) return fail(error, "В выбранном проекте нет роботов.");
    auto robots = currentScene["robots"].toArray();
    if (robots.size() + importedRobots.size() > 8) return fail(error, "На общем поле допускается до восьми роботов.");

    QJsonArray rows = manifest["programs"].toArray();
    if (rows.isEmpty()) {
        const auto first = importedRobots.first().toObject()["id"].toInt();
        const auto block = manifest["blockProject"].toObject();
        const auto kind = manifest["language"].toString("cpp");
        if (!manifest["entry"].toString().isEmpty() || !block.isEmpty())
            rows.append(QJsonObject{{"robot", first}, {"file", manifest["entry"].toString()}, {"kind", kind}, {"blockProject", block}});
    }
    QMap<int, QJsonObject> rowById;
    QMap<int, QJsonObject> originalRobots;
    for (const auto &value : importedRobots) originalRobots[value.toObject()["id"].toInt()] = value.toObject();
    QSet<QString> tracked, requested;
    auto request = [&](QString relative, bool track) {
        relative = QDir::fromNativeSeparators(relative);
        if (!ProjectResources::safeRelativePath(relative)) return fail(error, "Файл проекта должен находиться внутри его папки: " + relative);
        if (!inside(original, QDir(original).filePath(relative)) || QFileInfo(QDir(original).filePath(relative)).isSymLink())
            return fail(error, "Не найден безопасный файл проекта: " + relative);
        requested.insert(relative); if (track) tracked.insert(relative); return true;
    };
    for (const auto &value : manifest["files"].toArray())
        if (!request(value.toString(), true)) return false;
    for (const auto &value : manifest["assets"].toArray())
        if (!request(value.toString(), false)) return false;
    for (const auto &value : rows) {
        if (!value.isObject()) return fail(error, "Некорректная программа робота в проекте.");
        auto row = value.toObject(); const int id = row["robot"].toInt(-1);
        if (!originalRobots.contains(id) || rowById.contains(id)) return fail(error, "Программа назначена неизвестному или повторяющемуся роботу.");
        const auto kind = row["kind"].toString(ControllerProfile::language(originalRobots[id]));
        const bool visual = VisualProgram::isVisual(kind);
        if (!visual && kind != ControllerProfile::language(originalRobots[id])) return fail(error, "Программа относится к другому контроллеру.");
        if (visual) {
            auto block = row["blockProject"].toObject();
            const auto blockFile = row["blockFile"].toString();
            if (!blockFile.isEmpty()) {
                if (VisualProgram::fileKind(blockFile) != kind) return fail(error, "Расширение файла не соответствует формату программы.");
                if (!request(blockFile, true)) return false;
                QFile input(QDir(original).filePath(blockFile));
                if (!input.open(QIODevice::ReadOnly) || input.size() > 2 * 1024 * 1024)
                    return fail(error, "Не удалось прочитать визуальную программу робота.");
                block = QJsonDocument::fromJson(input.readAll()).object();
                row["blockProject"] = block;
            }
            if (!BlocksEditor::validateProject(block, error)) return false;
            if (VisualProgram::kind(block) != kind) return fail(error, "Формат визуальной программы не совпадает с проектом.");
            if (block["controller"].toString("EV3") != originalRobots[id]["controller"].toString("EV3"))
                return fail(error, "Программа робота предназначена для другого контроллера.");
        }
        if (!row["file"].toString().isEmpty() && !request(row["file"].toString(), true)) return false;
        if (!visual && row["file"].toString().isEmpty()) return fail(error, "У программы робота не указан основной файл.");
        const auto scope = row["sourceRoot"].toString();
        if (!scope.isEmpty() && (!ProjectResources::safeRelativePath(scope) || !inside(original, QDir(original).filePath(scope))))
            return fail(error, "Некорректная папка программы робота.");
        row["kind"] = kind; rowById[id] = row;
    }
    if (bundled) {
        QDirIterator files(original, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
        while (files.hasNext()) requested.insert(QDir(original).relativeFilePath(files.next()));
    } else {
        // Python modules and the conventional data folder belong to the copied
        // project too. Never descend into other build/workspace environments.
        std::function<bool(const QDir &, int)> modules = [&](const QDir &dir, int depth) {
            if (depth > 24) return fail(error, "Слишком глубокая папка проекта.");
            for (const auto &file : dir.entryInfoList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
                if (file.isDir()) {
                    const auto name = file.fileName();
                    if (name.startsWith('.') || QStringList{"build", "dist", "toolchains", "tools", "node_modules", "venv", "__pycache__"}.contains(name) || name.startsWith("build-") || name.startsWith("build_")) continue;
                    if (!modules(QDir(file.absoluteFilePath()), depth + 1)) return false;
                } else {
                    const auto relative = QDir(original).relativeFilePath(file.absoluteFilePath());
                    if (file.suffix().compare("py", Qt::CaseInsensitive) == 0 || relative.startsWith("data/")) requested.insert(relative);
                }
                if (requested.size() > 4096) return fail(error, "В проекте слишком много файлов.");
            }
            return true;
        };
        if (!modules(QDir(original), 0)) return false;
    }
    // Preserve quoted C/C++/NXC includes, including headers not explicitly open
    // in the editor. The runtime's ev3.h is intentionally not copied.
    QSet<QString> inspected;
    while (inspected.size() < requested.size()) {
        const auto batch = requested.values();
        for (const auto &relative : batch) {
            if (inspected.contains(relative)) continue;
            inspected.insert(relative);
            if (!sourceFile(relative) || relative.endsWith(".py", Qt::CaseInsensitive)) continue;
            QFile source(QDir(original).filePath(relative));
            if (!source.open(QIODevice::ReadOnly)) return fail(error, source.errorString());
            const auto code = QString::fromUtf8(source.readAll());
            auto includes = QRegularExpression("^[ \\t]*#[ \\t]*include[ \\t]*\"([^\"\\n]+)\"", QRegularExpression::MultilineOption).globalMatch(code);
            while (includes.hasNext()) {
                const auto include = includes.next().captured(1);
                const auto target = QDir::cleanPath(QDir(QFileInfo(relative).path()).filePath(include));
                if (!QFileInfo::exists(QDir(original).filePath(target))) continue;
                if (!request(target, false)) return false;
            }
            if (requested.size() > 4096) return fail(error, "В проекте слишком много файлов.");
        }
    }

    Prepared prepared; prepared.title = QFileInfo(path).completeBaseName();
    QMap<int, int> ids; QSet<int> used; QSet<QString> names;
    for (const auto &value : robots) { used.insert(value.toObject()["id"].toInt()); names.insert(value.toObject()["name"].toString()); }
    const auto obstacles = solids(currentScene);
    for (const auto &value : importedRobots) {
        auto robot = value.toObject(); const int old = robot["id"].toInt();
        int id = 0; while (used.contains(id)) ++id;
        used.insert(id); ids[old] = id; robot["id"] = id;
        const auto name = robot["name"].toString(ControllerProfile::title(robot));
        auto unique = name;
        for (int n=2; names.contains(unique); ++n) unique = name + " (" + QString::number(n) + ")";
        robot["name"] = unique; names.insert(unique);
        if (!place(&robot, currentScene, robots, obstacles)) return fail(error, "На текущем поле не хватает свободного места для роботов выбранного проекта.");
        robots.append(robot); prepared.addedRobots.append(id);
    }
    prepared.scene = currentScene; prepared.scene["robots"] = robots;
    World validation;
    if (!validation.loadScene(prepared.scene, error)) return false;
    prepared.scene = validation.scene();

    const auto imports = QDir(projectDirectory).filePath("imports");
    if (!QDir().mkpath(imports)) return fail(error, "Не удалось создать папку участников проекта.");
    QTemporaryDir temporary(QDir(imports).filePath(".incoming-XXXXXX"));
    if (!temporary.isValid()) return fail(error, "Не удалось подготовить файлы участника.");
    qint64 total = 0;
    QSet<QString> portableNames;
    for (const auto &relative : requested) {
        if (!ProjectResources::safeRelativePath(relative) || !inside(original, QDir(original).filePath(relative))) return fail(error, "Некорректный путь файла участника.");
        const auto portableName = relative.normalized(QString::NormalizationForm_C).toCaseFolded();
        if (portableNames.contains(portableName)) return fail(error, "Имена файлов проекта совпадают в Windows: " + relative);
        portableNames.insert(portableName);
        QFile source(QDir(original).filePath(relative));
        if (!source.open(QIODevice::ReadOnly)) return fail(error, source.errorString());
        total += source.size();
        if (source.size() > 32ll * 1024 * 1024 || total > 128ll * 1024 * 1024) return fail(error, "Файлы участника превышают допустимый размер проекта.");
        const auto destination = QDir(temporary.path()).filePath(relative);
        QDir().mkpath(QFileInfo(destination).absolutePath());
        QSaveFile output(destination); const auto bytes = source.readAll();
        if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) return fail(error, output.errorString());
    }
    const auto dirname = UserPaths::safeFileName(prepared.title).left(72) + '-' + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    prepared.directory = QDir(imports).filePath(dirname);
    if (!QDir().rename(temporary.path(), prepared.directory)) return fail(error, "Не удалось сохранить файлы участника.");
    temporary.setAutoRemove(false);
    const QDir destination(prepared.directory), project(projectDirectory);
    for (const auto &relative : requested) {
        const auto full = destination.filePath(relative);
        if (tracked.contains(relative)) prepared.sourceFiles.append(full);
        if (!sourceFile(relative)) prepared.assetFiles.append(project.relativeFilePath(full));
    }
    for (auto it=rowById.cbegin(); it!=rowById.cend(); ++it) {
        const int id = ids[it.key()]; const auto row=it.value();
        prepared.kinds[id] = row["kind"].toString();
        prepared.sourceRoots[id] = row["sourceRoot"].toString().isEmpty() ? prepared.directory : destination.filePath(row["sourceRoot"].toString());
        if (!row["file"].toString().isEmpty()) prepared.programs[id] = destination.filePath(row["file"].toString());
        if (VisualProgram::isVisual(prepared.kinds[id])) {
            prepared.blocks[id] = row["blockProject"].toObject();
            if (!row["blockFile"].toString().isEmpty())
                prepared.blockFiles[id] = destination.filePath(row["blockFile"].toString());
        }
    }
    *result = prepared;
    return true;
}
}
