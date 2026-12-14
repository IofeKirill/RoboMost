#include "../app/Localization.h"
#include "TaskEditor.h"
#include "TaskEngine.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSet>
#include <algorithm>
#include <functional>
#include <QTableWidget>
#include <QTabWidget>
#include <QVBoxLayout>

namespace studio {
namespace {
QStringList cells(const QTableWidget *t, int row) {
    QStringList out;
    for (int i = 0; i < t->columnCount(); ++i)
        out.append(t->item(row, i) ? t->item(row, i)->text() : QString());
    return out;
}

void put(QTableWidget *t, int row, int col, const QString &value) {
    t->setItem(row, col, new QTableWidgetItem(value));
}

void put(QTableWidget *t, int row, int col, double value) {
    put(t, row, col, QString::number(value, 'g', 12));
}

QComboBox *choice(QTableWidget *t, int row, int col, const QList<QPair<QString, QString>> &options,
                  const QString &value, bool editable = false) {
    auto *c = new QComboBox(t);
    c->setEditable(editable);
    for (const auto &v : options)
        c->addItem(v.second, v.first);
    int index = c->findData(value);
    if (index >= 0)
        c->setCurrentIndex(index);
    else if (editable)
        c->setEditText(value);
    t->setCellWidget(row, col, c);
    return c;
}

QString selected(const QTableWidget *t, int row, int col) {
    auto *c = qobject_cast<QComboBox *>(t->cellWidget(row, col));
    return c ? (c->currentIndex() >= 0 && c->currentText() == c->itemText(c->currentIndex())
                    ? c->currentData().toString()
                    : c->currentText())
             : QString();
}

void check(QTableWidget *t, int row, int col, bool value) {
    auto *c = new QCheckBox(t);
    c->setChecked(value);
    t->setCellWidget(row, col, c);
}

bool checked(const QTableWidget *t, int row, int col) {
    auto *c = qobject_cast<QCheckBox *>(t->cellWidget(row, col));
    return c && c->isChecked();
}

QList<QPair<QString, QString>> robots(const QJsonObject &s) {
    QList<QPair<QString, QString>> out;
    auto r = s["robots"].toArray();
    for (int i = 0; i < r.size(); ++i) {
        auto o = r[i].toObject();
        out.append({o["sourceId"].toString(QString("robot%1").arg(i + 1)),
                    o["name"].toString(QString("EV3 %1").arg(i + 1))});
    }
    return out;
}

QList<QPair<QString, QString>> zones(const QTableWidget *t) {
    QList<QPair<QString, QString>> out;
    for (int i = 0; i < t->rowCount(); ++i) {
        const auto a = cells(t, i);
        out.append({a.value(0), a.value(1).isEmpty() ? a.value(0) : a.value(1)});
    }
    return out;
}

QTableWidget *table(QWidget *parent, const QStringList &headers) {
    auto *t = new QTableWidget(0, headers.size(), parent);
    t->setHorizontalHeaderLabels(headers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->horizontalHeader()->setStretchLastSection(true);
    t->verticalHeader()->setVisible(false);
    return t;
}

QWidget *tablePage(QTabWidget *tabs, const QString &name, QTableWidget *t, const std::function<void()> &add) {
    auto *page = new QWidget(tabs);
    auto *l = new QVBoxLayout(page);
    l->addWidget(t);
    auto *buttons = new QHBoxLayout;
    auto *a = new QPushButton(studio::Localization::text("Добавить"), page), *remove = new QPushButton(studio::Localization::text("Удалить"), page);
    buttons->addWidget(a);
    buttons->addWidget(remove);
    buttons->addStretch();
    l->addLayout(buttons);
    QObject::connect(a, &QPushButton::clicked, page, add);
    QObject::connect(remove, &QPushButton::clicked, page, [t] {
        if (t->currentRow() >= 0)
            t->removeRow(t->currentRow());
    });
    tabs->addTab(page, name);
    return page;
}
} // namespace

TaskEditor::TaskEditor(const QJsonObject &scene, QWidget *parent)
    : QDialog(parent), m_scene(scene), m_result(scene) {
    setWindowTitle(studio::Localization::text("Редактор задания и зон"));
    resize(1180, 720);
    setMinimumSize(800, 520);
    auto *root = new QVBoxLayout(this);
    auto *intro =
        new QLabel(studio::Localization::text("Этапы проверяются по положению роботов и предметов. Зона засчитывается, когда в ней "
                   "находится не менее половины проекции объекта. Размеры зон — в миллиметрах."),
                   this);
    intro->setWordWrap(true);
    root->addWidget(intro);
    m_tabs = new QTabWidget(this);
    root->addWidget(m_tabs, 1);
    auto b = scene["task"].toObject()["builder"].toObject();
    if (b.isEmpty())
        b = TaskEngine::emptyBuilder();
    auto *description = new QWidget(m_tabs);
    auto *form = new QFormLayout(description);
    m_title = new QLineEdit(b["title"].toString(), description);
    form->addRow(studio::Localization::text("Название"), m_title);
    m_description = new QPlainTextEdit(b["description"].toString(), description);
    m_description->setPlaceholderText(studio::Localization::text("Текст задания для ученика"));
    form->addRow(studio::Localization::text("Описание"), m_description);
    m_order = new QComboBox(description);
    m_order->addItem(studio::Localization::text("По очереди"), "sequence");
    m_order->addItem(studio::Localization::text("В любом порядке"), "any");
    m_order->setCurrentIndex(b["order"].toString() == "any" ? 1 : 0);
    form->addRow(studio::Localization::text("Порядок этапов"), m_order);
    m_limit = new QDoubleSpinBox(description);
    m_limit->setRange(0, 86400);
    m_limit->setDecimals(1);
    m_limit->setSuffix(" с");
    m_limit->setValue(b["limit"].toDouble());
    m_limit->setSpecialValueText("Без ограничения");
    form->addRow(studio::Localization::text("Лимит времени"), m_limit);
    m_timeout = new QComboBox(description);
    m_timeout->addItem(studio::Localization::text("Не выполнено"), "fail");
    m_timeout->addItem(studio::Localization::text("Завершить и сохранить баллы"), "finish");
    m_timeout->setCurrentIndex(b["timeout"].toString() == "finish" ? 1 : 0);
    form->addRow(studio::Localization::text("По истечении времени"), m_timeout);
    m_finish = new QComboBox(description);
    m_finish->addItem(studio::Localization::text("Все обязательные этапы"), "all");
    m_finish->addItem(studio::Localization::text("Этапы и финишная зона"), "zone");
    m_finish->addItem(studio::Localization::text("По истечении времени"), "time");
    m_finish->setCurrentIndex(std::max(0, m_finish->findData(b["finish"].toObject()["mode"].toString())));
    form->addRow(studio::Localization::text("Завершение"), m_finish);
    auto *finishRobot = new QComboBox(description);
    finishRobot->setObjectName("finishRobot");
    for (const auto &p : robots(scene))
        finishRobot->addItem(p.second, p.first);
    finishRobot->setCurrentIndex(
        std::max(0, finishRobot->findData(b["finish"].toObject()["robot"].toString())));
    form->addRow(studio::Localization::text("Робот на финише"), finishRobot);
    auto *finishZone = new QLineEdit(b["finish"].toObject()["region"].toString(), description);
    finishZone->setObjectName("finishRegion");
    finishZone->setPlaceholderText(studio::Localization::text("ID зоны из вкладки «Зоны»"));
    form->addRow(studio::Localization::text("Финишная зона"), finishZone);
    auto *templates = new QHBoxLayout;
    for (const auto &p : QList<QPair<QString, QString>>{{"reach", "Доехать до зоны"},
                                                        {"visit", "Маршрут"},
                                                        {"deliver", "Доставка"},
                                                        {"eject", "Кегельринг"},
                                                        {"stop", "Остановка"}}) {
        auto *button = new QPushButton(p.second, description);
        templates->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, p] {
            addStep({{"type", p.first},
                     {"name", p.second},
                     {"points", p.first == "eject" ? 5 : 10},
                     {"group", "can"}});
            m_tabs->setCurrentIndex(2);
        });
    }
    form->addRow(studio::Localization::text("Добавить этап"), templates);
    m_tabs->addTab(description, studio::Localization::text("Описание"));
    m_regions = table(
        this, {"ID", "Название", "Форма", "X, мм", "Y, мм", "Ширина, мм", "Высота, мм", "Цвет", "Видна"});
    tablePage(m_tabs, "Зоны", m_regions, [this] { addRegion(); });
    for (const auto &v : scene["items"].toArray())
        if (v.toObject()["type"].toString() == "zone")
            addRegion(v.toObject());
    m_steps = table(this, {"Название", "Действие", "Робот / предметы", "Зона",
                           "Зоны маршрута (ID через запятую)", "Баллы", "Остановка, с", "Количество",
                           "Необязательный", "Одновременно", "Повтор", "Сообщение"});
    auto *stepsPage = tablePage(m_tabs, "Этапы", m_steps, [this] { addStep(); });
    auto *sl = qobject_cast<QVBoxLayout *>(stepsPage->layout());
    auto *orderButtons = new QHBoxLayout;
    for (const auto &p : QList<QPair<QString, int>>{{"↑ Переместить выше", -1}, {"↓ Переместить ниже", 1}}) {
        auto *button = new QPushButton(p.first, stepsPage);
        orderButtons->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, p] {
            const int row = m_steps->currentRow(), next = row + p.second;
            if (row < 0 || next < 0 || next >= m_steps->rowCount())
                return;
            auto b = builder();
            auto steps = b["steps"].toArray();
            auto a = steps[row];
            steps[row] = steps[next];
            steps[next] = a;
            m_steps->setRowCount(0);
            for (const auto &v : steps)
                addStep(v.toObject());
            m_steps->selectRow(next);
        });
    }
    orderButtons->addStretch();
    sl->addLayout(orderButtons);
    for (const auto &v : b["steps"].toArray())
        addStep(v.toObject());
    m_violations =
        table(this, {"Робот", "Запрещённая зона", "Штраф, баллы", "Действие", "Повтор", "Сообщение"});
    tablePage(m_tabs, "Нарушения", m_violations, [this] { addViolation(); });
    for (const auto &v : b["violations"].toArray())
        addViolation(v.toObject());
    auto *advanced = new QWidget(m_tabs);
    auto *al = new QVBoxLayout(advanced);
    auto *note = new QLabel(studio::Localization::text("Сложные задания ZMROBO сохраняются как дерево nodes. Эта вкладка позволяет "
                            "изменить условия, события, переменные, сообщения, setUp/drop, success/fail. Для "
                            "применения JSON оставьте эту вкладку открытой при сохранении."),
                            advanced);
    note->setWordWrap(true);
    al->addWidget(note);
    m_json = new QPlainTextEdit(advanced);
    m_json->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_json->setPlainText(QString::fromUtf8(QJsonDocument(scene["task"].toObject()).toJson()));
    al->addWidget(m_json, 1);
    auto *generate = new QPushButton(studio::Localization::text("Получить JSON из этапов"), advanced);
    al->addWidget(generate);
    connect(generate, &QPushButton::clicked, this, [this] {
        QStringList errors;
        auto task = TaskEngine::compileBuilder(builder(), draftScene(), &errors);
        if (!errors.isEmpty()) {
            QMessageBox::warning(this, studio::Localization::text("Проверьте задание"), errors.join('\n'));
            return;
        }
        m_json->setPlainText(QString::fromUtf8(QJsonDocument(task).toJson()));
    });
    m_tabs->addTab(advanced, studio::Localization::text("Правила JSON"));
    if (scene["task"].toObject()["nodes"].isArray() &&
        scene["task"].toObject()["builder"].toObject().isEmpty())
        m_tabs->setCurrentIndex(4);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    root->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, this, &TaskEditor::saveDraft);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void TaskEditor::addRegion(const QJsonObject &r) {
    int row = m_regions->rowCount();
    m_regions->insertRow(row);
    put(m_regions, row, 0, r["id"].toString(QString("zone%1").arg(row + 1)));
    put(m_regions, row, 1, r["name"].toString(QString("Зона %1").arg(row + 1)));
    choice(m_regions, row, 2, {{"rectangle", "Прямоугольник"}, {"ellipse", "Эллипс"}},
           r["kind"].toString("rectangle"));
    put(m_regions, row, 3, r["x"].toDouble(1000));
    put(m_regions, row, 4, r["y"].toDouble(1000));
    put(m_regions, row, 5, r["width"].toDouble(300));
    put(m_regions, row, 6, r["height"].toDouble(300));
    put(m_regions, row, 7, r["color"].toString("#bb55aa"));
    check(m_regions, row, 8, r["visible"].toBool(true));
}

