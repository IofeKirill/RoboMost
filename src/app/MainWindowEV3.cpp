#include "Localization.h"
#include "MainWindow.h"
#include "EV3VmCompiler.h"
#include "PortDeclarations.h"
#include "device/EV3Connection.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QMessageBox>
#include <QSaveFile>
#include <QSettings>
#include <QThread>

namespace studio {
namespace {

struct Ev3ConnectionAttempt {
    QStringList usbDevices;
    std::unique_ptr<EV3Connection> connection;
    QString error;
    qint64 searchTime = 0;
    qint64 connectionTime = 0;
};

class Ev3ConnectionWorker final : public QThread {
public:
    explicit Ev3ConnectionWorker(std::function<void()> probe) : m_probe(std::move(probe)) {}

private:
    void run() override { m_probe(); }
    std::function<void()> m_probe;
};

}

void MainWindow::continueWithEv3(std::function<void()> operation) {
    if (m_device->isConnected()) {
        if (operation) operation();
        return;
    }
    if (m_ev3Connecting) return;

    const QSettings settings;
    const bool usb = settings.value("ev3/transport").toString() != "bluetooth";
    const auto rememberedPort = settings.value("ev3/bluetoothPort").toString();
    const auto result = std::make_shared<Ev3ConnectionAttempt>();
    const auto uiThread = thread();
    const auto request = ++m_ev3ConnectionRequest;
    m_ev3Connecting = true;
    m_stateLabel->setText(studio::Localization::text("Подключение EV3…"));
    syncWorkspaceLanguage();

    auto *worker = new Ev3ConnectionWorker([usb, rememberedPort, result, uiThread] {
        QElapsedTimer timer;
        timer.start();
        if (usb) result->usbDevices = EV3Connection::discoverUSB();
        result->searchTime = timer.restart();
        const auto endpoint = usb ? (result->usbDevices.size() == 1 ? result->usbDevices.first() : QString{})
                                  : rememberedPort;
        if (endpoint.isEmpty()) return;

        auto connection = std::make_unique<EV3Connection>();
        connection->setTimeout(usb ? 900 : 2500);
        if (!(usb ? connection->connectUSB(endpoint) : connection->connectBluetooth(endpoint)) ||
            connection->readBattery() < 0) {
            result->error = connection->lastError();
            return;
        }
        result->connectionTime = timer.elapsed();
        connection->moveToThread(uiThread);
        result->connection = std::move(connection);
    });
    connect(worker, &QThread::finished, worker, &QObject::deleteLater);
    connect(worker, &QThread::finished, this, [this, usb, result, request, operation = std::move(operation)] {
        m_ev3Connecting = false;
        if (request != m_ev3ConnectionRequest) {
            syncWorkspaceLanguage();
            return;
        }
        if (result->connection && !m_device->isConnected()) {
            m_device->takeConnection(*result->connection);
            log(usb ? studio::Localization::text("EV3 USB: поиск %1 мс, подключение %2 мс.")
                          .arg(result->searchTime).arg(result->connectionTime)
                    : studio::Localization::text("EV3 Bluetooth: подключение %1 мс.").arg(result->connectionTime));
        }
        syncWorkspaceLanguage();
        if (!m_device->isConnected()) {
            if (!result->error.isEmpty()) log(result->error);
            showEv3ConnectionDialog(usb ? &result->usbDevices : nullptr);
            if (!m_device->isConnected()) {
                m_stateLabel->setText(studio::Localization::text("EV3 не подключён"));
                return;
            }
        }
        if (operation) operation();
    });
    worker->start();
}

bool MainWindow::buildEv3Vm(const QString &source, const QString &projectName, int robotId,
                            bool uploadAfterBuild) {
    if (QSettings().value("compiler/advancedCustom").toBool()) return false;
    const auto sourceDirectory = QFileInfo(source).dir();
    if (sourceDirectory.exists("ev3.h") || sourceDirectory.exists("blocks_runtime.h")) return false;
    QFile input(source);
    if (input.size() > 1024 * 1024 || !input.open(QIODevice::ReadOnly)) return false;
    const auto text = QString::fromUtf8(input.readAll());
    input.close();
    const auto config = PortDeclarations::programConfiguration(text, robotConfigurationForBuild(robotId));
    QElapsedTimer timer;
    timer.start();
    auto result = EV3VmCompiler::compile(text, config);
    if (result.program.isEmpty()) {
        if (!result.nativeReason.isEmpty())
            log(studio::Localization::text("Сборка EV3 через ARM/C++: %1").arg(result.nativeReason));
        return false;
    }
    log(studio::Localization::text("Байткод EV3 собран за %1 мс (%2 байт).")
            .arg(timer.elapsed()).arg(result.program.size()));
    m_stateLabel->setText(studio::Localization::text("Программа для EV3 собрана"));
    if (!uploadAfterBuild) {
        const auto directory = QDir(m_projectDir).filePath(".build/brick");
        QDir().mkpath(directory);
        QSaveFile output(QDir(directory).filePath("program.rbf"));
        if (!output.open(QIODevice::WriteOnly) || output.write(result.program) != result.program.size() ||
            !output.commit()) {
            m_stateLabel->setText(studio::Localization::text("Ошибка сохранения программы EV3"));
            QMessageBox::warning(this, "EV3", output.errorString());
        } else {
            log(studio::Localization::text("Сборка завершена: %1").arg(output.fileName()));
        }
        return true;
    }

    continueWithEv3([this, projectName, program = std::move(result.program)] {
        QElapsedTimer uploadTimer;
        uploadTimer.start();
        if (!m_device->uploadVmProgram(program, projectName)) {
            m_stateLabel->setText(studio::Localization::text("Ошибка загрузки на EV3"));
            QMessageBox::warning(this, "EV3", m_device->lastError());
            return;
        }
        log(studio::Localization::text("Загрузка байткода EV3 завершена за %1 мс.").arg(uploadTimer.elapsed()));
        m_stateLabel->setText(studio::Localization::text("Программа загружена на EV3"));
        showUploadToast();
        refreshHardwareControls();
    });
    return true;
}

}
