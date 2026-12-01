#pragma once
#include <QWidget>
#include <QMap>
#include <QVector>
#include <QPointF>
#include <QSet>

namespace studio {
class GraphWidget : public QWidget {
    Q_OBJECT
  public:
    explicit GraphWidget(QWidget *parent = nullptr);
    void append(double time, const QMap<QString, double> &values);
    void clear();
    QStringList channels() const;
    void setChannels(const QSet<QString> &channels);
    bool saveCsv(const QString &path) const;
    double windowSeconds = 20;

  protected:
    void paintEvent(QPaintEvent *) override;

  private:
    QMap<QString, QVector<QPointF>> m_data;
    QSet<QString> m_channels;
    double m_latest = 0;
    bool m_explicitSelection = false;
};
} // namespace studio
