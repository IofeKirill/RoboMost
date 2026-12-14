#pragma once

#include <QObject>
#include <QColor>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QPainterPath>
#include <QPointF>
#include <QPolygonF>
#include <QQueue>
#include <QSet>
#include <QStringList>
#include <QVariant>
#include <QVector>
#include <array>

namespace studio {

// Shared planar robot world. Distances are millimetres, angles degrees clockwise.
// All mutations happen on the Qt GUI thread; command() never blocks the clock.
class World final : public QObject {
    Q_OBJECT
  public:
    explicit World(QObject *parent = nullptr);
    QJsonObject scene() const;
    bool loadScene(const QJsonObject &, QString *error = nullptr);
    bool editScene(const QJsonObject &, QString *error = nullptr, int movedRobot = -1);
    QJsonObject snapshot(int robotId = 0) const;
    QJsonObject state() const;

    double simulationTime() const {
        return m_time;
    }

    QVariant command(int robotId, const QString &op, const QStringList &args, QString *error = nullptr);
    QJsonObject spikeMetadata(int robotId) const;
    QJsonValue spikeCommand(int robotId, const QString &op, const QJsonArray &args, QString *error = nullptr);
    QJsonObject zmMetadata(int robotId) const;
    QJsonValue zmCommand(int robotId, const QString &op, const QJsonArray &args, QString *error = nullptr);
    QJsonValue vexCommand(int robotId, const QString &op, const QJsonArray &args, QString *error = nullptr);
    QImage zmDisplayImage(int robotId) const;
    void updateZmDisplay(int robotId, const QJsonObject &command);
    void step(double seconds);
    void reset();
    void restartRelayAttempt();
    bool finishRelayAttemptEarly();
    bool relayRestartRequired() const;
    bool relayAttemptFinished() const;
    void stopAll();
    int addRobot(const QJsonObject &configuration = {});
    QJsonObject arduinoSensors(int id) const;
    void applyArduinoFrame(int id, const QJsonArray &motors, const QJsonArray &servos);
    bool removeRobot(int id);
    bool replaceRobot(int id, const QJsonObject &, QString *error = nullptr);
    bool setRobotStart(int id, const QPointF &position, double heading);
    void setInitialCells(int id, const QJsonObject &cells, bool updateLive);
    QJsonObject robotConfig(int id) const;
    void setButton(int robotId, int bit, bool pressed);
    void setRealistic(bool);
    void setFieldLocked(bool locked);
    void setWear(double percent);
    void setRobotWear(int robotId, double percent);
    void setFieldDirt(double percent);
    const QImage &fieldDirtImage() const { return m_fieldDirtImage; }
    static QJsonObject defaultScene(const QString &preset = QStringLiteral("line"));
    static QPainterPath itemPath(const QJsonObject &item);

  signals:
    void sceneChanged();
    void advanced();
    void soundRequested(int robotId, const QString &path, int frequency, int milliseconds, int volume);
    void soundStopped(int robotId);

  private:
    struct Motor {
        double power = 0, actual = 0, encoder = 0, target = 0, speed = 0;
        bool regulated = false, hasTarget = false, brake = true, defaultBrake = true, reversed = false;
        double stopAt = -1, absoluteOffset = 0;
        double acceleration = 0, deceleration = 0;
        QString completionStop = QStringLiteral("brake");
        quint64 operationSerial = 0;
    };

    struct Message {
        QString type, value;
    };

    struct Robot {
        QJsonObject config;
        QPointF position;
        double heading = 0, gyroOffset = 0, angularVelocity = 0;
        double vexInitialHeading = 0;
        QPointF vexAcceleration;
        QMap<int,QJsonObject> vexOutputs;
        QMap<int,QPointF> vexRangeSamples;
        QMap<int,double> vexRangeRates;
        QMap<int,QJsonArray> vexCameraFrames;
        std::array<Motor, 12> motors;
        std::array<double, 12> gyroOffsets{};
        std::array<int, 12> colorModes{{-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1}};
        int buttons = 0, led = 0, peer = -1;
        bool blocked = false;
        bool nxtPowerOn = true;
        QMap<int,QMap<int,int>> nxtI2CRegisters;
        QMap<int,QByteArray> nxtI2CConfig;
        QJsonArray screen;
        QString screenFrame;
        QImage zmDisplay;
        QColor zmDisplayBackground = Qt::black;
        QMap<int, QRect> zmDisplayRows;
        std::array<int, 6> pressCounts{}, releaseCounts{};
        QMap<int, QString> sensorModes;
        std::array<int, 12> touchBumps{};
        std::array<bool, 12> touchRaw{}, touchStable{}, touchArmed{};
        std::array<double, 12> touchChanged{};
        int soundVolume = 50, powerTimer = 0, soundSerial = 0;
        QString soundPath;

        struct Sync {
            bool active = false;
            int first = 0, second = 1;
            double fa = 1, fb = 1, startA = 0, startB = 0, base = 0;
            bool finite = false;
        };

