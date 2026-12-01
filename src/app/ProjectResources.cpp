#include "ProjectResources.h"
#include "PortDeclarations.h"
#include "../ui/DesktopSound.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QtEndian>

namespace studio {
namespace {
bool fail(QString *error, const QString &text) {
    if (error)
        *error = text;
    return false;
}

bool save(const QString &path, const QByteArray &bytes, QString *error) {
    // Generated headers participate in compiler dependencies; identical writes must retain their mtime.
    const QFileInfo existing(path);
    if (existing.isFile() && !existing.isSymLink() && existing.size() == bytes.size()) {
        QFile current(path);
        if (current.open(QIODevice::ReadOnly) && current.readAll() == bytes &&
            current.error() == QFileDevice::NoError)
            return true;
    }
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
        return fail(error, file.errorString());
    return true;
}

QString settingValue(const QJsonValue &v) {
    if (v.isBool())
        return v.toBool() ? "1" : "0";
    if (v.isDouble())
        return QString::number(v.toDouble(), 'g', 16);
    if (v.isArray()) {
        QStringList values;
        for (auto item : v.toArray())
            values.append(settingValue(item));
        return values.join(',');
    }
    return v.toString();
}

void appendSettings(QByteArray &bytes, const QString &prefix, const QJsonObject &settings) {
    for (auto i = settings.begin(); i != settings.end(); ++i) {
        if (i.value().isObject()) {
            appendSettings(bytes, prefix + i.key() + ".", i.value().toObject());
            continue;
        }
        auto key = i.key();
        auto value = settingValue(i.value());
        key.remove('\n');
        key.remove('\r');
        key.remove('=');
        value.replace('\n', ' ');
        value.replace('\r', ' ');
        bytes += (prefix + key + "=" + value + "\n").toUtf8();
    }
}

QByteArray portableImage(const QImage &source) {
    auto image = source.convertToFormat(QImage::Format_ARGB32);
    const int rowBytes = (image.width() + 7) / 8;
    QByteArray output(8 + rowBytes * image.height(), 0);
    output.replace(0, 4, "EV3I");
    qToLittleEndian<quint16>(quint16(image.width()), reinterpret_cast<uchar *>(output.data() + 4));
    qToLittleEndian<quint16>(quint16(image.height()), reinterpret_cast<uchar *>(output.data() + 6));
    for (int y = 0; y < image.height(); ++y) {
        const auto *pixels = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x)
            if (qAlpha(pixels[x]) >= 128 && qGray(pixels[x]) < 128)
                output[8 + y * rowBytes + x / 8] =
                    char(quint8(output[8 + y * rowBytes + x / 8]) | (1u << (x % 8)));
    }
    return output;
}

QByteArray wave8k(const QByteArray &input, QString *error) {
    auto source = input;
    if (!source.startsWith("RIFF")) {
        source = DesktopSound::fileWave(source, 100, error);
        if (source.isEmpty())
            return {};
    }
    if (source.size() < 12 || source.mid(8, 4) != "WAVE") {
        fail(error, "Неизвестный формат звука.");
        return {};
    }
    int format = 0, channels = 0, bits = 0, rate = 0, block = 0;
    QByteArray pcm;
    for (qint64 offset = 12; offset + 8 <= source.size();) {
        const quint32 size =
            qFromLittleEndian<quint32>(reinterpret_cast<const uchar *>(source.constData() + offset + 4));
        if (qint64(size) > source.size() - offset - 8) {
            fail(error, "Повреждён WAV-файл.");
            return {};
        }
        auto chunk = source.mid(int(offset), 4);
        if (chunk == "fmt " && size >= 16) {
            auto *p = reinterpret_cast<const uchar *>(source.constData() + offset + 8);
            format = qFromLittleEndian<quint16>(p);
            channels = qFromLittleEndian<quint16>(p + 2);
            rate = int(qFromLittleEndian<quint32>(p + 4));
            block = qFromLittleEndian<quint16>(p + 12);
            bits = qFromLittleEndian<quint16>(p + 14);
        }
        if (chunk == "data")
            pcm = source.mid(int(offset + 8), int(size));
        offset += 8 + qint64(size) + (size % 2);
    }
    if ((format != 1 && format != 3) || channels < 1 || channels > 8 || rate < 1000 || rate > 384000 ||
        (format == 1 && bits != 8 && bits != 16 && bits != 24 && bits != 32) || (format == 3 && bits != 32) ||
        block != channels * (bits / 8) || pcm.isEmpty() || pcm.size() % block) {
        fail(error, "Нужен WAV PCM 8/16/24/32-bit или float32.");
        return {};
    }
    const int frames = pcm.size() / block;
    const qint64 count = std::max<qint64>(1, qint64(std::llround(double(frames) * 8000 / rate)));
    if (count > 32 * 1024 * 1024) {
        fail(error, "Звук после преобразования больше 32 МБ.");
        return {};
    }
    QByteArray out(44 + int(count), 0);
    out.replace(0, 4, "RIFF");
    out.replace(8, 8, "WAVEfmt ");
    out.replace(36, 4, "data");
    auto *dst = reinterpret_cast<uchar *>(out.data());
    qToLittleEndian<quint32>(quint32(36 + count), dst + 4);
    qToLittleEndian<quint32>(16, dst + 16);
    qToLittleEndian<quint16>(1, dst + 20);
    qToLittleEndian<quint16>(1, dst + 22);
    qToLittleEndian<quint32>(8000, dst + 24);
    qToLittleEndian<quint32>(8000, dst + 28);
    qToLittleEndian<quint16>(1, dst + 32);
    qToLittleEndian<quint16>(8, dst + 34);
    qToLittleEndian<quint32>(quint32(count), dst + 40);
    auto sample = [&](int frame) {
        double total = 0;
        for (int channel = 0; channel < channels; ++channel) {
            auto *at =
                reinterpret_cast<const uchar *>(pcm.constData() + frame * block + channel * (bits / 8));
            double value = 0;
            if (format == 3) {
                quint32 raw = qFromLittleEndian<quint32>(at);
                float f;
                std::memcpy(&f, &raw, sizeof(f));
                value = std::isfinite(f) ? f : 0;
            } else if (bits == 8)
                value = (int(at[0]) - 128) / 128.;
            else if (bits == 16)
                value = qFromLittleEndian<qint16>(at) / 32768.;
            else if (bits == 24) {
                qint32 n = qint32(at[0]) | (qint32(at[1]) << 8) | (qint32(at[2]) << 16);
                if (n & 0x800000)
                    n |= ~0xffffff;
                value = n / 8388608.;
            } else
                value = qFromLittleEndian<qint32>(at) / 2147483648.;
            total += value;
        }
        return total / channels;
    };
    for (int i = 0; i < count; ++i) {
        double index = double(i) * rate / 8000;
        int first = std::min(frames - 1, int(index)), second = std::min(frames - 1, first + 1);
        double value = sample(first) + (sample(second) - sample(first)) * (index - first);
        out[44 + i] = char(std::clamp(int(std::lround(128 + value * 127)), 0, 255));
    }
    return out;
}

bool destinationSafe(const QString &buildDirectory, const QString &relative, QString *error) {
    if (!QDir().mkpath(buildDirectory))
        return fail(error, "Не удалось создать папку сборки.");
    const auto base = QDir::fromNativeSeparators(QFileInfo(buildDirectory).canonicalFilePath());
    const auto pieces = relative.split('/');
    QString parent = buildDirectory;
    for (int i = 0; i < pieces.size() - 1; ++i) {
        parent = QDir(parent).filePath(pieces[i]);
        if (!QDir().mkpath(parent))
            return fail(error, "Не удалось создать папку ресурсов.");
        auto canonical = QDir::fromNativeSeparators(QFileInfo(parent).canonicalFilePath());
        if (canonical != base && !canonical.startsWith(base + "/"))
            return fail(error, "Папка ресурсов ведёт за пределы сборки.");
    }
    const auto target = QFileInfo(QDir(buildDirectory).absoluteFilePath(relative));
    if (target.isSymLink())
        return fail(error, "Ресурс сборки не может быть символической ссылкой.");
    return true;
}
} // namespace

