// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <cstring>

#include "sim_avr.h"
#include "avr_eeprom.h"

namespace studio::arduino {
namespace avr_firmware {

// Use the same Intel HEX images produced by Arduino CLI on all hosts.
template <typename WriteRecord>
bool readHex(const QString &path, QString *reason, WriteRecord writeRecord) {
    QFile file(path);
    auto fail = [&](const char *message) {
        *reason = QFileInfo(path).fileName() + QStringLiteral(" — ") + QString::fromUtf8(message);
        return false;
    };
    if (!file.open(QIODevice::ReadOnly) || file.size() > 4 * 1024 * 1024)
        return fail("Не удалось открыть HEX-образ.");

    quint32 base = 0;
    bool eof = false;
    while (!file.atEnd()) {
        const auto line = file.readLine(524).trimmed();
        if (line.isEmpty()) continue;
        if (eof || !line.startsWith(':') || line.size() < 11 || line.size() % 2 != 1)
            return fail("Неверная запись Intel HEX.");
        for (auto i = 1; i < line.size(); ++i) {
            const char ch = line.at(i);
            if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f') || (ch >= 'A' && ch <= 'F')))
                return fail("Неверный символ HEX.");
        }
        const auto record = QByteArray::fromHex(line.mid(1));
        const auto count = quint8(record.at(0));
        if (record.size() != count + 5) return fail("Длина записи HEX не совпадает.");
        unsigned sum = 0;
        for (const char byte : record) sum += quint8(byte);
        if (sum & 255) return fail("Контрольная сумма HEX не совпадает.");

        const auto address = quint32(quint8(record.at(1))) * 256 + quint8(record.at(2));
        const auto kind = quint8(record.at(3));
        const auto *const data = record.constData() + 4;
        if (kind == 0) {
            if (!writeRecord(quint64(base) + address, data, count))
                return fail("HEX-образ выходит за границы памяти выбранного микроконтроллера.");
            continue;
        }
        if (address != 0) return fail("Неверный адрес служебной записи HEX.");
        switch (kind) {
        case 1:
            if (count != 0) return fail("Неверная запись конца HEX.");
            eof = true;
            break;
        case 2:
        case 4:
            if (count != 2) return fail("Неверная запись расширенного адреса HEX.");
            base = (quint32(quint8(data[0])) * 256 + quint8(data[1])) << (kind == 2 ? 4 : 16);
            break;
        case 3:
        case 5:
            if (count != 4) return fail("Неверная запись адреса запуска HEX.");
            break;
        default:
            return fail("Неподдержанная запись HEX.");
        }
    }
    if (file.error() != QFile::NoError || !eof) return fail("HEX-образ не завершён.");
    return true;
}

inline bool writeBytes(QByteArray &image, quint64 offset, const char *data, quint8 count) {
    const auto size = quint64(image.size());
    if (offset > size || count > size - offset) return false;
    std::memcpy(image.data() + offset, data, count);
    return true;
}

}

struct AvrFirmwareConfiguration {
    bool lowFuseSupplied = false;
    bool highFuseSupplied = false;
};

inline bool loadAvrFirmwareImage(QString firmwarePath, avr_t *avr, const QString &board,
                                AvrFirmwareConfiguration &configuration, QString *reason) {
    if (firmwarePath.endsWith(".elf", Qt::CaseInsensitive)) {
        firmwarePath.chop(4);
        firmwarePath += ".hex";
    }
    QByteArray flash(int(avr->flashend + 1), char(0xff));
    QByteArray eeprom(int(avr->e2end + 1), char(0xff));
    // AVR GNU linker address spaces for EEPROM, fuses and lock bits.
    constexpr quint64 eepromBase = 0x810000;
    constexpr quint64 fuseBase = 0x820000;
    constexpr quint64 lockBase = 0x830000;
    QByteArray fuses(reinterpret_cast<const char *>(avr->fuse), 3);
    fuses[AVR_FUSE_LOW] = char(0xff); // Standard Arduino oscillator, CKDIV8 unprogrammed.
    if (board != "mega") {
        fuses[AVR_FUSE_HIGH] = char(board == "uno" ? 0xde : 0xda);
        fuses[AVR_FUSE_EXT] = char(0xfd);
    }
    auto lockBits = avr->lockbits;
    unsigned flashEnd = 0;
    bool hasEeprom = false;
    auto writeEeprom = [&](quint64 offset, const char *data, quint8 count) {
        hasEeprom |= count != 0;
        return avr_firmware::writeBytes(eeprom, offset, data, count);
    };
    if (!avr_firmware::readHex(firmwarePath, reason, [&](quint64 address, const char *data, quint8 count) {
        if (address >= eepromBase && address < fuseBase)
            return writeEeprom(address - eepromBase, data, count);
        if (address >= fuseBase && address < lockBase) {
            const auto offset = address - fuseBase;
            if (!avr_firmware::writeBytes(fuses, offset, data, count)) return false;
            configuration.lowFuseSupplied |= offset == AVR_FUSE_LOW && count > 0;
            configuration.highFuseSupplied |= offset <= AVR_FUSE_HIGH && offset + count > AVR_FUSE_HIGH;
            return true;
        }
        if (address == lockBase && count == 1) {
            lockBits = quint8(data[0]);
            return true;
        }
        if (!avr_firmware::writeBytes(flash, address, data, count)) return false;
        if (count != 0) flashEnd = qMax(flashEnd, unsigned(address + count));
        return true;
    })) return false;
    if (!flashEnd) {
        *reason = QStringLiteral("HEX-прошивка пуста.");
        return false;
    }

    const QFileInfo hex(firmwarePath);
    const auto eep = hex.path() + '/' + hex.completeBaseName() + QStringLiteral(".eep");
    if (QFileInfo::exists(eep) && !avr_firmware::readHex(eep, reason, writeEeprom)) return false;
    if (hasEeprom) {
        avr_eeprom_desc_t data{reinterpret_cast<uint8_t *>(eeprom.data()), 0, unsigned(eeprom.size())};
        if (avr_ioctl(avr, AVR_IOCTL_EEPROM_SET, &data) != 0) {
            *reason = QStringLiteral("Не удалось загрузить образ EEPROM.");
            return false;
        }
    }
    std::memcpy(avr->fuse, fuses.constData(), fuses.size());
    avr->lockbits = lockBits;
    avr_loadcode(avr, reinterpret_cast<uint8_t *>(flash.data()), flashEnd, 0);
    avr->codeend = flashEnd;
    return true;
}

}