void TaskEditor::addStep(const QJsonObject &a) {
    const int row = m_steps->rowCount();
    m_steps->insertRow(row);
    put(m_steps, row, 0, a["name"].toString(QString("Этап %1").arg(row + 1)));
    choice(m_steps, row, 1,
           {{"reach", "Доехать до зоны"},
            {"visit", "Маршрут по зонам"},
            {"deliver", "Доставить предметы"},
            {"eject", "Вытолкнуть предметы"},
            {"stop", "Остановиться в зоне"}},
           a["type"].toString("reach"));
    auto options = robots(m_scene);
    options.append(QPair<QString, QString>{"can", "Все банки"});
    options.append(QPair<QString, QString>{"ball", "Все мячи"});
    QString object = a["robot"].toString(options.isEmpty() ? "robot1" : options.first().first);
    if (a["type"].toString() == "deliver" || a["type"].toString() == "eject") {
        object = a["group"].toString("can");
        if (object.isEmpty()) {
            QStringList ids;
            for (const auto &v : a["objects"].toArray())
                ids.append(v.toString());
            object = ids.join(", ");
        }
    }
    choice(m_steps, row, 2, options, object, true);
    choice(m_steps, row, 3, zones(m_regions), a["region"].toString(), true);
    QStringList route;
    for (const auto &v : a["regions"].toArray())
        route.append(v.toString());
    put(m_steps, row, 4, route.join(", "));
    put(m_steps, row, 5, a["points"].toDouble());
    put(m_steps, row, 6, a["seconds"].toDouble(1));
    put(m_steps, row, 7, a["count"].toInt());
    check(m_steps, row, 8, a["optional"].toBool());
    check(m_steps, row, 9, a["simultaneous"].toBool(true));
    choice(m_steps, row, 10, {{"once", "Один раз"}, {"entry", "При каждом новом входе"}},
           a["repeat"].toString("once"));
    put(m_steps, row, 11, a["message"].toString());
    m_steps->item(row, 0)->setData(Qt::UserRole, a);
}