bool ProjectResources::safeRelativePath(const QString &path) {
    const auto p = QDir::fromNativeSeparators(path);
    const auto clean = QDir::cleanPath(p);
    return !path.contains('\\') && !p.isEmpty() && !QFileInfo(p).isAbsolute() && !p.contains(':') &&
           !p.contains(QChar::Null) && clean != "." && clean != ".." && !clean.startsWith("../") &&
           clean == p;
}

bool ProjectResources::writePortHeader(const QJsonObject &robot, const QString &path, QString *error) {
    QString invalid;
    const auto declarations = PortDeclarations::guardedDeclarations(robot, &invalid);
    if (!invalid.isEmpty())
        return fail(error, invalid);
    return save(path, "#pragma once\n" + declarations.toUtf8(), error);
}

bool ProjectResources::writeDeviceConfig(const QJsonObject &robot, const QString &path, QString *error) {
    const auto controller = robot.value("controller").toString("EV3");
    const int motorPorts = controller == "SPIKE" ? 6 : controller == "NXT" ? 3 : 4;
    const int sensorPorts = controller == "SPIKE" ? 6 : 4;
    QByteArray bytes("# RoboMost device settings v2\n");
    bytes += "controller=" + controller.toUtf8() + "\n";
    const auto types = robot.value("motorTypes").toObject();
    const auto reverse = robot.value("motorReverse").toObject();
    for (int index = 0; index < motorPorts; ++index) {
        const QString port(QChar('A' + index));
        bool connected = !robot.contains("motorDevices");
        for (auto v : robot.value("motorDevices").toArray())
            if (v.toObject().value("port").toString() == port)
                connected = true;
        const auto type = connected ? types.value(port).toString("large") : QString("none");
        bool rev = reverse.value(port).toBool();
        if (robot.value("leftPort").toString() == port)
            rev = robot.value("reverseLeft").toBool(rev);
        if (robot.value("rightPort").toString() == port)
            rev = robot.value("reverseRight").toBool(rev);
        bytes += ("motor." + port + ".type=" + type + "\nmotor." + port + ".reverse=" + (rev ? "1" : "0") +
                  "\nmotor." + port + ".brake=1\n")
                     .toUtf8();
    }
    for (int port = 1; port <= sensorPorts; ++port) {
        QJsonObject sensor;
        for (auto value : robot.value("sensors").toArray())
            if (value.toObject().value("port").toInt() == port)
                sensor = value.toObject();
        const QString prefix = "sensor." + QString::number(port) + ".";
        bytes += (prefix + "type=" + sensor.value("type").toString("none") + "\n").toUtf8();
        bytes += (prefix + "mode=" + sensor.value("mode").toString() + "\n").toUtf8();
        appendSettings(bytes, prefix, sensor.value("settings").toObject());
    }
    return save(path, bytes, error);
}

