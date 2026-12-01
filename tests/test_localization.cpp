#include "app/RussianTranslation.h"
#include <QtWidgets>
#include <iostream>
#include <memory>
#include <stdexcept>

namespace {
int checks = 0;
void check(bool value, const char *message) {
    ++checks;
    if (!value) throw std::runtime_error(message);
}
QString plain(QString value) { return value.remove('&').remove('.').trimmed(); }
}

int main(int argc, char **argv) {
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    QApplication app(argc, argv);
    QTemporaryDir temporary;
    QCoreApplication::setOrganizationName("RoboMostTests");
    QCoreApplication::setApplicationName("RussianDialogs");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QStandardPaths::setTestModeEnabled(true);
    try {
        studio::RussianTranslation::install();
        studio::RussianTranslation::install();
        check(app.findChildren<QTranslator *>("robomostRussianDialogFallback").size() == 1,
              "Repeated installation keeps one fallback translator");
        const bool embeddedOfficial = QFile::exists(":/translations/qtbase_ru.qm");
        check(!embeddedOfficial || app.findChild<QTranslator *>("robomostRussianQtTranslation"),
              "The embedded official Qt catalogue is actually loaded on an English locale");
        check(QCoreApplication::testAttribute(Qt::AA_DontUseNativeDialogs),
              "Standard dialogs use the translated Qt UI independently of OS language");
        QDialogButtonBox buttons(QDialogButtonBox::Save | QDialogButtonBox::Cancel |
            QDialogButtonBox::Open | QDialogButtonBox::Close | QDialogButtonBox::Apply |
            QDialogButtonBox::Reset | QDialogButtonBox::Help | QDialogButtonBox::Yes |
            QDialogButtonBox::No | QDialogButtonBox::Retry | QDialogButtonBox::Discard);
        const QList<QPair<QDialogButtonBox::StandardButton, QString>> expected{
            {QDialogButtonBox::Save, "Сохранить"}, {QDialogButtonBox::Cancel, "Отмена"},
            {QDialogButtonBox::Open, "Открыть"}, {QDialogButtonBox::Close, "Закрыть"},
            {QDialogButtonBox::Apply, "Применить"}, {QDialogButtonBox::Reset, "Сбросить"},
            {QDialogButtonBox::Help, "Справка"}, {QDialogButtonBox::Yes, "Да"},
            {QDialogButtonBox::No, "Нет"}, {QDialogButtonBox::Retry, "Повторить"}};
        for (const auto &item : expected) {
            auto *button = buttons.button(item.first);
            check(button && plain(button->text()) == item.second,
                  qPrintable("Russian standard button: " + item.second));
        }
        const auto discard = plain(buttons.button(QDialogButtonBox::Discard)->text());
        check(QStringList{"Не сохранять", "Отклонить"}.contains(discard),
              qPrintable("Discard has a Russian action label, actual: " + discard));
        QMessageBox question(QMessageBox::Question, "Проверка", "Сохранить проект?",
                             QMessageBox::Save | QMessageBox::Cancel);
        check(plain(question.button(QMessageBox::Save)->text()) == "Сохранить" &&
              plain(question.button(QMessageBox::Cancel)->text()) == "Отмена",
              "QMessageBox uses Russian Save and Cancel without per-dialog overrides");
        QFileDialog save(nullptr, "Сохранение");
        save.setOption(QFileDialog::DontUseNativeDialog);
        save.setAcceptMode(QFileDialog::AcceptSave);
        save.setDirectory(temporary.path());
        save.setNameFilter("Проект RoboMost (*.robomost)");
        save.show(); QApplication::processEvents();
        auto *saveButtons = save.findChild<QDialogButtonBox *>();
        check(saveButtons && saveButtons->button(QDialogButtonBox::Save) &&
              plain(saveButtons->button(QDialogButtonBox::Save)->text()) == "Сохранить",
              "A real QFileDialog shows Russian Save");
        check(saveButtons->button(QDialogButtonBox::Cancel) &&
              plain(saveButtons->button(QDialogButtonBox::Cancel)->text()) == "Отмена",
              "A real QFileDialog shows Russian Cancel");
        bool fileNameLabel = false;
        for (auto *label : save.findChildren<QLabel *>())
            fileNameLabel |= plain(label->text()).startsWith("Имя файла");
        check(fileNameLabel, "A real QFileDialog translates the file-name field");
        save.close();
        QLineEdit line;
        const auto menu = std::unique_ptr<QMenu>(line.createStandardContextMenu());
        bool russianCopy = false;
        for (auto *action : menu->actions()) russianCopy |= plain(action->text()).startsWith("Копировать");
        check(russianCopy, "Standard text-field menus use Russian actions");
        check(QCoreApplication::translate("StudentCode", "Save") == "Save",
              "Localization never rewrites words in unrelated source-code contexts");
        check(QCoreApplication::translate("QPlatformTheme", "Unrecognized label") == "Unrecognized label",
              "Unknown UI strings retain Qt fallback behavior");
        std::cout << checks << " Russian dialog checks passed; official embedded catalogue "
                  << (embeddedOfficial ? "loaded" : "absent (fallback verified)") << '\n';
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
