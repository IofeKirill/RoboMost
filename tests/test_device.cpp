#include <QElapsedTimer>
#include <QDebug>
#include "device/EV3Connection.h"
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QMap>
#include <QSet>
#include <QRegularExpression>
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <cassert>
#include <iostream>
#include <cstring>
#ifndef Q_OS_WIN
#include <pty.h>
#include <unistd.h>
#include <thread>
#include <atomic>
#include <sys/select.h>
#endif
using studio::EV3Connection;

static unsigned word(const QByteArray &a, int offset) {
    return unsigned(quint8(a[offset])) | (unsigned(quint8(a[offset + 1])) << 8);
}

static unsigned dword(const QByteArray &a, int offset) {
    unsigned result = 0;
    for (int i = 0; i < 4; ++i)
        result |= unsigned(quint8(a[offset + i])) << (8 * i);
    return result;
}

static void verifyManagedLauncher(const QByteArray &image) {
    assert(image.startsWith("LEGO") && dword(image, 4) == unsigned(image.size()));
    assert(dword(image, 24) == 8);
    assert(quint8(image[28]) == 0x60 && quint8(image[29]) == 0x84);
    const auto launchEnd = image.indexOf('\0', 30);
    assert(launchEnd > 30 && quint8(image[launchEnd + 1]) == 0x40);
    const auto launch = QString::fromUtf8(image.mid(30, launchEnd - 30));
    assert(launch.contains("nohup ./program.elf"));
    assert(launch.contains("</dev/null") && launch.contains("output.log"));
    assert(!launch.contains(QRegularExpression("(?:^|[;\\s])wait(?:[;\\s]|$)")));
    const int skip = int(launchEnd) + 2;
    assert(image.mid(skip, 4) == QByteArray::fromHex("72400083"));
    const int loop = skip + 8;
    assert(skip + 8 + qint32(dword(image, skip + 4)) == image.size() - 1);
    assert(image.mid(loop, 7) == QByteArray::fromHex("85826400448644"));
    const int poll = loop + 7;
    assert(image.mid(poll, 2) == QByteArray::fromHex("6084"));
    const auto pollEnd = image.indexOf('\0', poll + 2);
    assert(pollEnd > poll && quint8(image[pollEnd + 1]) == 0x40);
    const auto pollCommand = image.mid(poll + 2, pollEnd - poll - 2);
    assert(pollCommand.contains("program.pid") && pollCommand.contains("readlink"));
    const int jump = int(pollEnd) + 2;
    assert(image.mid(jump, 4) == QByteArray::fromHex("6E400083"));
    assert(jump + 8 + qint32(dword(image, jump + 4)) == loop);
    assert(jump + 8 == image.size() - 1 && quint8(image.back()) == 0x0A);
}

#ifndef Q_OS_WIN
// Model the stock firmware behaviours which caused the two real-device failures:
// CREATE_DIR(EEXIST) -> NO_PERMISSION, and a free-space check before file open.
// This fixture uses the real serial transport, not a replacement upload method.
class FirmwareTransferFixture {
  public:
    FirmwareTransferFixture(const QMap<QString, QByteArray> &initialFiles = {},
                            const QSet<QString> &initialDirectories = {}) {
        char path[256] = {};
        int slave = -1;
        assert(openpty(&master_, &slave, path, nullptr, nullptr) == 0);
        ::close(slave);
        port = QString::fromLocal8Bit(path);
        files = initialFiles;
        directories_ = initialDirectories;
        thread_ = std::thread([this] { serve(); });
    }
    ~FirmwareTransferFixture() { stop(); }
    void stop() {
        if (master_ < 0)
            return;
        running_ = false;
        thread_.join();
        ::close(master_);
        master_ = -1;
    }

    QString port;
    std::atomic<int> failContinueBlock{0};
    std::atomic<bool> denyDirectories{false};
    std::atomic<int> staleBeforeDirectory{0};
    std::atomic<int> staleOnly{0};
    std::atomic<bool> dropNextReply{false};
    QMap<QString, QByteArray> files; // Inspect only after stop().
    QStringList events;
    int existingDirectoryChecks = 0, closedAfterFailure = 0, zeroByteContinues = 0;
    int acceptedLargeFiles = 0, sizeRejections = 0;

  private:
    struct Transfer { QString path; quint32 size = 0; QByteArray bytes; int blocks = 0; };
    int master_ = -1;
    std::atomic<bool> running_{true};
    std::thread thread_;
    QSet<QString> directories_;
    QMap<quint8, Transfer> handles_;
    quint8 nextHandle_ = 1;