bool ProjectResources::stageAssets(const QString &projectDirectory, const QStringList &assets,
                                   const QString &buildDirectory, QString *error) {
    QJsonArray staged;
    const QDir project(projectDirectory), build(buildDirectory);
    for (const auto &relative : assets) {
        if (!safeRelativePath(relative))
            return fail(error, "Недопустимый путь ресурса: " + relative);
        if (assets.contains(relative + ".ev3img") || assets.contains(relative + ".ev3.wav"))
            return fail(error, "Ресурс совпадает с именем преобразованного файла: " + relative);
        if (!relative.contains('/') &&
            QStringList{"studio-config.txt", "studio-assets.json", "studio_ports.h", "student_wrapper.cpp",
                        "program", "program.elf", "program.exe"}
                .contains(relative))
            return fail(error, "Это служебное имя файла: " + relative);
    }
    for (const auto &relative : assets) {
        if (!safeRelativePath(relative))
            return fail(error, "Недопустимый путь ресурса: " + relative);
        const auto source = project.absoluteFilePath(relative),
                   destination = build.absoluteFilePath(relative);
        const auto canonical = QFileInfo(source).canonicalFilePath();
        const auto root = QFileInfo(projectDirectory).canonicalFilePath();
        if (canonical.isEmpty() || root.isEmpty() ||
            !QDir::fromNativeSeparators(canonical).startsWith(QDir::fromNativeSeparators(root).endsWith('/')
                                                                  ? QDir::fromNativeSeparators(root)
                                                                  : QDir::fromNativeSeparators(root) + "/"))
            return fail(error, "Ресурс должен находиться внутри проекта: " + relative);
        QFile file(source);
        if (!file.open(QIODevice::ReadOnly))
            return fail(error, file.errorString());
        if (file.size() > 32 * 1024 * 1024)
            return fail(error, "Ресурс больше 32 МБ: " + relative);
        const auto data = file.readAll();
        if (!destinationSafe(buildDirectory, relative, error))
            return false;
        if (!save(destination, data, error))
            return false;
        staged.append(relative);
        QImageReader reader(source);
        reader.setAutoTransform(true);
        if (reader.canRead()) {
            const auto size = reader.size();
            if (size.width() > 4096 || size.height() > 4096 || size.width() <= 0 || size.height() <= 0)
                return fail(error, "Размер изображения должен быть от 1 до 4096 пикселей: " + relative);
            const auto image = reader.read();
            if (image.isNull())
                return fail(error, reader.errorString());
            const auto sidecar = relative + ".ev3img";
            if (!destinationSafe(buildDirectory, sidecar, error))
                return false;
            if (!save(build.absoluteFilePath(sidecar), portableImage(image), error))
                return false;
            staged.append(sidecar);
        }
        const auto extension = QFileInfo(relative).suffix().toLower();
        if (extension == "wav" || extension == "rsf" || extension == "rso") {
            const auto normalized = wave8k(data, error);
            if (normalized.isEmpty())
                return false;
            const auto sidecar = relative + ".ev3.wav";
            if (!destinationSafe(buildDirectory, sidecar, error) ||
                !save(build.absoluteFilePath(sidecar), normalized, error))
                return false;
            staged.append(sidecar);
        }
    }
    return save(build.absoluteFilePath("studio-assets.json"), QJsonDocument(staged).toJson(), error);
}

QMap<QString, QString> ProjectResources::stagedFiles(const QString &buildDirectory) {
    QMap<QString, QString> files;
    const QDir build(buildDirectory);
    QFile manifest(build.absoluteFilePath("studio-assets.json"));
    if (manifest.open(QIODevice::ReadOnly))
        for (auto value : QJsonDocument::fromJson(manifest.readAll()).array()) {
            auto relative = value.toString();
            if (safeRelativePath(relative) && QFileInfo::exists(build.absoluteFilePath(relative)))
                files[relative] = build.absoluteFilePath(relative);
        }
    const auto config = build.absoluteFilePath("studio-config.txt");
    if (QFileInfo::exists(config))
        files["studio-config.txt"] = config;
    return files;
}
} // namespace studio
