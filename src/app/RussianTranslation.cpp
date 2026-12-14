#include "RussianTranslation.h"
#include "Localization.h"
#include <QCoreApplication>
#include <QHash>
#include <QSet>
#include <QTranslator>

namespace studio::RussianTranslation {
namespace {
class DialogTranslator final : public QTranslator {
  public:
    explicit DialogTranslator(QObject *parent) : QTranslator(parent) {}
    bool isEmpty() const override { return false; }
    QString translate(const char *context, const char *sourceText,
                      const char *, int) const override {
        static const QSet<QByteArray> contexts{
            "QPlatformTheme", "QDialogButtonBox", "QFileDialog", "QFileSystemModel",
            "QMessageBox", "QLineEdit", "QWidgetTextControl", "QAbstractSpinBox"};
        if (!context || !sourceText || !contexts.contains(QByteArray(context))) return {};
        static const QHash<QString, QString> text{
            {"OK", "ОК"}, {"Ok", "ОК"}, {"Save", "Сохранить"},
            {"Save All", "Сохранить всё"}, {"Open", "Открыть"}, {"Cancel", "Отмена"},
            {"Close", "Закрыть"}, {"Apply", "Применить"}, {"Reset", "Сбросить"},
            {"Help", "Справка"}, {"Yes", "Да"}, {"No", "Нет"},
            {"Yes to All", "Да для всех"}, {"No to All", "Нет для всех"},
            {"Abort", "Прервать"}, {"Retry", "Повторить"}, {"Ignore", "Пропустить"},
            {"Restore Defaults", "Восстановить по умолчанию"}, {"Discard", "Не сохранять"},
            {"Choose", "Выбрать"}, {"Select", "Выбрать"}, {"Select Folder", "Выбрать папку"},
            {"Choose Directory", "Выбрать папку"}, {"Directory:", "Папка:"},
            {"Look in:", "Папка:"}, {"File name:", "Имя файла:"},
            {"Files of type:", "Тип файлов:"}, {"Save as type:", "Тип файла:"},
            {"Folder name:", "Имя папки:"}, {"All Files", "Все файлы"},
            {"All Files (*)", "Все файлы (*)"}, {"All Files (*.*)", "Все файлы (*.*)"},
            {"All files (*)", "Все файлы (*)"}, {"Back", "Назад"}, {"Forward", "Вперёд"},
            {"Parent Directory", "На уровень вверх"}, {"List View", "Список"},
            {"Detail View", "Подробно"}, {"Create New Folder", "Создать папку"},
            {"New Folder", "Новая папка"}, {"Show hidden files", "Показать скрытые файлы"},
            {"Rename", "Переименовать"}, {"Delete", "Удалить"},
            {"Name", "Имя"}, {"Size", "Размер"}, {"Kind", "Тип"}, {"Type", "Тип"},
            {"Date Modified", "Дата изменения"}, {"File", "Файл"}, {"Folder", "Папка"},
            {"Directory", "Папка"}, {"My Computer", "Компьютер"}, {"Computer", "Компьютер"},
            {"This PC", "Этот компьютер"}, {"Network", "Сеть"}, {"Shortcut", "Ярлык"},
            {"Recent Places", "Недавние папки"}, {"Undo", "Отменить"}, {"Redo", "Повторить"},
            {"Cut", "Вырезать"}, {"Copy", "Копировать"}, {"Paste", "Вставить"},
            {"Select All", "Выделить всё"},
            {"%1 already exists.\nDo you want to replace it?", "%1 уже существует.\nЗаменить файл?"},
            {"File not found.\nPlease verify the correct file name was given.",
             "Файл не найден.\nПроверь правильность имени файла."},
            {"Directory not found.\nPlease verify the correct directory name was given.",
             "Папка не найдена.\nПроверь правильность имени папки."},
            {"Could not create directory.\n%1", "Не удалось создать папку.\n%1"}};
        auto key = QString::fromUtf8(sourceText);
        // Qt5 and Qt6 use different mnemonic positions for the same labels.
        // The bundled translation supplies proper accelerators where available.
        key.remove('&');
        const auto russian = text.value(key);
        return Localization::language() == QStringLiteral("ru") ? russian : Localization::lookup(russian);
    }
};
}

void install() {
    auto *application = QCoreApplication::instance();
    if (!application || application->findChild<QTranslator *>(
            QStringLiteral("robomostRussianDialogFallback"), Qt::FindDirectChildrenOnly)) return;
    auto *fallback = new DialogTranslator(application);
    fallback->setObjectName(QStringLiteral("robomostRussianDialogFallback"));
    QCoreApplication::installTranslator(fallback);
    if (Localization::language() != QStringLiteral("ru")) return;
    auto *official = new QTranslator(application);
    official->setObjectName(QStringLiteral("robomostRussianQtTranslation"));
    if (official->load(QStringLiteral(":/translations/qtbase_ru.qm")))
        QCoreApplication::installTranslator(official);
    else
        delete official;
}
}
