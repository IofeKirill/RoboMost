#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QXmlStreamReader>
#include <iostream>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const QDir resources(QDir(STUDIO_SOURCE_DIR).filePath("resources"));
    int checked = 0, failures = 0;
    for (const auto &qrcName : resources.entryList({"studio.qrc", "images*.qrc"}, QDir::Files)) {
        QFile qrc(resources.filePath(qrcName));
        if (!qrc.open(QIODevice::ReadOnly)) return 1;
        QXmlStreamReader xml(&qrc);
        QString prefix;
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement() && xml.name() == "qresource")
                prefix = xml.attributes().value("prefix").toString();
            if (!xml.isStartElement() || xml.name() != "file") continue;
            const auto alias = xml.attributes().value("alias").toString();
            const auto relative = xml.readElementText();
            if (!relative.endsWith(".png") && !relative.endsWith(".ico")) continue;
            const auto resourcePath = ":" + QDir::cleanPath(prefix + "/" + (alias.isEmpty() ? relative : alias));
            QFile source(resources.filePath(relative)), embedded(resourcePath);
            const bool equal = source.open(QIODevice::ReadOnly) && embedded.open(QIODevice::ReadOnly) &&
                               source.readAll() == embedded.readAll();
            const bool decoded = !QImage(resourcePath).isNull();
            ++checked;
            if (!equal || !decoded) {
                ++failures;
                std::cerr << "FAIL: missing, stale or unreadable embedded image "
                          << resourcePath.toStdString() << '\n';
            }
        }
        if (xml.hasError()) return 1;
    }
    if (!checked) return 1;
    std::cout << checked << " embedded images match source and decode; " << failures << " failures\n";
    return failures ? 1 : 0;
}
