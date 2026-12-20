#include "../app/Localization.h"
#include "EV3Connection.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QThread>
#include <QMutexLocker>
#include <QCryptographicHash>
#include <QtEndian>
#include <algorithm>
#include <cstring>
#include <limits>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <setupapi.h>
extern "C" {
#include <hidsdi.h>
}
#else
#include <fcntl.h>
#include <unistd.h>
#include <termios.h>
#include <sys/select.h>
#include <errno.h>
#endif

#ifdef Q_OS_MACOS
#include <hidapi.h>
#include <hidapi_darwin.h>
#endif

namespace studio {
namespace {
#ifdef Q_OS_MACOS
QMutex macHidManagerMutex;
#endif

QByteArray byte(quint8 value) {
    return QByteArray(1, static_cast<char>(value));
}

void u16(QByteArray &a, quint16 value) {
    a.append(char(value & 255));
    a.append(char(value >> 8));
}

void u32(QByteArray &a, quint32 value) {
    for (int i = 0; i < 4; ++i)
        a.append(char((value >> (8 * i)) & 255));
}

quint16 r16(const QByteArray &a, int p) {
    return quint16(quint8(a[p])) | quint16(quint8(a[p + 1])) << 8;
}

quint32 r32(const QByteArray &a, int p) {
    quint32 v = 0;
    for (int i = 0; i < 4; ++i)
        v |= quint32(quint8(a[p + i])) << (8 * i);
    return v;
}

bool isVmImage(const QByteArray &program) {
    constexpr int imageHeaderSize = 16;
    constexpr int objectHeaderSize = 12;
    if (program.size() < imageHeaderSize || !program.startsWith("LEGO") ||
        r32(program, 4) != quint64(program.size()))
        return false;
    const int objectCount = r16(program, 10);
    const int codeStart = imageHeaderSize + objectHeaderSize * objectCount;
    if (!objectCount || codeStart >= program.size())
        return false;
    for (int header = imageHeaderSize; header < codeStart; header += objectHeaderSize) {
        const auto offset = r32(program, header);
        // Stock firmware also accepts an implicit offset and computes it when loading.
        if (offset && (offset < quint32(codeStart) || offset >= quint64(program.size())))
            return false;
    }
    return true;
}

QByteArray nul(const QString &s) {
    auto a = s.toUtf8();
    a.append('\0');
    return a;
}

QString shellQuote(QString text) {
    return "'" + text.replace("'", "'\\''") + "'";
}

QString readableProjectStem(const QString &name) {
    static const QString cyrillic = QString::fromUtf8("абвгдеёжзийклмнопрстуфхцчшщъыьэюя");
    static const QStringList latin{"a", "b", "v", "g", "d", "e", "yo", "zh", "z", "i", "y",
                                   "k", "l", "m", "n", "o", "p", "r", "s", "t", "u", "f",
                                   "kh", "ts", "ch", "sh", "sch", "", "y", "", "e", "yu", "ya"};
    QString result;
    for (const auto character : name.simplified()) {
        const auto index = cyrillic.indexOf(character.toLower());
        if (index >= 0) {
            auto text = latin[int(index)];
            if (character.isUpper() && !text.isEmpty())
                text[0] = text[0].toUpper();
            result += text;
        } else if (character.unicode() < 128 &&
                   (character.isLetterOrNumber() || character == '_' || character == '-')) {
            result += character;
        } else {
            result += '_';
        }
    }
    result.replace(QRegularExpression(QStringLiteral("_+")), QStringLiteral("_"));
    while (result.startsWith('_')) result.remove(0, 1);
    while (result.endsWith('_')) result.chop(1);
    return result.isEmpty() ? QStringLiteral("Project") : result;
}

QString statusText(quint8 code) {
    switch (code) {
    case 0:
        return QString();
    case 1:
        return QStringLiteral("Неизвестный дескриптор файла или путь не существует");
    case 2:
        return QStringLiteral("Файл ещё не готов");
    case 3:
        return QStringLiteral("Повреждённый файл");
    case 4:
        return QStringLiteral("Нет свободных дескрипторов");
    case 5:
        return QStringLiteral("Нет доступа к файлу");
    case 6:
        return QStringLiteral("Недопустимый путь");
    case 7:
        return QStringLiteral("Имя файла уже используется");
    case 8:
        return QStringLiteral("Конец файла");
    case 9:
        return QStringLiteral("EV3 отклонил размер файла (SIZE_ERROR)");
    case 10:
        return QStringLiteral("Неизвестная ошибка EV3");
    case 11:
        return QStringLiteral("Недопустимое имя файла");
    case 12:
        return QStringLiteral("Недопустимое соединение");
    default:
        return QStringLiteral("Код ошибки EV3: %1").arg(code);
    }
}
#ifdef Q_OS_WIN
bool isEv3HardwareId(QStringView id) {
    return id.contains(u"vid_0694&pid_0005", Qt::CaseInsensitive);
}

bool hasEv3HardwareId(HDEVINFO devices, SP_DEVINFO_DATA &device) {
    // Standard USB HID paths contain the IDs. Check the registry property for
    // interfaces with a driver-defined path before requesting an I/O handle.
    wchar_t ids[512]{};
    DWORD type = 0, bytes = 0;
    if (!SetupDiGetDeviceRegistryPropertyW(devices, &device, SPDRP_HARDWAREID, &type,
                                           reinterpret_cast<PBYTE>(ids), DWORD(sizeof(ids)), &bytes) ||
        type != REG_MULTI_SZ || bytes > sizeof(ids))
        return false;
    const auto *end = ids + bytes / sizeof(wchar_t);
    for (const auto *id = ids; id < end && *id;) {
        const auto *separator = std::find(id, end, L'\0');
        if (isEv3HardwareId(QString::fromWCharArray(id, separator - id)))
            return true;
        if (separator == end)
            break;
        id = separator + 1;
    }
    return false;
}

bool deviceRemoved(DWORD error) {
    return error == ERROR_INVALID_HANDLE || error == ERROR_DEVICE_NOT_CONNECTED ||
           error == ERROR_NO_SUCH_DEVICE;
}

QString nativeError(DWORD code = GetLastError()) {
    LPWSTR message = nullptr;
    FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                       FORMAT_MESSAGE_IGNORE_INSERTS,
                   nullptr, code, 0, reinterpret_cast<LPWSTR>(&message), 0, nullptr);
    QString text = message ? QString::fromWCharArray(message).trimmed() : QString::number(code);
    if (message)
        LocalFree(message);
    return QStringLiteral("Win32 %1: %2").arg(code).arg(text);
}

struct WindowsOperation {
    OVERLAPPED state{};
    QByteArray bytes;
    ~WindowsOperation() { if (state.hEvent) CloseHandle(state.hEvent); }
};

// A defective/unplugged driver may not finish cancellation immediately. The GUI
// must remain bounded, while OVERLAPPED and its buffer must outlive kernel I/O.
// Only that rare case is retired to a detached cleanup worker, after closing the
// device. It never touches a QObject or a later connection.
DWORD WINAPI finishRetiredOperation(void *pointer) {
    std::unique_ptr<WindowsOperation> operation(static_cast<WindowsOperation *>(pointer));
    for (;;) {
        const auto wait = WaitForSingleObject(operation->state.hEvent, 1000);
        if (wait == WAIT_OBJECT_0)
            break;
        if (wait != WAIT_TIMEOUT)
            Sleep(1000); // Keep kernel-owned storage alive even under a faulty driver.
    }
    return 0;
}

struct WindowsIoResult {
    bool ok = false, timedOut = false, deviceClosed = false;
    DWORD error = ERROR_SUCCESS, count = 0;
    QByteArray bytes;
};

WindowsIoResult windowsIo(HANDLE device, bool writing, QByteArray bytes, DWORD timeout) {
    WindowsIoResult result;
    auto operation = std::make_unique<WindowsOperation>();
    operation->bytes = std::move(bytes);
    operation->state.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!operation->state.hEvent) {
        result.error = GetLastError();
        return result;
    }
    const BOOL started = writing
        ? WriteFile(device, operation->bytes.constData(), DWORD(operation->bytes.size()),
                    nullptr, &operation->state)
        : ReadFile(device, operation->bytes.data(), DWORD(operation->bytes.size()),
                   nullptr, &operation->state);
    const auto startError = started ? ERROR_SUCCESS : GetLastError();
    if (started) {
        // For OVERLAPPED handles Microsoft specifies GetOverlappedResult as the
        // byte-count source, including operations completed immediately.
        if (GetOverlappedResult(device, &operation->state, &result.count, FALSE)) {
            result.ok = true;
        } else {
            result.error = GetLastError();
            if (result.error != ERROR_IO_INCOMPLETE)
                return result;
        }
    } else {
        result.error = startError; // Captured before waiting, cancelling or closing anything.
        if (result.error != ERROR_IO_PENDING)
            return result;
    }
    if (!result.ok) {
        const auto wait = WaitForSingleObject(operation->state.hEvent, timeout);
        if (wait == WAIT_OBJECT_0) {
            if (GetOverlappedResult(device, &operation->state, &result.count, FALSE)) {
                result.ok = true;
                result.error = ERROR_SUCCESS;
            } else {
                result.error = GetLastError();
                if (result.error != ERROR_IO_INCOMPLETE)
                    return result; // Completed operation, including ERROR_OPERATION_ABORTED.
            }
        } else {
            result.timedOut = wait == WAIT_TIMEOUT;
            result.error = result.timedOut ? ERROR_TIMEOUT
                                          : (wait == WAIT_FAILED ? GetLastError() : ERROR_GEN_FAILURE);
        }
        if (!result.ok) {
            // Preserve the original wait/result error, not CancelIoEx's LastError.
            CancelIoEx(device, &operation->state);
            auto drained = WaitForSingleObject(operation->state.hEvent, 1000);
            if (drained == WAIT_OBJECT_0) {
                DWORD ignored = 0;
                GetOverlappedResult(device, &operation->state, &ignored, FALSE);
            } else {
                CloseHandle(device);
                result.deviceClosed = true;
                drained = WaitForSingleObject(operation->state.hEvent, 1000);
                if (drained != WAIT_OBJECT_0) {
                    auto *retired = operation.release();
                    const auto worker = CreateThread(nullptr, 0, finishRetiredOperation,
                                                     retired, 0, nullptr);
                    if (worker)
                        CloseHandle(worker);
                    // If the OS cannot create a cleanup worker, retain this one
                    // kernel-owned allocation rather than free an in-flight buffer.
                }
            }
            return result;
        }
    }
    result.bytes = std::move(operation->bytes);
    if (!writing)
        result.bytes.resize(int(result.count));
    return result;
}
#endif
} // namespace