    static QString text(const QByteArray &packet, int start) {
        const auto end = packet.indexOf('\0', start);
        assert(end >= start);
        return QString::fromUtf8(packet.mid(start, end - start));
    }
    static void append32(QByteArray &bytes, quint32 value) {
        for (int i = 0; i < 4; ++i)
            bytes.append(static_cast<char>(value >> (8 * i)));
    }
    QByteArray replyTo(const QByteArray &packet) {
        assert(packet.size() >= 6 && quint8(packet[4]) == 1);
        const auto opcode = quint8(packet[5]);
        QByteArray payload;
        payload.append(static_cast<char>(opcode));
        payload.append(char(0));
        switch (opcode) {
        case 0x9B: {
            const auto directory = text(packet, 6);
            if (denyDirectories || directories_.contains(directory))
                payload[1] = char(5); // Stock firmware maps EEXIST to NO_PERMISSION.
            else
                directories_.insert(directory);
            break;
        }
        case 0x99: {
            const auto directory = text(packet, 8);
            if (!denyDirectories && directories_.contains(directory)) {
                ++existingDirectoryChecks;
                payload[1] = char(8);
                append32(payload, 3);
                payload.append(char(0x7F));
                payload.append("./\n");
            } else
                payload[1] = char(10);
            break;
        }
        case 0x92: {
            const auto size = quint32(dword(packet, 6));
            const auto path = text(packet, 10);
            events.append("begin:" + path);
            // Match cComCheckForSpace: rounded file KiB + 300 KiB reserve.
            if ((quint64(size) + 1023) / 1024 + 300 > 2048) {
                ++sizeRejections;
                payload[1] = char(9);
                payload.append(char(0xFF));
            } else if (!size) {
                files[path] = {};
                payload[1] = char(8); // Zero-byte BEGIN automatically closes.
                payload.append(char(0x7F));
            } else {
                const auto handle = nextHandle_++;
                handles_[handle] = Transfer{path, size, {}, 0};
                payload.append(static_cast<char>(handle));
            }
            break;
        }
        case 0x94: {
            const auto path = text(packet, 8);
            if (files.contains(path)) {
                const auto content = files.value(path);
                assert(content.size() <= int(word(packet, 6)));
                payload[1] = char(8);
                append32(payload, quint32(content.size()));
                payload.append(char(0x7F));
                payload += content;
            } else {
                payload[1] = char(1);
                append32(payload, 0);
                payload.append(char(0x7F));
            }
            break;
        }
        case 0x93: {
            const auto handle = quint8(packet[6]);
            payload.append(static_cast<char>(handle));
            if (!handles_.contains(handle)) {
                ++zeroByteContinues;
                payload[1] = char(1);
                break;
            }
            auto &transfer = handles_[handle];
            ++transfer.blocks;
            if (failContinueBlock && transfer.blocks == failContinueBlock) {
                failContinueBlock = 0;
                payload[1] = char(5);
                break; // Keep the handle open; host must close it after failure.
            }
            transfer.bytes += packet.mid(7);
            assert(transfer.bytes.size() <= transfer.size);
            if (transfer.bytes.size() == transfer.size) {
                if (transfer.size > 1024 * 1024)
                    ++acceptedLargeFiles;
                files[transfer.path] = transfer.bytes;
                handles_.remove(handle);
                payload[1] = char(8);
            }
            break;
        }
        case 0x98: {
            const auto handle = quint8(packet[6]);
            payload.append(static_cast<char>(handle));
            if (handles_.remove(handle))
                ++closedAfterFailure;
            else
                payload[1] = char(1);
            break;
        }
        default:
            assert(false && "unexpected system command in firmware fixture");
        }
        return payload;
    }
    void serve() {
        QByteArray pending;
        while (running_) {
            fd_set set;
            FD_ZERO(&set);
            FD_SET(master_, &set);
            timeval wait{0, 100000};
            if (select(master_ + 1, &set, nullptr, nullptr, &wait) <= 0)
                continue;
            char data[4096];
            const auto count = ::read(master_, data, sizeof(data));
            if (count <= 0) {
                usleep(1000);
                continue;
            }
            pending.append(data, int(count));
            while (pending.size() >= 2) {
                const auto length = int(word(pending, 0)) + 2;
                if (pending.size() < length)
                    break;
                const auto packet = pending.left(length);
                pending.remove(0, length);
                QByteArray payload;
                const bool system = quint8(packet[4]) == 1;
                if (system)
                    payload = replyTo(packet);
                else {
                    if (quint8(packet[7]) == 0x60 && text(packet, 9).contains("kill -TERM"))
                        events.append("stop-native");
                    else if (quint8(packet[7]) == 0x02)
                        events.append("stop-motors");
                    else if (quint8(packet[7]) == 0xC0)
                        events.append("start");
                    payload = QByteArray(8, '\0'); // LOAD_IMAGE / PROGRAM_START globals.
                    if (packet.mid(7) == QByteArray::fromHex("810160")) {
                        payload.clear();
                        float volts = 7.5f; unsigned bits = 0;
                        std::memcpy(&bits, &volts, sizeof(bits));
                        append32(payload, bits);
                    }
                }
                if (dropNextReply.exchange(false))
                    continue;
                const bool error = system && payload.size() >= 2 && quint8(payload[1]) != 0;
                QByteArray response;
                const auto responseSize = payload.size() + 3;
                response.append(static_cast<char>(responseSize & 255));
                response.append(static_cast<char>(responseSize >> 8));
                response += packet.mid(2, 2);
                response.append(static_cast<char>(system ? (error ? 5 : 3) : 2));
                response += payload;
                // Replies left in the serial/HID queue must not be used as
                // acknowledgement for the request currently in flight.
                const bool create = system && quint8(packet[5]) == 0x9B;
                const auto noMatch = staleOnly.exchange(0);
                const auto oldCount = noMatch ? noMatch : (create ? staleBeforeDirectory.exchange(0) : 0);
                for (int i = 0; i < oldCount; ++i) {
                    auto delayed = response;
                    const quint16 id = quint16(word(packet, 2) - i - 1);
                    delayed[2] = char(id & 255);
                    delayed[3] = char(id >> 8);
                    if (create) delayed[6] = char(0x05);
                    assert(::write(master_, delayed.constData(), size_t(delayed.size())) == delayed.size());
                }
                if (noMatch) continue;
                assert(::write(master_, response.constData(), size_t(response.size())) == response.size());
            }
        }
        assert(handles_.isEmpty());
    }
};