void TaskEditor::addViolation(const QJsonObject &a) {
    const int row = m_violations->rowCount();
    m_violations->insertRow(row);
    choice(m_violations, row, 0, robots(m_scene), a["robot"].toString("robot1"));
    choice(m_violations, row, 1, zones(m_regions), a["region"].toString(), true);
    put(m_violations, row, 2, a["penalty"].toDouble());
    choice(m_violations, row, 3, {{"penalty", "Штраф и продолжить"}, {"fail", "Завершить с нарушением"}},
           a["action"].toString("penalty"));
    choice(m_violations, row, 4, {{"once", "Один раз"}, {"entry", "Каждый новый вход"}},
           a["repeat"].toString("once"));
    put(m_violations, row, 5, a["message"].toString("Заезд в запрещённую зону"));
}

QJsonObject TaskEditor::builder() const {
    auto b = m_scene["task"].toObject()["builder"].toObject();
    if (b.isEmpty())
        b = TaskEngine::emptyBuilder();
    b["title"] = m_title->text().trimmed();
    b["description"] = m_description->toPlainText();
    b["order"] = m_order->currentData().toString();
    b["limit"] = m_limit->value();
    b["timeout"] = m_timeout->currentData().toString();
    b["finish"] = QJsonObject{{"mode", m_finish->currentData().toString()},
                              {"robot", findChild<QComboBox *>("finishRobot")->currentData().toString()},
                              {"region", findChild<QLineEdit *>("finishRegion")->text().trimmed()}};
    QJsonArray steps, violations;
    for (int i = 0; i < m_steps->rowCount(); ++i) {
        const auto c = cells(m_steps, i);
        auto a = m_steps->item(i, 0)->data(Qt::UserRole).value<QJsonObject>();
        const auto type = selected(m_steps, i, 1), obj = selected(m_steps, i, 2);
        a["id"] = QString("s%1").arg(i + 1);
        a["name"] = c[0];
        a["type"] = type;
        a["robot"] = obj;
        a["region"] = selected(m_steps, i, 3);
        QJsonArray route;
        for (const auto &v : c[4].split(',', Qt::SkipEmptyParts))
            route.append(v.trimmed());
        a["regions"] = route;
        a["routeOrder"] = a["routeOrder"].toString("sequence");
        a["points"] = c[5].toDouble();
        a["seconds"] = c[6].toDouble();
        a["count"] = c[7].toInt();
        a["optional"] = checked(m_steps, i, 8);
        a["simultaneous"] = checked(m_steps, i, 9);
        a["repeat"] = selected(m_steps, i, 10);
        a["message"] = c[11];
        if (type == "deliver" || type == "eject") {
            a["group"] = obj == "can" || obj == "ball" ? obj : "";
            if (a["group"].toString().isEmpty()) {
                QJsonArray objects;
                for (const auto &v : obj.split(',', Qt::SkipEmptyParts))
                    objects.append(v.trimmed());
                a["objects"] = objects;
            }
        }
        steps.append(a);
    }
    for (int i = 0; i < m_violations->rowCount(); ++i) {
        const auto c = cells(m_violations, i);
        violations.append(QJsonObject{{"robot", selected(m_violations, i, 0)},
                                      {"region", selected(m_violations, i, 1)},
                                      {"penalty", c[2].toDouble()},
                                      {"action", selected(m_violations, i, 3)},
                                      {"repeat", selected(m_violations, i, 4)},
                                      {"message", c[5]}});
    }
    b["steps"] = steps;
    b["violations"] = violations;
    return b;
}