struct EV3Connection::Native {
#ifdef Q_OS_WIN
    HANDLE handle = INVALID_HANDLE_VALUE;
    int inputReport = 1025, outputReport = 1025;
#else
    int handle = -1;
#ifdef Q_OS_MACOS
    hid_device *usb = nullptr;
#endif
#endif
};

EV3Connection::EV3Connection(QObject *parent) : QObject(parent), native_(new Native) {}

EV3Connection::~EV3Connection() {
    disconnectDevice();
}

bool EV3Connection::fail(const QString &message) {
    error_ = message;
    emit log(message);
    return false;
}

bool EV3Connection::isConnected() const {
    return transport_ != Transport::None;
}

QString EV3Connection::name() const {
    return name_;
}

QString EV3Connection::lastError() const {
    return error_;
}

EV3Connection::Transport EV3Connection::transport() const {
    return transport_;
}

void EV3Connection::setTimeout(int ms) {
    timeout_ = std::max(100, std::min(ms, 60000));
}

QString EV3Connection::activeProgramDirectory() const {
    return activeDir_;
}

QString EV3Connection::uploadedProgramPath() const { return uploadedRbf_; }
QString EV3Connection::uploadedProgramMenuName() const { return uploadedMenuName_; }

static QStringList discoverEv3Hid(bool updating) {
    QStringList paths;
#ifdef Q_OS_WIN
    GUID guid;
    HidD_GetHidGuid(&guid);
    HDEVINFO info = SetupDiGetClassDevsW(&guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (info == INVALID_HANDLE_VALUE)
        return paths;
    for (DWORD i = 0;; ++i) {
        SP_DEVICE_INTERFACE_DATA entry{};
        entry.cbSize = sizeof(entry);
        if (!SetupDiEnumDeviceInterfaces(info, nullptr, &guid, i, &entry))
            break;
        DWORD needed = 0;
        SetupDiGetDeviceInterfaceDetailW(info, &entry, nullptr, 0, &needed, nullptr);
        if (needed < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W))
            continue;
        QByteArray buffer(int(needed), 0);
        auto detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W *>(buffer.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        SP_DEVINFO_DATA device{};
        device.cbSize = sizeof(device);
        if (!SetupDiGetDeviceInterfaceDetailW(info, &entry, detail, needed, nullptr, &device))
            continue;
        const auto path = QString::fromWCharArray(detail->DevicePath);
        if (updating ? path.contains(u"vid_0694&pid_0006", Qt::CaseInsensitive) : isEv3HardwareId(path) || (!path.contains(u"vid_", Qt::CaseInsensitive) &&
                                     hasEv3HardwareId(info, device)))
            paths.append(path);
    }
    SetupDiDestroyDeviceInfoList(info);
#elif defined(Q_OS_MACOS)
    QMutexLocker lock(&macHidManagerMutex);
    auto *devices = hid_enumerate(0x0694, updating ? 0x0006 : 0x0005);
    for (auto *device = devices; device; device = device->next) {
        if (device->bus_type == HID_API_BUS_USB && device->path)
            paths.append(QString::fromUtf8(device->path));
    }
    hid_free_enumeration(devices);
    paths.removeDuplicates();
#else
    for (const auto &entry : QDir(QStringLiteral("/sys/class/hidraw"))
                                 .entryList({QStringLiteral("hidraw*")}, QDir::Dirs | QDir::NoDotAndDotDot)) {
        QFile f(QStringLiteral("/sys/class/hidraw/%1/device/uevent").arg(entry));
        if (f.open(QIODevice::ReadOnly)) {
            const auto data = f.readAll().toUpper();
            if (data.contains(updating ? "00000694:00000006" : "00000694:00000005"))
                paths.append(QStringLiteral("/dev/") + entry);
        }
    }
#endif
    return paths;
}


// The bootloader is never returned for application upload or execution.
QStringList EV3Connection::discoverUSB() { return discoverEv3Hid(false); }
QStringList EV3Connection::discoverUpdateUSB() { return discoverEv3Hid(true); }

QStringList EV3Connection::discoverBluetoothPorts() {
    QStringList ports;
#ifdef Q_OS_WIN
    wchar_t target[1024];
    for (int n = 1; n <= 256; ++n) {
        const auto p = QStringLiteral("COM%1").arg(n);
        if (QueryDosDeviceW(reinterpret_cast<LPCWSTR>(p.utf16()), target, 1024))
            ports.append(p);
    }
#else
    for (const auto &p :
         QDir(QStringLiteral("/dev"))
             .entryList({QStringLiteral("rfcomm*"), QStringLiteral("tty.EV3*"), QStringLiteral("cu.EV3*")},
                        QDir::System | QDir::Files))
        ports.append(QStringLiteral("/dev/") + p);
#endif
    return ports;
}

void EV3Connection::disconnectDevice() {
    const bool wasConnected = isConnected();
#ifdef Q_OS_WIN
    if (native_->handle != INVALID_HANDLE_VALUE) {
        CancelIoEx(native_->handle, nullptr);
        CloseHandle(native_->handle);
        native_->handle = INVALID_HANDLE_VALUE;
    }
#else
#ifdef Q_OS_MACOS
    if (native_->usb) {
        hid_close(native_->usb);
        native_->usb = nullptr;
    }
#endif
    if (native_->handle >= 0) {
        ::close(native_->handle);
        native_->handle = -1;
    }
#endif
    pending_.clear();
    name_.clear();
    endpoint_.clear();
    activeDir_.clear();
    uploadedRbf_.clear();
    uploadedMenuName_.clear();
    vmOnlyFolders_.clear();
    transport_ = Transport::None;
    if (wasConnected)
        emit connectionChanged(false);
}

void EV3Connection::takeConnection(EV3Connection &ready) {
    if (isConnected() || !ready.isConnected())
        return;
    native_.swap(ready.native_);
    std::swap(transport_, ready.transport_);
    std::swap(counter_, ready.counter_);
    pending_.swap(ready.pending_);
    name_.swap(ready.name_);
    endpoint_.swap(ready.endpoint_);
    activeDir_.swap(ready.activeDir_);
    uploadedRbf_.swap(ready.uploadedRbf_);
    uploadedMenuName_.swap(ready.uploadedMenuName_);
    vmOnlyFolders_.swap(ready.vmOnlyFolders_);
    error_.clear();
    emit ready.connectionChanged(false);
    emit connectionChanged(true);
    emit log(QStringLiteral("Подключено: ") + name_);
}

bool EV3Connection::connectUSB(const QString &requested) {
    if (transport_ == Transport::USB && (requested.isEmpty() || requested == endpoint_)) {
        error_.clear();
        return true;
    }
    disconnectDevice();
    error_.clear();
    QString path = requested;
    if (path.isEmpty()) {
        const auto paths = discoverUSB();
        if (paths.isEmpty())
            return fail(
                QStringLiteral("EV3 по USB не найден. Проверь кабель, питание и штатную прошивку LEGO."));
        path = paths.first();
    }
#ifdef Q_OS_WIN
    native_->handle = CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), GENERIC_READ | GENERIC_WRITE,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                  FILE_FLAG_OVERLAPPED, nullptr);
    if (native_->handle == INVALID_HANDLE_VALUE)
        return fail(QStringLiteral("Не удалось открыть USB EV3: ") + nativeError());
    native_->inputReport = native_->outputReport = 1025;
    PHIDP_PREPARSED_DATA pp = nullptr;
    if (HidD_GetPreparsedData(native_->handle, &pp)) {
        HIDP_CAPS caps{};
        if (HidP_GetCaps(pp, &caps) == HIDP_STATUS_SUCCESS) {
            native_->inputReport = caps.InputReportByteLength;
            native_->outputReport = caps.OutputReportByteLength;
        }
        HidD_FreePreparsedData(pp);
    }