        Sync sync;
        QJsonObject watch;
        QJsonObject zmCells, zmDevices;
        QJsonValue zmBluetoothSent, zmBluetoothReceived = 0;
        QPointF zmAcceleration, spikeAcceleration;
        double spikeYawZero = 0;
        int spikeDisplayOrientation = 0, spikeStatusColor = 0xffffff, spikeStatusBrightness = 100,
            spikeStatusWhich = 0;
        QJsonArray spikeDisplay;
        QJsonObject spikeSensorOutputs;
        QString spikeDisplayText;
        int spikeYawFace = 0;
        std::array<double, 2> spikeButtonPressedAt{{-1, -1}};
        QMap<QString, QQueue<Message>> mailboxes;
        double mechanismAngle = 0;
        double gripGoal = -1, liftGoal = -1, liftAngle = 0;
        double steeringAngle = 0, carSpeed = 0, carYaw = 0;
        std::array<double, 2> carWheelSpeeds{}, carSlip{};
        std::array<double, 2> wheelDirt{};
        QPointF linearVelocity;
        bool mechanismBlocked = false, steeringBlocked = false;
        double toneUntil = 0;
        int toneFrequency = 0, toneVolume = 0;
    };

    struct Prop {
        int itemIndex = -1, heldBy = -1;
        QPointF position, velocity, localHeld;
        QPointF motionOrigin, motionAxis;
        double motionMin = 0, motionMax = 0, motionSpeed = 0;
        int motionDirection = 1;
        double radius = 33, mass = 1, drag = 8, bounce = 0;
        QColor color = QColor("#d9dce2");
        QString type;
        bool smoothCylinder = false;
        bool inactive = false;
    };

    struct RayHit {
        double distance = 0;
        QColor color;
        double incidence = 0;
        bool hit = false;
    };

    QJsonObject m_scene;
    QVector<Robot> m_robots;
    QVector<Prop> m_props;
    QVector<QPainterPath> m_obstacles;
    QVector<QColor> m_obstacleColors;
    QImage m_floor, m_opticalCoatings, m_fieldDirtImage;
    double m_floorScale = 1, m_time = 0;
    double m_relayElapsedOffset = 0;
    QJsonObject m_task;
    QJsonObject m_judge;
    QJsonObject m_customTaskMemory;
    QJsonObject m_courseTaskMemory;
    QMap<QString, bool> m_visitedZones;
    QMap<int, QPointF> m_previousPose;
    QMap<int, int> m_routeProgress;
    QMap<int, double> m_offLineSince;
    QSet<int> m_mazeOut, m_mazeBack;
    QSet<int> m_slalomPassed, m_slalomPenalized, m_movedCans;
    QPainterPath m_referenceLine;
    int m_finishedAt = -1;

    Robot *findRobot(int);
    const Robot *findRobot(int) const;
    bool loadScene(const QJsonObject &, QString *error, bool editing, int movedRobot);
    void rebuild(bool atStart = false, const QMap<int, QJsonObject> &livePoses = {});
    void paintFloor();
    double fieldDirtAt(const QPointF &position) const;
    void accumulateWheelDirt(Robot &, const QPointF &previousPosition, double previousHeading);
    void integrate(double dt);
    QJsonObject robotState(const Robot &) const;
    QPointF sensorPosition(const Robot &, const QJsonObject &) const;
    QJsonObject sensor(const Robot &, int port, const QString &wanted, QString *error) const;
    QColor floorAt(const QPointF &, double radius = 4) const;
    QColor zmOpticalSample(const QPointF &position, bool &fullyReflective) const;
    QColor objectColor(const Robot &, const QJsonObject &) const;
    double range(const Robot &, const QJsonObject &, double maxDistance) const;
    double vexRangeLimit(const Robot &, const QJsonObject &) const;
    RayHit castRay(const Robot &, const QJsonObject &, double heading, double maxDistance,
                   int ignoredRobot = -1) const;
    QJsonObject opticalState(const Robot &, const QJsonObject &) const;
    double sensorError(const Robot &, const QJsonObject &) const;
    double reflected(const Robot &, const QJsonObject &, bool ambient) const;
    int colorMode(const Robot &, const QJsonObject &) const;
    QJsonArray colorRaw(const Robot &, const QJsonObject &, bool rgb) const;
    bool touchPressed(const Robot &, const QJsonObject &) const;
    int colorId(const QColor &) const;
    QPainterPath robotBody(const Robot &, const QPointF &, double heading) const;
    QVector<QPolygonF> robotPolygons(const Robot &, const QPointF &, double heading) const;
    QVector<QPolygonF> mechanismPolygons(const Robot &) const;
    bool gripContacts(const Robot &, const Prop &, double margin = 0) const;
    bool pushPropFromPolygons(Prop &, const QVector<QPolygonF> &, const QPointF &velocity,
                              double angularVelocity, const QPointF &pivot, double dt, bool strike);
    void stepArduinoMechanisms(Robot &, double dt);
    double actuateMechanism(Robot &, double shaftDelta, double dt);
    double steerCar(Robot &, double shaftDelta);
    void moveCar(Robot &, double distance, double turn);
    void moveZmDifferential(Robot &, double distance, double turn);
    bool bodyBlocked(const Robot &, const QPointF &, double heading) const;
    bool propBlocked(const Prop &, const QPointF &) const;
    bool propSweepBlocked(const Prop &, const QPointF &, const QPointF &) const;
    bool motorConnected(const Robot &, int port) const;
    void updateTask();
    void sampleInputs(Robot &);
    QJsonValue spikeRead(const Robot &, int port, const QString &kind, const QString &mode,
                         QString *error) const;
    QJsonValue zmRead(const Robot &, int port, const QString &kind, const QJsonValue &mode,
                      QString *error) const;
    QJsonValue zmDevice(Robot &, const QString &op, const QJsonArray &args, QString *error);
    QJsonArray zmLineValues(const Robot &, int port, QString *error) const;
};

} // namespace studio
