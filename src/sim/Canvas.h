#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QJsonObject>
#include <QPointF>
#include <QVector>
#include <QWidget>

namespace studio {
class World;

// Geometry and mouse coordinates are expressed in millimetres. The canvas owns
// no physics state: edits change the initial scene and rendering uses state().
class Canvas final : public QWidget {
    Q_OBJECT
  public:
    explicit Canvas(World *world, QWidget *parent = nullptr);
    QSize sizeHint() const override;

    int selectedRobot() const {
        return m_robot;
    }

    int selectedItemIndex() const {
        return m_item;
    }

    int selectedSensorPort() const {
        return m_sensor;
    }

    QString selectedMotorPort() const {
        return {};
    }

    QPointF rotationHandlePosition() const;

    QString tool() const {
        return m_tool;
    }

    QColor color() const {
        return m_color;
    }

    double strokeWidth() const {
        return m_strokeWidth;
    }

    bool showRegions() const {
        return m_regions;
    }

    double zoom() const {
        return m_scale;
    }

  public slots:
    void setTool(const QString &tool);
    void fitToView();
    void setGrid(bool enabled);
    void setSnap(bool enabled);
    void setLocked(bool locked);
    void setRunning(bool running);
    void setShowRegions(bool enabled);
    void setColor(const QColor &color);
    void setStrokeWidth(double millimetres);
    void zoomIn();
    void zoomOut();
    void undo();
    void redo();
    void clearHistory();
    void deleteSelection();
    void duplicateSelection();
    void rotateSelection(double degrees = 15.0);
    void setSelectedRobot(int robotId);
    void selectSensor(int robotId, int port);
    bool applyRobotConfiguration(int robotId, const QJsonObject &configuration);
    void installSensor(int robotId, int port, const QString &type);
    void installMotor(int robotId, const QString &port, const QString &type);
    // Commit the field editor's settings as one scene edit, retaining its mount.
    void applySensorSettings(int robotId, int port, const QJsonObject &sensor);
    void applyItemProperties(int itemIndex, const QJsonObject &properties);
    void showSelectionProperties();
    void showToolProperties();
    void setBackgroundImage(const QString &fileName);
    void clearBackgroundImage();

  signals:
    void toolChanged(const QString &tool);
    void colorChanged(const QColor &color);
    void strokeWidthChanged(double millimetres);
    void showRegionsChanged(bool enabled);
    void selectedRobotChanged(int robotId);
    void selectionChanged();
    void cursorPositionChanged(double x, double y);
    void statusMessage(const QString &message);
    void sceneEdited();
    void zoomChanged(double scale);
    void sensorSettingsRequested(int robotId, int port, const QPoint &globalPosition);

  protected:
    void paintEvent(QPaintEvent *) override;
    void resizeEvent(QResizeEvent *) override;
    void showEvent(QShowEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void contextMenuEvent(QContextMenuEvent *) override;

  private:
    QPointF toWorld(const QPointF &point) const;
    QPointF toScreen(const QPointF &point) const;
    QPointF snapped(const QPointF &point) const;
    QJsonObject makeItem(const QPointF &from, const QPointF &to) const;
    void applyEdit(const QJsonObject &scene, int movedRobot = -1);
    void remember(const QJsonObject &before);
    void pick(const QPointF &point);
    void zoomAt(const QPointF &screenPoint, double factor);
    void requestFit();
    void showMenu(const QPoint &globalPosition);
    void changeSelectedColor();
    void changeSelectedSize();
    void alignSensors();
    void showProperties(bool toolDefaults, const QPoint &position);
    void hideProperties();
    bool selectionPose(QPointF *center, double *angle, double *radius) const;
    void setSelectionAngle(QJsonObject &scene, double angle, const QPointF &center) const;
    bool movableItem(const QJsonObject &item) const;
    bool pickStart(const QPointF &screen);
    void drawStarts(QPainter &painter, const QJsonObject &scene) const;

    World *m_world;
    QString m_tool = QStringLiteral("select");
    QColor m_color = QColor("#20232a");
    double m_strokeWidth = 20;
    double m_scale = .35;
    QPointF m_offset{30, 30};
    bool m_grid = true, m_snap = false, m_locked = false;
    bool m_running = false, m_regions = false, m_fitted = false;
    QElapsedTimer m_lastSimulationRepaint;
    bool m_autoFit = true, m_fitQueued = false;
    int m_robot = 0, m_item = -1, m_sensor = -1, m_handle = -1;
    bool m_drag = false, m_pan = false, m_draw = false, m_robotHit = false, m_rotating = false;
    int m_startDragRobot = -1;
    bool m_startDragRotate = false;
    QJsonObject m_startDragPose, m_startDragPreview;
    QPointF m_rotationCenter, m_robotDragOrigin;
    double m_robotDragHeading = 0;
    double m_rotationStartPointer = 0, m_rotationStartAngle = 0;
    QPointF m_pressScreen, m_lastScreen, m_pressWorld, m_currentWorld;
    QJsonObject m_before;
    QVector<QJsonObject> m_undo, m_redo;
    QWidget *m_properties = nullptr;
};
} // namespace studio