#elif defined(Q_OS_MACOS)
    if (!requested.isEmpty() && !discoverUSB().contains(path))
        return fail(QStringLiteral("Выбранный USB EV3 больше не подключён."));
    QMutexLocker lock(&macHidManagerMutex);
    hid_darwin_set_open_exclusive(0);
    native_->usb = hid_open_path(path.toUtf8().constData());
    if (!native_->usb) {
        const auto error = QString::fromWCharArray(hid_error(nullptr));
        lock.unlock();
        return fail(QStringLiteral("Не удалось открыть USB EV3: ") + error);
    }
    lock.unlock();
#else
    native_->handle = ::open(path.toLocal8Bit().constData(), O_RDWR | O_NONBLOCK);
    if (native_->handle < 0)
        return fail(QStringLiteral("Не удалось открыть USB EV3: ") + QString::fromLocal8Bit(strerror(errno)));
#endif
    transport_ = Transport::USB;
    endpoint_ = path;
    name_ = QStringLiteral("EV3 · USB");
    emit connectionChanged(true);
    emit log(QStringLiteral("Подключено: ") + name_);
    return true;
}

bool EV3Connection::connectBluetooth(const QString &requested) {
    const auto endpoint = requested.trimmed();
    if (transport_ == Transport::Bluetooth && endpoint == endpoint_) {
        error_.clear();
        return true;
    }
    disconnectDevice();
    error_.clear();
    if (endpoint.isEmpty())
        return fail(QStringLiteral("Выбери исходящий Bluetooth COM-порт сопряжённого EV3."));
#ifdef Q_OS_WIN
    QString path = endpoint;
    if (!path.startsWith(QStringLiteral("\\\\.\\")))
        path = QStringLiteral("\\\\.\\") + path;
    native_->handle = CreateFileW(reinterpret_cast<LPCWSTR>(path.utf16()), GENERIC_READ | GENERIC_WRITE, 0,
                                  nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
    if (native_->handle == INVALID_HANDLE_VALUE)
        return fail(QStringLiteral("Не удалось открыть Bluetooth-порт: ") + nativeError());
    DCB dcb{};
    dcb.DCBlength = sizeof(dcb);
    if (GetCommState(native_->handle, &dcb)) {
        dcb.BaudRate = 115200;
        dcb.ByteSize = 8;
        dcb.Parity = NOPARITY;
        dcb.StopBits = ONESTOPBIT;
        dcb.fBinary = TRUE;
        dcb.fOutxCtsFlow = FALSE;
        dcb.fOutxDsrFlow = FALSE;
        dcb.fDtrControl = DTR_CONTROL_DISABLE;
        dcb.fRtsControl = RTS_CONTROL_DISABLE;
        SetCommState(native_->handle, &dcb);
    }
    COMMTIMEOUTS timeouts{};
    timeouts.ReadIntervalTimeout = MAXDWORD;
    timeouts.ReadTotalTimeoutConstant = 100;
    SetCommTimeouts(native_->handle, &timeouts);
    PurgeComm(native_->handle, PURGE_RXCLEAR | PURGE_TXCLEAR);
#else
    native_->handle = ::open(endpoint.toLocal8Bit().constData(), O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (native_->handle < 0)
        return fail(QStringLiteral("Не удалось открыть Bluetooth-порт: ") +
                    QString::fromLocal8Bit(strerror(errno)));
    termios t{};
    if (tcgetattr(native_->handle, &t) == 0) {
        cfmakeraw(&t);
        cfsetispeed(&t, B115200);
        cfsetospeed(&t, B115200);
        t.c_cflag |= CLOCAL | CREAD;
        tcsetattr(native_->handle, TCSANOW, &t);
    }
#endif
    transport_ = Transport::Bluetooth;
    endpoint_ = endpoint;
    name_ = QStringLiteral("EV3 · Bluetooth · ") + endpoint;
    emit connectionChanged(true);
    emit log(QStringLiteral("Подключено: ") + name_);
    return true;
}

QByteArray EV3Connection::frame(quint16 count, const QByteArray &command, bool system, int globals,
                                int locals) {
    if (globals < 0 || globals > 1023 || locals < 0 || locals > 63 || command.size() > 1012)
        return {};
    QByteArray body;
    u16(body, count);
    body.append(char(system ? 0x01 : 0x00));
    if (!system) {
        const quint16 alloc = quint16(globals | (locals << 10));
        u16(body, alloc);
    }
    body += command;
    QByteArray result;
    u16(result, quint16(body.size()));
    result += body;
    return result;
}

bool EV3Connection::writePacket(const QByteArray &packet) {
    if (!isConnected())
        return fail(QStringLiteral("EV3 не подключён."));
    QByteArray bytes = packet;
#ifdef Q_OS_WIN
    if (transport_ == Transport::USB) {
        bytes.prepend('\0');
        if (bytes.size() > native_->outputReport)
            return fail(QStringLiteral("Пакет превышает размер HID-отчёта."));
        bytes.append(QByteArray(native_->outputReport - bytes.size(), '\0'));
    }
    const auto result = windowsIo(native_->handle, true, bytes, DWORD(timeout_));
    if (result.deviceClosed)
        native_->handle = INVALID_HANDLE_VALUE;
    if (result.deviceClosed || deviceRemoved(result.error))
        disconnectDevice();
    if (!result.ok)
        return fail(result.timedOut
                        ? QStringLiteral("Истекло время отправки EV3 (%1 мс); операция отменена.").arg(timeout_)
                        : QStringLiteral("Ошибка отправки EV3: ") + nativeError(result.error));
    if (result.count != DWORD(bytes.size()))
        return fail(QStringLiteral("Неполная отправка EV3: %1 из %2 байт.")
                        .arg(result.count).arg(bytes.size()));
#else
#ifdef Q_OS_MACOS
    if (transport_ == Transport::USB) {
        // HIDAPI wants a zero report ID for the EV3's unnumbered 1024-byte report.
        constexpr qsizetype reportSize = 1024;
        if (bytes.size() > reportSize)
            return fail(QStringLiteral("Пакет превышает размер HID-отчёта."));
        bytes.append(QByteArray(reportSize - bytes.size(), '\0'));
        bytes.prepend('\0');
        const int sent = hid_write(native_->usb, reinterpret_cast<const unsigned char *>(bytes.constData()),
                                   size_t(bytes.size()));
        if (sent == bytes.size())
            return true;
        const auto message = QString::fromWCharArray(hid_error(native_->usb));
        disconnectDevice();
        return fail(QStringLiteral("Ошибка отправки USB EV3: ") + message);
    }
#endif
    if (transport_ == Transport::USB)
        bytes.prepend('\0');
    qint64 offset = 0;
    QElapsedTimer timer;
    timer.start();
    while (offset < bytes.size()) {
        const auto n = ::write(native_->handle, bytes.constData() + offset, size_t(bytes.size() - offset));
        if (n > 0) {
            offset += n;
            continue;
        }
        if (n < 0 && errno != EAGAIN && errno != EINTR) {
            const int error = errno;
            if (transport_ == Transport::USB && (error == ENODEV || error == ENXIO || error == EIO))
                disconnectDevice();
            return fail(QStringLiteral("Ошибка отправки: ") + QString::fromLocal8Bit(strerror(error)));
        }
        if (timer.elapsed() > timeout_)
            return fail(QStringLiteral("Истекло время отправки на EV3."));
        QThread::msleep(1);
    }
#endif
    return true;
}

QByteArray EV3Connection::readPacket(const QDeadlineTimer &deadline) {
    while (!deadline.hasExpired()) {
        if (pending_.size() >= 2) {
            const auto size = int(r16(pending_, 0)) + 2;
            if (size < 5 || size > 65537) {
                pending_.clear();
                fail(QStringLiteral("Повреждён заголовок ответа EV3."));
                return {};
            }
            if (pending_.size() >= size) {
                auto packet = pending_.left(size);
                pending_.remove(0, size);
                return packet;
            }
        }
#ifdef Q_OS_WIN
        const auto readTransport = transport_;
        auto result = windowsIo(native_->handle, false,
                                QByteArray(readTransport == Transport::USB ? native_->inputReport : 2048, 0),
                                DWORD(std::max<qint64>(1, deadline.remainingTime())));
        if (result.deviceClosed)
            native_->handle = INVALID_HANDLE_VALUE;
        if (result.deviceClosed || deviceRemoved(result.error))
            disconnectDevice();
        if (!result.ok) {
            fail(result.timedOut
                     ? QStringLiteral("EV3 не ответил за %1 мс; ожидание чтения отменено.").arg(timeout_)
                     : QStringLiteral("Ошибка чтения EV3: ") + nativeError(result.error));
            return {};
        }
        auto chunk = std::move(result.bytes);
        if (readTransport == Transport::USB && !chunk.isEmpty())
            chunk.remove(0, 1);
        if (readTransport == Transport::USB && chunk.size() >= 2) {
            const auto expected = int(r16(chunk, 0)) + 2;
            if (expected <= chunk.size())
                chunk.truncate(expected);
        }
        pending_ += chunk;
#else
#ifdef Q_OS_MACOS
        if (transport_ == Transport::USB) {
            QByteArray chunk(1024, '\0');
            const int remaining = int(std::max<qint64>(1, deadline.remainingTime()));
            const int amount = hid_read_timeout(native_->usb, reinterpret_cast<unsigned char *>(chunk.data()),
                                                size_t(chunk.size()), remaining);
            if (amount < 0) {
                const auto message = QString::fromWCharArray(hid_read_error(native_->usb));
                disconnectDevice();
                fail(QStringLiteral("Ошибка чтения USB EV3: ") + message);
                return {};
            }
            if (!amount)
                break;
            if (amount >= 2) {
                const int size = int(r16(chunk, 0)) + 2;
                if (size >= 5 && size <= amount) {
                    chunk.truncate(size);
                    return chunk;
                }
            }
            fail(QStringLiteral("Повреждён ответ USB EV3."));
            return {};
        }
#endif
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(native_->handle, &fds);
        const auto waitMs = std::clamp<qint64>(deadline.remainingTime(), 1, 100);
        timeval tv{0, static_cast<int>(waitMs * 1000)};
        int ready = select(native_->handle + 1, &fds, nullptr, nullptr, &tv);
        if (ready < 0 && errno != EINTR) {
            fail(QStringLiteral("Ошибка ожидания EV3: ") + QString::fromLocal8Bit(strerror(errno)));
            return {};
        }
        if (ready > 0) {
            char buf[2048];
            const auto n = ::read(native_->handle, buf, sizeof(buf));
            if (n > 0)
                pending_.append(buf, int(n));
            else if (n < 0 && errno != EAGAIN && errno != EINTR) {
                const int error = errno;
                if (transport_ == Transport::USB && (error == ENODEV || error == ENXIO || error == EIO))
                    disconnectDevice();
                fail(QStringLiteral("Ошибка чтения EV3: ") + QString::fromLocal8Bit(strerror(error)));
                return {};
            } else if (!n && transport_ == Transport::USB) {
                disconnectDevice();
                fail(QStringLiteral("Соединение USB с EV3 разорвано."));
                return {};
            }
        }
#endif
    }
    fail(QStringLiteral("EV3 не ответил за %1 мс. Проверь соединение и выбранный COM-порт.").arg(timeout_));
    return {};
}

QByteArray EV3Connection::transact(const QByteArray &cmd, bool system, int globals, int locals) {
    QMutexLocker guard(&mutex_);
    return transactUnlocked(cmd, system, globals, locals);
}

QByteArray EV3Connection::transactUnlocked(const QByteArray &command, bool system, int globals, int locals) {
    error_.clear();
    const auto current = ++counter_;
    const auto operation = QStringLiteral("%1 0x%2, счётчик %3")
                               .arg(system ? QStringLiteral("SYSTEM") : QStringLiteral("DIRECT"),
                                    command.isEmpty() ? QStringLiteral("--") :
                                        QString::number(quint8(command[0]), 16).toUpper().rightJustified(2, '0'))
                               .arg(current);
    const auto bytes = frame(current, command, system, globals, locals);
    if (bytes.isEmpty()) {
        fail(operation + QStringLiteral(": недопустимый размер команды EV3."));
        return {};
    }
    if (!writePacket(bytes)) {
        fail(operation + QStringLiteral("; отправка: ") + error_);
        return {};
    }
    // A previous connection or a timed-out request can leave several replies
    // queued. Skip them until the matching frame arrives. The entire read has
    // one deadline, including stale frames and fragmented serial reads.
    const QDeadlineTimer deadline(timeout_, Qt::PreciseTimer);
    while (!deadline.hasExpired()) {
        const auto reply = readPacket(deadline);
        if (reply.isEmpty()) {
            fail(operation + QStringLiteral("; чтение ответа: ") + error_);
            return {};
        }
        if (r16(reply, 2) != current)
            continue;
        const auto type = quint8(reply[4]);
        // System error replies still contain opcode/status. Let the caller interpret
        // EOF and FILE_EXISTS as allowed statuses for the relevant operation.
        if (system && (type == 0x03 || type == 0x05))
            return reply.mid(5);
        if (!system && type == 0x02)
            return reply.mid(5);
        if (type == 0x04) {
            fail(operation + QStringLiteral(": EV3 отклонил прямую команду."));
            return {};
        }
        fail(operation + QStringLiteral(": неожиданный тип ответа EV3: %1.").arg(type));
        return {};
    }
    fail(operation + QStringLiteral(": не удалось сопоставить счётчик ответа EV3."));
    return {};
}

bool EV3Connection::checkSystem(const QByteArray &reply, quint8 opcode, bool eof,
                                const QString &context) {
    const auto operation = QStringLiteral("Команда 0x%1%2")
                               .arg(QString::number(opcode, 16).toUpper().rightJustified(2, '0'),
                                    context.isEmpty() ? QString() : QStringLiteral("; ") + context);
    if (reply.size() < 2) {
        return fail(operation + QStringLiteral(": ") +
                    (error_.isEmpty() ? QStringLiteral("Неполный системный ответ EV3.") : error_));
    }
    if (quint8(reply[0]) != opcode)
        return fail(operation + QStringLiteral(": ответ EV3 относится к другой команде."));
    const auto code = quint8(reply[1]);
    if (code != 0 && !(eof && code == 8))
        return fail(operation + QStringLiteral("; статус 0x%1: %2")
                                    .arg(QString::number(code, 16).toUpper().rightJustified(2, '0'),
                                         statusText(code)));
    return true;
}

bool EV3Connection::ensureDirectory(const QString &path, bool *created) {
    if (created)
        *created = false;
    QByteArray command = byte(0x9B);
    command += nul(path);
    const auto r = transact(command);
    if (r.size() >= 2 && quint8(r[0]) == 0x9B && quint8(r[1]) == 0) {
        if (created)
            *created = true;
        return true;
    }
    if (r.size() >= 2 && quint8(r[0]) == 0x9B &&
        (quint8(r[1]) == 5 || quint8(r[1]) == 7)) {
        // LEGO's CREATE_DIR maps every mkdir() failure, including EEXIST, to
        // NO_PERMISSION. Accept it only after LIST_FILES confirms a directory.
        QByteArray probe = byte(0x99);
        u16(probe, 900);
        probe += nul(path);
        const auto existing = transact(probe);
        if (existing.size() >= 7 && quint8(existing[0]) == 0x99 &&
            (quint8(existing[1]) == 0 || quint8(existing[1]) == 8)) {
            // A long listing may leave a handle open. Only close that live handle;
            // EOF listings have already been closed by the firmware.
            if (quint8(existing[1]) == 0 && r32(existing, 2) > quint32(existing.size() - 7) &&
                quint8(existing[6]) != 0xFF)
                closeUploadHandle(quint8(existing[6]));
            error_.clear();
            return true;
        }
    }
    return checkSystem(r, 0x9B, false, QStringLiteral("CREATE_DIR, каталог «%1»").arg(path));
}

void EV3Connection::closeUploadHandle(quint8 handle) {
    if (handle == 0xFF || !isConnected())
        return;
    const auto originalError = error_;
    QByteArray close = byte(0x98);
    close.append(static_cast<char>(handle));
    const auto reply = transact(close);
    if (reply.size() < 2 || quint8(reply[0]) != 0x98 ||
        (quint8(reply[1]) != 0 && quint8(reply[1]) != 1))
        emit log(studio::Localization::text("Не подтверждено закрытие дескриптора %1 после передачи файла.")
                     .arg(handle));
    error_ = originalError;
}

bool EV3Connection::uploadFile(const QString &local, const QString &remote) {
    QFile file(local);
    if (!file.open(QIODevice::ReadOnly))
        return fail(QStringLiteral("Не удалось открыть файл: ") + file.errorString());
    if (file.size() > std::numeric_limits<quint32>::max())
        return fail(QStringLiteral("Файл больше допустимого размера EV3."));
    const auto bytes = file.readAll();
    if (bytes.size() != file.size() || file.error() != QFileDevice::NoError)
        return fail(QStringLiteral("Не удалось полностью прочитать файл «%1»: %2")
                        .arg(local, file.errorString()));
    return uploadBytes(bytes, remote);
}

bool EV3Connection::uploadBytes(const QByteArray &bytes, const QString &remote) {
    if (remote.isEmpty() || remote.contains(QChar::Null) || remote.toUtf8().size() > 400)
        return fail(QStringLiteral("Недопустимый путь файла EV3."));
    QByteArray begin = byte(0x92);
    u32(begin, quint32(bytes.size()));
    begin += nul(remote);
    const auto total = qint64(bytes.size());
    const auto context = [&](const QString &phase, qint64 sent) {
        return QStringLiteral("%1, файл «%2», размер %3 байт, подтверждено %4 байт")
            .arg(phase, remote).arg(total).arg(sent);
    };
    emit transferDetail(QStringLiteral("Передача на EV3: %1 (%2 байт)").arg(remote).arg(total));
    emit uploadProgress(0, total);
    auto reply = transact(begin);
    if (!checkSystem(reply, 0x92, bytes.isEmpty(), context(QStringLiteral("BEGIN_DOWNLOAD"), 0))) {
        if (reply.size() >= 2 && quint8(reply[0]) == 0x92 && quint8(reply[1]) == 9) {
            const auto requiredKb = (total + 1023) / 1024 + 300;
            fail(error_ + QStringLiteral(". Штатная прошивка LEGO проверяет свободную внутреннюю "
                                        "память до открытия файла: для этого файла требуется не менее "
                                        "%1 КиБ, включая резерв 300 КиБ.").arg(requiredKb));
        }
        return false;
    }
    // A zero-byte BEGIN_DOWNLOAD is completed and its handle closed immediately.
    if (bytes.isEmpty() && reply.size() >= 2 && quint8(reply[1]) == 8) {
        emit transferDetail(QStringLiteral("Загружено: %1 (0 байт)").arg(remote));
        return true;
    }
    if (reply.size() < 3 || quint8(reply[2]) == 0xFF)
        return fail(context(QStringLiteral("BEGIN_DOWNLOAD"), 0) +
                    QStringLiteral(": EV3 не вернул допустимый дескриптор файла."));
    const auto handle = quint8(reply[2]);
    qint64 sent = 0;
    do {
        const auto chunk = bytes.mid(int(sent), 900);
        QByteArray next = byte(0x93);
        next.append(static_cast<char>(handle));
        next += chunk;
        reply = transact(next);
        if (!checkSystem(reply, 0x93, true, context(QStringLiteral("CONTINUE_DOWNLOAD"), sent))) {
            closeUploadHandle(handle);
            return false;
        }
        if (quint8(reply[1]) == 8 && sent + chunk.size() != total) {
            // EOF closes the handle, so sending more bytes would target a stale one.
            return fail(context(QStringLiteral("CONTINUE_DOWNLOAD"), sent) +
                        QStringLiteral(": EV3 сообщил конец файла до передачи всех данных."));
        }
        sent += chunk.size();
        emit uploadProgress(sent, total);
    } while (sent < total);
    // Firmware normally returns EOF on the final block. Tolerate SUCCESS from
    // compatible implementations, but release the handle explicitly in that case.
    if (reply.size() >= 2 && quint8(reply[1]) == 0)
        closeUploadHandle(handle);
    emit transferDetail(QStringLiteral("Загружено: %1 (%2 байт)").arg(remote).arg(total));
    return true;
}

QString EV3Connection::safeProgramName(const QString &input) {
    auto result = input;
    result.replace(QRegularExpression(QStringLiteral("[^A-Za-z0-9_-]")), QStringLiteral("_"));
    result = result.left(40);
    return result.isEmpty() ? QStringLiteral("Project") : result;
}

QByteArray EV3Connection::makeLauncher(const QString &command, const QString &ownedProcessPoll) {
    // LEGO RBF v104: one VM thread, 8 local bytes, SYSTEM(command, lv0), OBJECT_END.
    // Header and VM operand encodings follow the LEGO Firmware Developer Kit.
    QByteArray code;
    const auto system = [&](const QString &shell) {
        code.append(char(0x60)); // SYSTEM(command, LV0)
        code.append(byte(0x84));
        code += shell.toUtf8();
        code.append('\0');
        code.append(char(0x40));
    };
    system(command);
    if (!ownedProcessPoll.isEmpty()) {
        // A long shell `wait` blocks the firmware VM and its communication loop.
        // Poll the owned process only after a yielding VM timer instead.
        code += QByteArray::fromHex("72400083"); // JR_NEQ32(LV0,0,LC4 end)
        const auto failedLaunchOffset = int(code.size());
        u32(code, 0);
        const auto loop = int(code.size());
        code += QByteArray::fromHex("85826400448644"); // TIMER_WAIT(100,LV4); TIMER_READY(LV4)
        system(ownedProcessPoll);
        code += QByteArray::fromHex("6E400083"); // JR_EQ32(LV0,0,LC4 loop)
        const auto nextInstruction = int(code.size()) + 4;
        u32(code, quint32(qint32(loop - nextInstruction)));
        const auto end = int(code.size());
        const auto offset = quint32(end - (failedLaunchOffset + 4));
        for (int i = 0; i < 4; ++i)
            code[failedLaunchOffset + i] = static_cast<char>(offset >> (8 * i));
    }
    code.append(char(0x0A));
    QByteArray rbf("LEGO", 4);
    u32(rbf, quint32(28 + code.size()));
    u16(rbf, 104);
    u16(rbf, 1);
    u32(rbf, 0);
    u32(rbf, 28);
    u16(rbf, 0);
    u16(rbf, 0);
    u32(rbf, 8);
    rbf += code;
    return rbf;
}

QByteArray EV3Connection::nativeLauncherForProject(const QString &projectName) {
    return nativeLauncher(QStringLiteral("/home/root/lms2012/prjs/IOFE_") + readableProjectStem(projectName).left(18));
}

QByteArray EV3Connection::nativeLauncher(const QString &directory) {
    const QString command = QStringLiteral("cd %1 || exit 1; chmod +x ./program.elf || exit 1; "
                                           "nohup ./program.elf </dev/null >./output.log 2>&1 & "
                                           "echo $! >./program.pid")
                                .arg(shellQuote(directory));
    const QString poll = QStringLiteral("cd %1 || exit 1; p=$(cat ./program.pid 2>/dev/null); "
                                        "e=$(pwd -P)/program.elf; test -n \"$p\" && "
                                        "test \"$(readlink \"/proc/$p/exe\")\" = \"$e\"")
                             .arg(shellQuote(directory));
    return makeLauncher(command, poll);
}

bool EV3Connection::prepareProgramFolder(const QString &projectName, ProjectLocation &location) {
    const auto identity = QCryptographicHash::hash(projectName.toUtf8(), QCryptographicHash::Sha256).toHex();
    const auto owner = QByteArray("IOFE-EV3-PROJECT\n1\n") + identity + '\n';
    const auto readable = readableProjectStem(projectName);
    for (int attempt = 0; attempt < 32; ++attempt) {
        // One-level project folders are required by the stock Files browser.
        // Keep the basename <=23 ASCII bytes: both the menu's 31-byte name limit
        // and old firmware's short BEGIN_DOWNLOAD folder buffer are respected.
        const auto suffix = QCryptographicHash::hash(
            projectName.toUtf8() + '/' + QByteArray::number(attempt), QCryptographicHash::Sha256).toHex().left(6);
        const auto menuName = QStringLiteral("IOFE_") +
            (attempt == 0 ? readable.left(18) : readable.left(11) + '_' + QString::fromLatin1(suffix));
        const auto candidate = QStringLiteral("../prjs/") + menuName;
        const auto destination = [&](bool created) {
            location = {menuName, candidate, QStringLiteral("/home/root/lms2012/prjs/") + menuName,
                        candidate + '/' + menuName + QStringLiteral(".rbf"), created};
            return true;
        };
        const auto readOwner = [&] {
            // Read only the small ownership marker. A pre-existing user folder is
            // never adopted or overwritten if the marker is missing or differs.
            QByteArray query = byte(0x94);
            u16(query, 256);
            query += nul(candidate + "/owner.id");
            const auto existing = transact(query);
            if (existing.size() < 7 || quint8(existing[0]) != 0x94 ||
                (quint8(existing[1]) != 0 && quint8(existing[1]) != 8))
                return false;
            const auto markerSize = r32(existing, 2);
            if (quint8(existing[1]) == 0 && markerSize > quint32(existing.size() - 7))
                closeUploadHandle(quint8(existing[6]));
            return markerSize == quint32(owner.size()) && existing.mid(7, int(markerSize)) == owner;
        };
        // On repeat VM uploads the marker is enough to verify the directory.
        // If it changed on the brick, fall back to normal collision handling.
        if (vmOnlyFolders_.contains(candidate)) {
            if (readOwner())
                return destination(false);
            if (!error_.isEmpty())
                return false;
            vmOnlyFolders_.remove(candidate);
        }
        bool created = false;
        if (!ensureDirectory(candidate, &created))
            return false;
        if (created) {
            if (!uploadBytes(owner, candidate + "/owner.id"))
                return false;
            return destination(true);
        }

        if (readOwner())
            return destination(false);
        if (!error_.isEmpty())
            return false;
        emit log(QStringLiteral("Каталог «%1» занят другим проектом; подбираем отдельное имя IOFE.")
                     .arg(menuName));
    }
    return fail(QStringLiteral("Не удалось выделить отдельный каталог IOFE для этого проекта. "
                               "Выбери другое имя проекта."));
}

void EV3Connection::rememberUploadedProgram(const ProjectLocation &location, bool native) {
    activeDir_ = native ? location.absoluteDirectory : QString();
    uploadedRbf_ = location.programPath;
    uploadedMenuName_ = location.menuName;
}

bool EV3Connection::uploadVmProgram(const QByteArray &program, const QString &projectName) {
    if (!isVmImage(program))
        return fail(QStringLiteral("Некорректная программа EV3: повреждён заголовок RBF."));
    ProjectLocation location;
    if (!prepareProgramFolder(projectName, location))
        return false;
    // An existing project may have an ELF and a live process left by a prior
    // session. Once this connection has installed VM bytecode, no native
    // process is started by that project's menu entry.
    if (!location.created && !vmOnlyFolders_.contains(location.folder) &&
        !stopOwnedNative(location.absoluteDirectory))
        return false;
    if (!uploadBytes(program, location.programPath)) {
        // BEGIN_DOWNLOAD may already have truncated the previous image.
        if (uploadedRbf_ == location.programPath) {
            uploadedRbf_.clear();
            uploadedMenuName_.clear();
        }
        return false;
    }
    vmOnlyFolders_.insert(location.folder);
    rememberUploadedProgram(location, false);
    return true;
}

bool EV3Connection::uploadProgram(const QString &local, const QString &projectName,
                                 const QMap<QString, QString> &extraFiles) {
    QFile binary(local);
    if (!binary.open(QIODevice::ReadOnly))
        return fail(QStringLiteral("Не удалось открыть программу EV3: ") + binary.errorString());
    const auto elfHeader = binary.read(20);
    if (elfHeader.size() < 20 ||
        !elfHeader.startsWith(QByteArray("\x7f"
                                         "ELF",
                                         4)) ||
        quint8(elfHeader[4]) != 1 || quint8(elfHeader[5]) != 1 || r16(elfHeader, 18) != 40)
        return fail(QStringLiteral(
            "Для EV3 нужен 32-битный ARM/Linux ELF-файл. Выбранный файл собран для другой платформы."));
    binary.close();
    ProjectLocation location;
    if (!prepareProgramFolder(projectName, location))
        return false;
    const auto &folder = location.folder;
    const auto &menuName = location.menuName;
    const auto &absolute = location.absoluteDirectory;
    const bool wasVmOnly = vmOnlyFolders_.remove(folder);
    if (!location.created && !wasVmOnly) {
        emit log(QStringLiteral("Останавливаем предыдущую программу этого проекта перед заменой файлов."));
        if (!stopOwnedNative(absolute))
            return false;
    }
    const QString native = folder + QStringLiteral("/program.elf");
    for (auto it = extraFiles.begin(); it != extraFiles.end(); ++it) {
        const auto relative = QDir::fromNativeSeparators(it.key()), clean = QDir::cleanPath(relative);
        if (relative.isEmpty() || QFileInfo(relative).isAbsolute() || relative.contains(':') ||
            relative.contains(QChar::Null) || clean != relative || clean == ".." || clean.startsWith("../") ||
            QStringList{"program.elf", "program.rbf", "program.pid", "output.log", "owner.id",
                        menuName + ".rbf"}.contains(clean))
            return fail(QStringLiteral("Недопустимый путь ресурса: ") + relative);
        QString parent = folder;
        const auto pieces = relative.split('/');
        for (int n = 0; n < pieces.size() - 1; ++n) {
            parent += "/" + pieces[n];
            if (!ensureDirectory(parent))
                return false;
        }
        if (!uploadFile(it.value(), folder + "/" + relative))
            return false;
    }
    if (!uploadFile(local, native))
        return false;
    if (!uploadBytes(nativeLauncher(absolute), location.programPath))
        return false;
    rememberUploadedProgram(location, true);
    return true;
}

bool EV3Connection::uploadAndRun(const QString &local, const QString &projectName,
                                const QMap<QString, QString> &extraFiles) {
    return uploadProgram(local, projectName, extraFiles) && startProgram(uploadedRbf_);
}

bool EV3Connection::startProgram(const QString &path) {
    if (path.contains(QChar::Null) || path.toUtf8().size() > 400)
        return fail(QStringLiteral("Недопустимый путь программы."));
    // FILE(LOAD_IMAGE,slot 1,path,gv0,gv4), PROGRAM_START(slot1,gv0,gv4,debug0).
    QByteArray code = QByteArray::fromHex("c00882010084");
    code += nul(path);
    code += QByteArray::fromHex("60640301606400");
    const auto reply = transact(code, false, 8);
    if (!error_.isEmpty())
        return false;
    Q_UNUSED(reply);
    emit transferDetail(QStringLiteral("Команда запуска отправлена: ") + path);
    return true;
}

bool EV3Connection::sendShell(const QString &command) {
    if (command.toUtf8().size() > 900)
        return fail(QStringLiteral("Системная команда слишком длинная."));
    QByteArray code(1, char(0x60));
    code.append(byte(0x84));
    code += nul(command);
    code.append(char(0x60));
    const auto reply = transact(code, false, 4);
    if (!error_.isEmpty() || reply.size() < 4)
        return false;
    if (r32(reply, 0) != 0)
        return fail(QStringLiteral("Системная команда EV3 завершилась с кодом %1.").arg(r32(reply, 0)));
    return true;
}

bool EV3Connection::stopOwnedNative(const QString &managedDirectory) {
    if (!managedDirectory.isEmpty()) {
        const auto pid = shellQuote(managedDirectory + QStringLiteral("/program.pid"));
        const auto directory = shellQuote(managedDirectory);
        // A stale PID file must never terminate another executable. Canonicalize
        // the managed path because stock firmware may expose projects by symlink.
        // TERM is asynchronous; wait at most 500 ms before replacing its ELF.
        return sendShell(
            QStringLiteral("if test -f %1; then p=$(cat %1); e=$(cd %2 && pwd -P)/program.elf; "
                           "if test -n \"$e\" && test \"$(readlink \"/proc/$p/exe\")\" = \"$e\"; then "
                           "kill -TERM \"$p\" 2>/dev/null || true; i=0; "
                           "while test \"$(readlink \"/proc/$p/exe\")\" = \"$e\" && test \"$i\" -lt 25; "
                           "do usleep 20000; i=$((i+1)); done; "
                           "test \"$(readlink \"/proc/$p/exe\")\" != \"$e\"; fi; fi")
                .arg(pid, directory));
    }
    return true;
}

bool EV3Connection::stopProgram() {
    if (!isConnected())
        return fail(QStringLiteral("EV3 не подключён."));
    const bool stopped = stopOwnedNative(activeDir_);
    const auto shellError = error_;
    // Stop the user VM program and brake all output ports even if shell termination failed.
    QByteArray code = QByteArray::fromHex("0201a3000f01");
    transact(code, false, 0);
    if (!error_.isEmpty())
        return false;
    if (!stopped) {
        error_ = shellError;
        emit log(QStringLiteral("Моторы заторможены, но завершение native-процесса не подтверждено."));
        return false;
    }
    emit log(QStringLiteral("Остановлены программа и моторы EV3."));
    return true;
}

double EV3Connection::readBattery() {
    const auto reply = transact(QByteArray::fromHex("810160"), false, 4); // UI_READ(GET_VBATT,gv0)
    if (reply.size() != 4)
        return -1;
    const auto bits = r32(reply, 0);
    float volts;
    std::memcpy(&volts, &bits, sizeof(volts));
    if (!(volts > 0 && volts < 20)) {
        fail(QStringLiteral("Некорректное напряжение батареи EV3."));
        return -1;
    }
    return volts;
}

QStringList EV3Connection::listFiles(const QString &dir) {
    if (dir.contains(QChar::Null) || dir.toUtf8().size() > 400) {
        fail(QStringLiteral("Недопустимый каталог EV3."));
        return {};
    }
    QByteArray command = byte(0x99);
    u16(command, 900);
    command += nul(dir);
    const auto reply = transact(command);
    if (!checkSystem(reply, 0x99, true) || reply.size() < 7)
        return {};
    const auto total = r32(reply, 2);
    const auto text = QString::fromUtf8(reply.mid(7));
    if (total > quint32(reply.size() - 7))
        emit log(studio::Localization::text("Список файлов обрезан: штатная прошивка EV3 ограничивает выдачу каталога."));
    return text.split('\n', Qt::SkipEmptyParts);
}

QByteArray EV3Connection::downloadFile(const QString &path, qint64 maximum) {
    if (path.contains(QChar::Null) || path.toUtf8().size() > 400 || maximum < 0) {
        fail(QStringLiteral("Недопустимые параметры чтения файла EV3."));
        return {};
    }
    QByteArray command = byte(0x94);
    u16(command, 900);
    command += nul(path);
    auto reply = transact(command);
    if (!checkSystem(reply, 0x94, true) || reply.size() < 7)
        return {};
    const auto size = r32(reply, 2);
    const auto handle = reply[6];
    if (size > quint64(maximum)) {
        QByteArray close = byte(0x98);
        close += handle;
        transact(close);
        fail(QStringLiteral("Файл EV3 превышает установленный предел чтения."));
        return {};
    }
    QByteArray data = reply.mid(7);
    while (data.size() < qint64(size)) {
        QByteArray next = byte(0x95);
        next += handle;
        u16(next, 900);
        reply = transact(next);
        if (!checkSystem(reply, 0x95, true) || reply.size() < 3)
            return {};
        if (reply.size() == 3) {
            fail(QStringLiteral("EV3 вернул пустой блок файла до конца данных."));
            return {};
        }
        data += reply.mid(3);
    }
    data.truncate(int(size));
    return data;
}
} // namespace studio