QJsonObject TaskEditor::draftScene() const {
    auto scene = m_scene;
    QJsonArray items;
    for (const auto &v : scene["items"].toArray())
        if (v.toObject()["type"].toString() != "zone")
            items.append(v);
    for (int i = 0; i < m_regions->rowCount(); ++i) {
        const auto c = cells(m_regions, i);
        items.append(QJsonObject{{"type", "zone"},
                                 {"id", c[0].trimmed()},
                                 {"name", c[1]},
                                 {"kind", selected(m_regions, i, 2)},
                                 {"x", c[3].toDouble()},
                                 {"y", c[4].toDouble()},
                                 {"width", c[5].toDouble()},
                                 {"height", c[6].toDouble()},
                                 {"color", c[7]},
                                 {"visible", checked(m_regions, i, 8)}});
    }
    scene["items"] = items;
    return scene;
}

void TaskEditor::saveDraft() {
    auto scene = draftScene();
    QSet<QString> zones;
    for (const auto &v : scene["items"].toArray()) {
        const auto o = v.toObject();
        if (o["type"].toString() != "zone")
            continue;
        const auto id = o["id"].toString();
        if (id.isEmpty() || zones.contains(id) || o["width"].toDouble() <= 0 || o["height"].toDouble() <= 0) {
            QMessageBox::warning(this, studio::Localization::text("Проверьте зоны"),
                                 studio::Localization::text("У каждой зоны должен быть уникальный ID и положительные размеры."));
            return;
        }
        zones.insert(id);
    }
    QJsonObject task;
    QStringList errors;
    if (m_tabs->currentIndex() == 4) {
        QJsonParseError e;
        auto d = QJsonDocument::fromJson(m_json->toPlainText().toUtf8(), &e);
        if (!d.isObject()) {
            QMessageBox::warning(this, studio::Localization::text("Ошибка JSON"), e.errorString());
            return;
        }
        task = d.object();
        errors = TaskEngine::validate(task, scene);
    } else
        task = TaskEngine::compileBuilder(builder(), scene, &errors);
    if (!errors.isEmpty()) {
        QMessageBox::warning(this, studio::Localization::text("Проверьте задание"), errors.join('\n'));
        return;
    }
    scene["task"] = task;
    scene.remove("courseRules");
    scene["title"] =
        task["builder"].toObject()["title"].toString(task["title"].toString(scene["title"].toString()));
    scene["fieldLocked"] = false;
    m_result = scene;
    accept();
}

QJsonObject TaskEditor::configuration() const {
    return m_result;
}
} // namespace studio
