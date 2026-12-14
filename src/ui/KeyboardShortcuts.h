#pragma once
#include "../app/Localization.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

namespace studio::KeyboardShortcuts {

struct Entry { const char *keys; const char *action; };

// A section header has no key sequence. Both Help menus share this list.
inline constexpr Entry entries[] = {
    {nullptr, "Управление программой"},
    {"F5", "Открыть 2D-модель без запуска"},
    {"F5", "В Arduino сразу запустить симуляцию"},
    {"Ctrl + F5", "Запустить программу в 2D"},
    {"Shift + F5", "Остановить выполнение в модели"},
    {"F6", "Загрузить программу на робота"},
    {"F7", "Проверить или скомпилировать программу"},
    {"F8", "Приостановить или продолжить симуляцию в 2D"},
    {"Ctrl + B", "Собрать программу для 2D без запуска"},
    {nullptr, "Работа с проектами"},
    {"Ctrl + N", "Создать проект"},
    {"Ctrl + O", "Открыть проект"},
    {"Ctrl + S", "Сохранить"},
    {"Ctrl + Shift + S", "Сохранить как…"},
    {"Ctrl + Z", "Отменить действие"},
    {"Ctrl + Y", "Повторить действие"},
    {nullptr, "Редактор кода"},
    {"Ctrl + Space", "Вызвать автодополнение"},
    {"Ctrl + /", "Закомментировать или раскомментировать строки"},
    {"Ctrl + F", "Найти текст"},
    {"Ctrl + H", "Поиск и замена"},
    {"F3", "Следующее совпадение"},
    {"Shift + F3", "Предыдущее совпадение"},
    {"Tab", "Увеличить отступ"},
    {"Shift + Tab", "Уменьшить отступ"},
    {"Ctrl + колесо мыши", "Изменить размер шрифта"},
    {"Ctrl + «+» / «−»", "Изменить размер шрифта"},
    {"Esc", "Закрыть поиск или подсказку"},
    {nullptr, "Редактор поля 2D"},
    {"Ctrl + D", "Дублировать объект"},
    {"Delete / Backspace", "Удалить выделенное"},
    {"← / →", "Повернуть на 1°"},
    {"Ctrl + ← / →", "Повернуть на 45°"},
    {"Shift + ← / →", "Повернуть на 90°"},
    {"R", "Повернуть вправо на 1°"},
    {"Ctrl + колесо мыши", "Масштабировать поле"},
    {"+ / −", "Изменить масштаб"},
    {"0", "Вписать поле в окно"},
    {"Esc", "Отменить текущее действие и перейти к выделению"},
    {nullptr, "Ручное управление в 3D"},
    {"W / S", "Вперёд / назад"},
    {"A / D", "Повернуть или сместиться вбок на колёсах Mecanum"},
    {"Q / E", "Двигаться по диагонали вперёд на колёсах Mecanum"},
    {"Z / C", "Двигаться по диагонали назад на колёсах Mecanum"},
    {"← / →", "Вращаться влево / вправо"},
    {"Пробел / X", "Затормозить"},
    {"Esc", "Выйти из ручного управления"},
    {nullptr, "Блок-схемы и Arduino"},
    {"Ctrl + C / Ctrl + V", "Скопировать / вставить"},
    {"Ctrl + Z / Ctrl + Y", "Отменить / повторить действие"},
    {"Delete", "Удалить выделенное"},
    {"Пробел + ЛКМ", "Переместить полотно блок-схемы перетаскиванием"},
    {"R", "Повернуть компонент Arduino на 90°"},
    {"Ctrl + D", "Дублировать компоненты Arduino вместе с соединениями"},
    {nullptr, "Встроенные презентации"},
    {"F11", "Включить или выключить полноэкранный режим"},
    {"← / →", "Предыдущий / следующий слайд"},
    {"Home / End", "Первый / последний слайд"},
    {"Esc", "Выйти из полноэкранного режима"},
};

inline QString searchKey(QString value) {
    return value.toCaseFolded().remove(' ').remove(QChar(0x00ab)).remove(QChar(0x00bb))
        .remove(QChar(0x201c)).remove(QChar(0x201d)).replace(QChar(0x2212), QChar('-'));
}

class Heading final : public QTableWidgetItem {
public:
    using QTableWidgetItem::QTableWidgetItem;
    QVariant data(int role) const override {
        if (role == Qt::BackgroundRole && tableWidget())
            return tableWidget()->palette().alternateBase();
        return QTableWidgetItem::data(role);
    }
};

inline void show(QWidget *owner) {
    using Localization::text;
    const auto name = QStringLiteral("keyboardShortcutsDialog");
    if (auto *current = owner->findChild<QDialog *>(name, Qt::FindDirectChildrenOnly)) {
        current->showNormal();
        current->raise();
        current->activateWindow();
        return;
    }
    auto *dialog = new QDialog(owner);
    dialog->setObjectName(name);
    dialog->setWindowTitle(text("Горячие клавиши"));
    dialog->setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->resize(qBound(430, owner->width()-48, 760), qBound(330, owner->height()-90, 630));
    auto *layout = new QVBoxLayout(dialog);
    auto *search = new QLineEdit(dialog);
    search->setObjectName("shortcutSearch");
    search->setPlaceholderText(text("Поиск по клавише, действию или разделу"));
    search->setAccessibleName(search->placeholderText());
    search->setClearButtonEnabled(true);
    layout->addWidget(search);
    auto *table = new QTableWidget(0, 2, dialog);
    table->setObjectName("shortcutTable");
    table->setAccessibleName(dialog->windowTitle());
    table->setHorizontalHeaderLabels({text("Клавиши"), text("Действие")});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setShowGrid(false);
    table->setWordWrap(true);
    table->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->setColumnWidth(0, qMin(dialog->width()*2/5, qMax(180, search->fontMetrics().height()*13)));
    layout->addWidget(table, 1);
    auto *empty = new QLabel(text("Совпадений нет"), dialog);
    empty->setAlignment(Qt::AlignCenter);
    layout->addWidget(empty, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    buttons->button(QDialogButtonBox::Close)->setText(text("Закрыть"));
    buttons->button(QDialogButtonBox::Close)->setAutoDefault(false);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
    layout->addWidget(buttons);
    int group = 0;
    for (const auto &entry : entries) {
        const int row = table->rowCount();
        table->insertRow(row);
        const auto description = text(entry.action);
        if (!entry.keys) {
            table->setSpan(row, 0, 1, 2);
            auto *heading = new Heading(QString::number(++group) + ". " + description);
            auto font = heading->font();
            font.setBold(true);
            heading->setFont(font);
            heading->setFlags(Qt::ItemIsEnabled);
            table->setItem(row, 0, heading);
        } else {
            const auto keys = text(entry.keys);
            auto *key = new QTableWidgetItem(keys);
            auto font = key->font();
            font.setBold(true);
            key->setFont(font);
            table->setItem(row, 0, key);
            table->setItem(row, 1, new QTableWidgetItem(description));
        }
    }
    table->verticalHeader()->setMinimumSectionSize(table->fontMetrics().height() + 10);
    table->verticalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    const auto filter = [table, empty](const QString &input) {
        const QString query = searchKey(input);
        int heading = -1;
        bool groupMatches = false, found = false;
        for (int row = 0; row < table->rowCount(); ++row) {
            auto *first = table->item(row, 0);
            auto *second = table->item(row, 1);
            if (!second) {
                heading = row;
                groupMatches = searchKey(first->text()).contains(query);
                table->hideRow(row);
                continue;
            }
            const bool match = groupMatches || searchKey(first->text()).contains(query)
                               || searchKey(second->text()).contains(query);
            table->setRowHidden(row, !match);
            if (match) {
                table->showRow(heading);
                found = true;
            }
        }
        empty->setVisible(!found);
        table->setVisible(found);
        table->scrollToTop();
    };
    QObject::connect(search, &QLineEdit::textChanged, dialog, filter);
    filter({});
    dialog->show();
    search->setFocus();
}
} // namespace studio::KeyboardShortcuts
