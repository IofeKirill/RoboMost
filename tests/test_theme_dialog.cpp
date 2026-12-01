#include "ui/Theme.h"
#include <QtWidgets>
#include <iostream>
#include <stdexcept>

namespace {
int checks = 0;
void check(bool value, const QString &message) {
    ++checks;
    if (!value) throw std::runtime_error(message.toStdString());
}
QRect paintedProbe(const QImage &image) {
    QRect bounds;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            const auto color = image.pixelColor(x, y);
            if (color.red() > 220 && color.blue() > 220 && color.green() < 50)
                bounds |= QRect(x, y, 1, 1);
        }
    return bounds;
}
}

int main(int argc, char **argv) {
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    QTemporaryDir temporary;
    QCoreApplication::setOrganizationName("RoboMostTests");
    QCoreApplication::setApplicationName("DialogIconSizing");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    try {
        using namespace studio::Theme;
        check(mode() == Mode::System && accentPreference() == Accent::Green,
              "A fresh installation follows the system and uses green");
        setMode(Mode::Dark);
        setAccent(Accent::Blue);
        check(mode() == Mode::Dark && accentPreference() == Accent::Blue,
              "The accent preference is independent of the appearance mode");
        setMode(Mode::System);
        check(mode() == Mode::System && accentPreference() == Accent::Blue,
              "Returning to the system mode keeps the accent preference");
        for (const bool light : {false, true}) {
            apply(light, Accent::Green);
            const auto green = QApplication::palette().color(QPalette::Link);
            apply(light, Accent::Blue);
            const auto blue = QApplication::palette().color(QPalette::Link);
            check(green.green() > green.blue() && blue.blue() > blue.green(),
                  "Green and blue accents both appear in this mode");
            check(isLight() == light && (QApplication::palette().color(QPalette::Window).lightness() > 128) == light,
                  "Choosing an accent preserves the light/dark mode");
            QFileDialog dialog(nullptr, QString::fromUtf8("Сохранить проект"));
            dialog.setOption(QFileDialog::DontUseNativeDialog);
            dialog.setAcceptMode(QFileDialog::AcceptSave);
            dialog.setDirectory(temporary.path());
            dialog.setNameFilter(QString::fromUtf8("Проект RoboMost (*.robomost)"));
            dialog.resize(900, 560);
            dialog.show(); QApplication::processEvents();
            const auto artifactDirectory = qEnvironmentVariable("ROBOMOST_TEST_ARTIFACT_DIR");
            if (!artifactDirectory.isEmpty()) {
                QDir().mkpath(artifactDirectory);
                const QString file = artifactDirectory + QString("/file-dialog-%1-qt%2-scale%3.png")
                    .arg(light ? "light" : "dark").arg(QT_VERSION_MAJOR)
                    .arg(dialog.devicePixelRatioF());
                check(dialog.grab().save(file), "Save real file-dialog screenshot");
            }
            const QStringList names{"backButton", "forwardButton", "toParentButton",
                                    "newFolderButton", "listModeButton", "detailModeButton"};
            for (const auto &name : names) {
                auto *button = dialog.findChild<QToolButton *>(name);
                check(button && button->isVisible(), "Real file-dialog button exists: " + name);
                check(!button->icon().isNull(), "Standard navigation icon exists: " + name);
                // A solid probe reveals the icon's actual painted area after
                // stylesheet padding/layout, not just its requested iconSize.
                QPixmap probe(20, 20); probe.fill(QColor(255, 0, 255));
                button->setEnabled(true); button->setIcon(QIcon(probe));
                button->update(); QApplication::processEvents();
                const auto image = button->grab().toImage();
                const auto bounds = paintedProbe(image);
                const auto ratio = image.devicePixelRatio();
                check(bounds.width() / ratio >= 18 && bounds.height() / ratio >= 18,
                      QString("Actual painted icon remains readable for %1 (%2x%3 at %4x)")
                          .arg(name).arg(bounds.width()).arg(bounds.height()).arg(ratio));
            }
            dialog.close();
        }
        std::cout << checks << " file-dialog theme checks passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