static void delayedReplyRegression() {
    FirmwareTransferFixture firmware;
    EV3Connection connection;
    connection.setTimeout(500);
    assert(connection.connectBluetooth(firmware.port));
    assert(connection.readBattery() == 7.5);
    firmware.staleBeforeDirectory = 24;
    const auto program = EV3Connection::makeLauncher("echo test");
    if (!connection.uploadVmProgram(program, "sinx")) {
        qCritical().noquote() << connection.lastError();
        std::abort();
    }
    const auto uploaded = connection.uploadedProgramPath();
    assert(!uploaded.isEmpty());
    connection.setTimeout(150);
    firmware.staleOnly = 35;
    QElapsedTimer clock;
    clock.start();
    assert(connection.readBattery() < 0);
    assert(clock.elapsed() >= 110 && clock.elapsed() < 750);
    assert(connection.lastError().contains("DIRECT 0x81"));
    assert(connection.lastError().contains(QString::fromUtf8("счётчик")));
    assert(connection.readBattery() == 7.5);
    connection.disconnectDevice();
    firmware.stop();
    assert(firmware.files.value(uploaded) == program);
}

static void uploadRegressions() {
    QTemporaryDir temporary;
    assert(temporary.isValid());
    const auto elfPath = temporary.filePath("program.elf");
    auto elf = [](int size) {
        QByteArray result(size, 'z');
        result.replace(0, 7, QByteArray::fromHex("7F454C46010101"));
        result[18] = char(40); // ELF32 little-endian ARM, the uploader's validation fields.
        result[19] = char(0);
        return result;
    };
    auto writeElf = [&](const QByteArray &bytes) {
        QFile file(elfPath);
        assert(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
        assert(file.write(bytes) == bytes.size());
    };
    const auto configPath = temporary.filePath("studio-config.json");
    { QFile file(configPath); assert(file.open(QIODevice::WriteOnly)); assert(file.write(QByteArray(378, 'c')) == 378); }

    const QMap<QString, QByteArray> unrelated{
        {"../prjs/IOFE_Collision/user.rbf", "KEEP_USER_FILE"},
        {"../prjs/IOFE_Foreign/owner.id", "FOREIGN_OWNER"},
        {"../prjs/IOFE_Foreign/user.rbf", "KEEP_OTHER_PROJECT"}};
    FirmwareTransferFixture firmware(unrelated,
                                     {"../prjs/IOFE_Collision", "../prjs/IOFE_Foreign"});
    EV3Connection connection;
    connection.setTimeout(2000);
    QStringList messages;
    QObject::connect(&connection, &EV3Connection::log, &connection,
                     [&](const QString &message) { messages.append(message); });
    QObject::connect(&connection, &EV3Connection::transferDetail, &connection,
                     [&](const QString &message) { messages.append(message); });
    assert(connection.connectBluetooth(firmware.port));
    const QMap<QString, QString> resources{{"studio-config.json", configPath}};

    // Reproduce successful tiny config followed by rejected unstripped ELF.
    writeElf(elf(13 * 1024 * 1024 + 29));
    assert(!connection.uploadProgram(elfPath, "Retry", resources));
    assert(connection.lastError().contains("BEGIN_DOWNLOAD"));
    assert(connection.lastError().contains("program.elf"));
    assert(connection.lastError().contains("0x09"));
    assert(connection.lastError().contains("13631517"));
    assert(connection.lastError().contains("300"));
    assert(messages.join('\n').contains("studio-config.json (378"));

    // Retry the same project: EEXIST must not be mistaken for access denial.
    const auto largeElf = elf(1024 * 1024 + 71);
    writeElf(largeElf);
    assert(connection.uploadProgram(elfPath, "Retry", resources));
    assert(connection.uploadedProgramMenuName() == "IOFE_Retry");
    const auto menuPath = connection.uploadedProgramPath();
    assert(menuPath == "../prjs/IOFE_Retry/IOFE_Retry.rbf");
    assert(connection.uploadProgram(elfPath, "Retry", resources));
    assert(connection.uploadedProgramPath() == menuPath); // Idempotent marker-owned updates.
    assert(!messages.join('\n').contains("Команда запуска отправлена"));

    assert(connection.startProgram(menuPath)); // Explicit launch remains separate.
    assert(connection.uploadAndRun(elfPath, "Retry", resources)); // Legacy wrapper only.
    assert(connection.uploadProgram(elfPath, "Collision", resources));
    const auto collisionPath = connection.uploadedProgramPath();
    assert(collisionPath.startsWith("../prjs/IOFE_Collision_"));
    assert(connection.uploadProgram(elfPath, "Foreign", resources));
    const auto foreignPath = connection.uploadedProgramPath();
    assert(foreignPath.startsWith("../prjs/IOFE_Foreign_"));
    assert(connection.uploadProgram(elfPath, QString::fromUtf8("Мой робот"), resources));
    assert(connection.uploadedProgramMenuName() == "IOFE_Moy_robot");

    firmware.failContinueBlock = 2;
    assert(!connection.uploadBytes(QByteArray(2500, 'f'), "../prjs/IOFE_Retry/failed.bin"));
    const auto failure = connection.lastError();
    assert(failure.contains("CONTINUE_DOWNLOAD"));
    assert(failure.contains("0x05"));
    assert(failure.contains("900 байт"));
    assert(connection.uploadBytes(QByteArray(2500, 'g'), "../prjs/IOFE_Retry/failed.bin"));
    assert(connection.uploadBytes({}, "../prjs/IOFE_Retry/empty.bin"));

    firmware.dropNextReply = true;
    connection.setTimeout(100);
    assert(connection.readBattery() < 0);
    assert(connection.lastError().contains("DIRECT 0x81"));
    assert(connection.lastError().contains(QString::fromUtf8("счётчик")));
    assert(connection.lastError().contains(QString::fromUtf8("чтение ответа")));
    assert(connection.readBattery() == 7.5); // A timed-out counter does not poison the next reply.
    connection.setTimeout(2000);

    // A genuine inaccessible directory still fails; no blindly accepting status 5.
    firmware.denyDirectories = true;
    assert(!connection.uploadProgram(elfPath, "Denied", resources));
    assert(connection.lastError().contains("CREATE_DIR"));
    assert(connection.lastError().contains("0x05"));
    connection.disconnectDevice();
    firmware.stop();
    assert(firmware.sizeRejections == 1);
    assert(firmware.acceptedLargeFiles == 6);
    assert(firmware.existingDirectoryChecks >= 3);
    assert(firmware.closedAfterFailure == 1);
    assert(firmware.zeroByteContinues == 0);
    assert(firmware.files.value("../prjs/IOFE_Retry/program.elf") == largeElf);
    assert(firmware.files.value("../prjs/IOFE_Retry/studio-config.json") == QByteArray(378, 'c'));
    assert(firmware.files.value("../prjs/IOFE_Retry/failed.bin") == QByteArray(2500, 'g'));
    assert(firmware.files.contains("../prjs/IOFE_Retry/empty.bin"));
    verifyManagedLauncher(firmware.files.value(menuPath));
    verifyManagedLauncher(firmware.files.value(collisionPath));
    for (auto item = unrelated.cbegin(); item != unrelated.cend(); ++item)
        assert(firmware.files.value(item.key()) == item.value());
    assert(firmware.events.count("start") == 2); // No automatic launch by any uploadProgram call.
    assert(!firmware.events.contains("stop-motors")); // Upload cannot stop another VM project.
    const auto firstStart = firmware.events.indexOf("start");
    const auto nextUpload = firmware.events.indexOf(
        "begin:../prjs/IOFE_Retry/studio-config.json", firstStart + 1);
    const auto nativeStop = firmware.events.indexOf("stop-native", firstStart + 1);
    assert(firstStart >= 0 && nativeStop > firstStart);
    assert(nextUpload > nativeStop); // Stop only the owned process before replacing resources/ELF.
}

static void vmUploadRegressions() {
    FirmwareTransferFixture firmware;
    EV3Connection prepared;
    assert(prepared.connectBluetooth(firmware.port));
    assert(prepared.readBattery() == 7.5);
    EV3Connection connection;
    connection.takeConnection(prepared);
    assert(connection.isConnected() && !prepared.isConnected());
    assert(connection.readBattery() == 7.5);

    const auto program = QByteArray::fromHex(
        "4C45474F1D0000006800010000000000" // LEGO image header.
        "1C0000000000000000000000"         // One VM thread, code offset 28.
        "0A");                            // OBJECT_END.
    auto badOffset = program;
    badOffset[16] = 0x70;
    assert(!connection.uploadVmProgram({}, "Fast"));
    assert(!connection.uploadVmProgram(badOffset, "Fast"));
    assert(!connection.uploadVmProgram(program.left(28), "Fast"));
    assert(connection.uploadVmProgram(program, "Fast"));
    const auto fastPath = connection.uploadedProgramPath();
    assert(fastPath == "../prjs/IOFE_Fast/IOFE_Fast.rbf");
    assert(connection.uploadedProgramMenuName() == "IOFE_Fast");
    assert(connection.activeProgramDirectory().isEmpty());
    assert(connection.connectBluetooth(firmware.port));
    assert(connection.uploadedProgramPath() == fastPath); // Reuse the established handle and state.
    assert(connection.uploadVmProgram(program, "Fast"));

    QTemporaryDir temporary;
    assert(temporary.isValid());
    QFile file(temporary.filePath("program.elf"));
    QByteArray elf(120, 'x');
    elf.replace(0, 7, QByteArray::fromHex("7F454C46010101"));
    elf[18] = char(40); // ARM ELF.
    elf[19] = char(0);
    assert(file.open(QIODevice::WriteOnly) && file.write(elf) == elf.size());
    file.close();
    assert(connection.uploadProgram(file.fileName(), "Fast"));
    assert(!connection.activeProgramDirectory().isEmpty());
    assert(connection.startProgram(connection.uploadedProgramPath()));
    connection.disconnectDevice();
    assert(connection.uploadedProgramPath().isEmpty());
    assert(connection.connectBluetooth(firmware.port));
    assert(connection.uploadVmProgram(program, "Fast"));

    firmware.failContinueBlock = 1;
    assert(!connection.uploadVmProgram(program, "Fast"));
    assert(connection.uploadedProgramPath().isEmpty());
    assert(connection.uploadVmProgram(program, "Fast"));
    connection.disconnectDevice();
    firmware.stop();

    assert(firmware.events.count("stop-native") == 1); // Native → VM after reconnect.
    assert(firmware.events.count("start") == 1); // Loading and starting remain separate.
    assert(firmware.events.count(QString("begin:") + fastPath) == 6);
    assert(firmware.events.count("begin:../prjs/IOFE_Fast/program.elf") == 1);
    assert(firmware.events.count("begin:../prjs/IOFE_Fast/owner.id") == 1);
    assert(firmware.existingDirectoryChecks == 1); // Warm uploads verify just the ownership marker.
    assert(firmware.closedAfterFailure == 1);
    assert(firmware.files.value(fastPath) == program);
}
#endif

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const auto frame = EV3Connection::frame(0x1234, QByteArray::fromHex("92010203"), true);
    assert(frame == QByteArray::fromHex("070034120192010203"));
    const auto direct = EV3Connection::frame(9, QByteArray::fromHex("810160"), false, 4, 2);
    assert(direct == QByteArray::fromHex("08000900000408810160"));
    assert(EV3Connection::frame(0, {}, false, 1024).isEmpty());
    assert(EV3Connection::frame(0, QByteArray(1013, 0), true).isEmpty());
    const auto launcher = EV3Connection::makeLauncher(QStringLiteral("/home/root/hello"));
    assert(launcher.startsWith("LEGO"));
    assert(dword(launcher, 4) == unsigned(launcher.size()));
    assert(word(launcher, 8) == 104 && word(launcher, 10) == 1);
    assert(dword(launcher, 16) == 28);
    assert(dword(launcher, 24) == 8);
    assert(quint8(launcher[28]) == 0x60 && quint8(launcher[29]) == 0x84);
    assert(launcher.endsWith(QByteArray::fromHex("00400a")));
    assert(EV3Connection::safeProgramName(QStringLiteral("a;rm -rf /")) == QStringLiteral("a_rm_-rf__"));
#ifndef Q_OS_WIN
    // Exercise the actual serial framing and upload status validation without a brick.
    int master = -1, slave = -1;
    char serialPath[256] = {};
    assert(openpty(&master, &slave, serialPath, nullptr, nullptr) == 0);
    ::close(slave);
    std::atomic<bool> running{true};
    QByteArray receivedFile;
    int requests = 0;
    std::thread brick([&] {
        QByteArray pending;
        while (running.load()) {
            fd_set set;
            FD_ZERO(&set);
            FD_SET(master, &set);
            timeval wait{0, 100000};
            if (select(master + 1, &set, nullptr, nullptr, &wait) <= 0)
                continue;
            char data[4096];
            auto count = ::read(master, data, sizeof(data));
            if (count <= 0) {
                usleep(1000);
                continue;
            }
            pending.append(data, int(count));
            while (pending.size() >= 2) {
                int length = int(word(pending, 0)) + 2;
                if (pending.size() < length)
                    break;
                auto packet = pending.left(length);
                pending.remove(0, length);
                ++requests;
                const auto isSystem = quint8(packet[4]) == 1;
                QByteArray payload;
                if (isSystem) {
                    const auto opcode = quint8(packet[5]);
                    payload.append(char(opcode));
                    payload.append(char(0));
                    if (opcode == 0x92) {
                        assert(dword(packet, 6) == 1850);
                        payload.append(char(3));
                    } else if (opcode == 0x93) {
                        assert(quint8(packet[6]) == 3);
                        receivedFile += packet.mid(7);
                        payload.append(char(3));
                        if (receivedFile.size() == 1850)
                            payload[1] = char(8);
                    } else if (opcode == 0x99) {
                        payload.append(QByteArray::fromHex("0500000001"));
                        payload.append("demo\n");
                    }
                } else {
                    if (packet.mid(7) == QByteArray::fromHex("810160")) {
                        float volts = 7.5f;
                        unsigned bits;
                        std::memcpy(&bits, &volts, 4);
                        for (int n = 0; n < 4; ++n)
                            payload.append(char(bits >> (8 * n)));
                    }
                }
                const bool errorReply = isSystem && payload.size() > 1 && quint8(payload[1]) != 0;
                QByteArray response;
                response.append(char((payload.size() + 3) & 255));
                response.append(char((payload.size() + 3) >> 8));
                response += packet.mid(2, 2);
                response.append(char(isSystem ? (errorReply ? 5 : 3) : 2));
                response += payload;
                // Fragment responses intentionally: COM/BT reads need not return a whole frame.
                ::write(master, response.constData(), 1);
                usleep(1000);
                ::write(master, response.constData() + 1, size_t(response.size() - 1));
            }
        }
    });
    EV3Connection connection;
    connection.setTimeout(2000);
    assert(connection.connectBluetooth(QString::fromLocal8Bit(serialPath)));
    assert(connection.uploadBytes(QByteArray(1850, 'x'), QStringLiteral("../prjs/test.bin")));
    assert(connection.readBattery() == 7.5);
    assert(connection.listFiles().contains(QStringLiteral("demo")));
    connection.disconnectDevice();
    running = false;
    brick.join();
    ::close(master);
    assert(receivedFile == QByteArray(1850, 'x'));
    assert(requests == 6);
    delayedReplyRegression();
    uploadRegressions();
    vmUploadRegressions();
#endif
    std::cout << "EV3 protocol codec and serial transfer checks passed\n";
}
