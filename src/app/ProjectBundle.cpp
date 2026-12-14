#include "ProjectBundle.h"
#include "../blocks/VisualProgram.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QSaveFile>
#include <QSet>
#include <QTemporaryDir>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace studio {
namespace {
const QByteArray Magic("ROBOMST\n", 8);
constexpr quint32 Version = 1;
constexpr qint64 MaxFileBytes = 128ll * 1024 * 1024;
constexpr qint64 MaxTotalBytes = 128ll * 1024 * 1024;
constexpr qint64 MaxExpandedBytes = 256ll * 1024 * 1024;
constexpr qint64 MaxBundleBytes = 300ll * 1024 * 1024;
constexpr int MaxFiles = 4096;
constexpr int HeaderBytes = 8 + 4 + 8 + 32;

bool fail(QString *error, const QString &message) {
    if (error)
        *error = message;
    return false;
}

QString key(const QString &path) {
    return path.normalized(QString::NormalizationForm_C).toCaseFolded();
}

bool relativePath(const QString &path) {
    if (path.isEmpty() || path.size() > 2048 || path.contains('\\') || path.contains(':') ||
        path.contains(QChar(0)) || QDir::isAbsolutePath(path))
        return false;
    const auto parts = path.split('/');
    for (const auto &part : parts) {
        if (part.isEmpty() || part.toUtf8().size() > 255 || part == "." || part == ".." ||
            part.endsWith('.') || part.endsWith(' '))
            return false;
        for (auto c : part)
            if (c.unicode() < 32 || c == '<' || c == '>' || c == '"' || c == '|' || c == '?' || c == '*')
                return false;
        auto base = part.section('.', 0, 0).toUpper();
        if (base == "CON" || base == "PRN" || base == "AUX" || base == "NUL" || base == "CONIN$" ||
            base == "CONOUT$" || base == "CLOCK$" ||
            (base.size() == 4 && (base.startsWith("COM") || base.startsWith("LPT")) && base[3] >= '1' &&
             base[3] <= '9'))
            return false;
    }
    return true;
}

bool paths(const QStringList &list, QString *error) {
    QSet<QString> seen;
    for (const auto &path : list) {
        if (!relativePath(path))
            return fail(error, "Недопустимый относительный путь в проекте: " + path);
        const auto folded = key(path);
        if (seen.contains(folded))
            return fail(error, "Повторяющийся путь в проекте: " + path);
        seen.insert(folded);
    }
    for (const auto &path : list) {
        auto parent = key(path);
        while (parent.contains('/')) {
            parent = parent.left(parent.lastIndexOf('/'));
            if (seen.contains(parent))
                return fail(error, "Путь одновременно обозначает файл и папку: " + parent);
        }
    }
    return true;
}

bool references(const QJsonObject &manifest, const QStringList &files, QString *error) {
    const QSet<QString> included(files.begin(), files.end());
    auto reference = [&](const QJsonValue &value, bool emptyAllowed = false) {
        if (!value.isString())
            return false;
        const auto path = value.toString();
        return (emptyAllowed && path.isEmpty()) || (relativePath(path) && included.contains(path));
    };
    if (manifest.contains("entry") && !reference(manifest.value("entry"), true))
        return fail(error, "Основной файл проекта не включён в .robomost или содержит недопустимый путь.");
    for (const auto &name : {QString("files"), QString("assets")}) {
        if (!manifest.contains(name))
            continue;
        if (!manifest.value(name).isArray())
            return fail(error, "Неверный список файлов проекта: " + name);
        for (const auto &value : manifest.value(name).toArray()) {
            const auto object = value.toObject();
            const auto path = value.isObject()
                                  ? object.value("path").toString(object.value("file").toString())
                                  : value.toString();
            if (!reference(path))
                return fail(error, "Файл из списка проекта отсутствует в .robomost: " + path);
        }
    }
    if (manifest.contains("programs") && !manifest.value("programs").isArray())
        return fail(error, "Неверный список программ роботов.");
    for (const auto &program : manifest.value("programs").toArray()) {
        const auto row = program.toObject();
        const auto kind = row.value("kind").toString();
        const bool blocks = VisualProgram::isVisual(kind);
        const auto blockFile = row.value("blockFile");
        const auto sourceFile = row.value("file");
        const bool absentSource = sourceFile.isUndefined() || (sourceFile.isString() && sourceFile.toString().isEmpty());
        if (!blockFile.isUndefined() && (!blocks || !reference(blockFile) || VisualProgram::fileKind(blockFile.toString()) != kind))
            return fail(error, "Файл визуальной программы не включён в .robomost или содержит недопустимый путь.");
        const bool blocksWithoutSource = blocks && absentSource &&
            (row.value("blockProject").isObject() || !blockFile.isUndefined());
        if (!program.isObject() || (!blocksWithoutSource && !reference(sourceFile)))
            return fail(error, "Программа робота не включена в .robomost или содержит недопустимый путь.");
    }
    return true;
}

bool noSymlinkAncestors(const QString &path, QString *error) {
    QString current = QFileInfo(path).absoluteFilePath();
    for (int i = 0; i < 1024; ++i) {
        const QFileInfo info(current);
        if (info.isSymLink())
            return fail(error, "Символические ссылки в пути проекта не допускаются: " + current);
        const auto parent = info.dir().absolutePath();
        if (parent == current)
            return true;
        current = parent;
    }
    return fail(error, "Слишком глубокий путь проекта.");
}

bool within(const QString &root, const QString &path) {
#ifdef Q_OS_WIN
    const auto sensitivity = Qt::CaseInsensitive;
#else
    const auto sensitivity = Qt::CaseSensitive;
#endif
    return path.startsWith(root.endsWith('/') ? root : root + "/", sensitivity);
}

void append32(QByteArray &out, quint32 value) {
    for (int shift = 24; shift >= 0; shift -= 8)
        out.append(char((value >> shift) & 255));
}

void append64(QByteArray &out, quint64 value) {
    for (int shift = 56; shift >= 0; shift -= 8)
        out.append(char((value >> shift) & 255));
}

// Validate the exact expanded size before Qt allocates it when opening a
// RoboMost bundle, and decode the raw stream used by imported ZIP projects.
class Bits {
  public:
    Bits(const QByteArray &bytes, int begin, int end)
        : bytes_(bytes), bit_(quint64(begin) * 8), end_(quint64(end) * 8) {}

    unsigned read(int count) {
        if (count < 0 || count > 24 || bit_ + unsigned(count) > end_)
            throw std::runtime_error("truncated deflate");
        unsigned value = 0;
        for (int n = 0; n < count; ++n) {
            value |= ((static_cast<unsigned char>(bytes_[int(bit_ / 8)]) >> (bit_ % 8)) & 1u) << n;
            ++bit_;
        }
        return value;
    }

    void align() {
        bit_ = (bit_ + 7) & ~quint64(7);
        if (bit_ > end_)
            throw std::runtime_error("truncated padding");
    }

    const char *readBytes(unsigned count) {
        if (bit_ % 8 || bit_ + quint64(count) * 8 > end_)
            throw std::runtime_error("truncated stored block");
        const auto *out = bytes_.constData() + bit_ / 8;
        bit_ += quint64(count) * 8;
        return out;
    }

    bool atEnd() const {
        return bit_ == end_;
    }

  private:
    const QByteArray &bytes_;
    quint64 bit_, end_;
};

class Huffman {
    struct Node {
        int child[2] = {-1, -1};
        int symbol = -1;
    };

  public:
    explicit Huffman(const std::vector<int> &lengths) {
        nodes_.emplace_back();
        std::array<int, 16> counts{}, next{};
        for (int n : lengths) {
            if (n < 0 || n > 15)
                throw std::runtime_error("invalid code length");
            if (n)
                ++counts[n];
        }
        int code = 0;
        for (int bits = 1; bits <= 15; ++bits) {
            code = (code + counts[bits - 1]) << 1;
            next[bits] = code;
            if (code + counts[bits] > (1 << bits))
                throw std::runtime_error("oversubscribed huffman tree");
        }
        for (int symbol = 0; symbol < int(lengths.size()); ++symbol) {
            const int length = lengths[symbol];
            if (!length)
                continue;
            int node = 0, value = next[length]++;
            for (int bit = length - 1; bit >= 0; --bit) {
                if (nodes_[node].symbol >= 0)
                    throw std::runtime_error("overlapping huffman codes");
                const int direction = (value >> bit) & 1;
                int child = nodes_[node].child[direction];
                if (child < 0) {
                    child = int(nodes_.size());
                    nodes_[node].child[direction] = child;
                    nodes_.emplace_back();
                }
                node = child;
            }
            if (nodes_[node].symbol >= 0 || nodes_[node].child[0] >= 0 || nodes_[node].child[1] >= 0)
                throw std::runtime_error("duplicate huffman code");
            nodes_[node].symbol = symbol;
        }
    }

    int decode(Bits &bits) const {
        int node = 0;
        for (int n = 0; n <= 15; ++n) {
            if (nodes_[node].symbol >= 0)
                return nodes_[node].symbol;
            node = nodes_[node].child[bits.read(1)];
            if (node < 0)
                throw std::runtime_error("invalid huffman symbol");
        }
        throw std::runtime_error("huffman code too long");
    }

  private:
    std::vector<Node> nodes_;
};

bool decodeDeflate(const QByteArray &data, int begin, int end, quint64 expected, char *output = nullptr) {
    try {
        Bits bits(data, begin, end);
        quint64 produced = 0;
        bool final = false;
        int blocks = 0;
        static const int lengths[] = {3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
                                      31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static const int lengthBits[] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2,
                                         2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static const int distances[] = {1,    2,    3,    4,    5,    7,    9,    13,    17,    25,
                                        33,   49,   65,   97,   129,  193,  257,  385,   513,   769,
                                        1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        static const int distanceBits[] = {0, 0, 0, 0, 1, 1, 2, 2,  3,  3,  4,  4,  5,  5,  6,
                                           6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
        while (!final) {
            if (++blocks > 1000000)
                return false;
            final = bits.read(1);
            unsigned type = bits.read(2);
            if (type == 0) {
                bits.align();
                const unsigned size = bits.read(16), inverse = bits.read(16);
                if ((size ^ inverse) != 65535)
                    return false;
                const auto *bytes = bits.readBytes(size);
                if (size > expected - produced)
                    return false;
                if (output)
                    std::copy_n(bytes, size, output + produced);
                produced += size;
                continue;
            }
            if (type == 3)
                return false;
            std::vector<int> literal, distance;
            if (type == 1) {
                literal.resize(288);
                for (int i = 0; i < 288; ++i)
                    literal[i] = i <= 143 ? 8 : i <= 255 ? 9 : i <= 279 ? 7 : 8;
                distance.assign(32, 5);
            } else {
                const int lc = 257 + int(bits.read(5)), dc = 1 + int(bits.read(5)),
                          cc = 4 + int(bits.read(4));
                if (lc > 286)
                    return false;
                // RFC1951's code-length alphabet order, written separately for clarity.
                static const int codeOrder[] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                                11, 4,  12, 3, 13, 2, 14, 1, 15};
                std::vector<int> code(19);
                for (int i = 0; i < cc; ++i)
                    code[codeOrder[i]] = int(bits.read(3));
                Huffman codeTree(code);
                std::vector<int> combined;
                while (int(combined.size()) < lc + dc) {
                    int symbol = codeTree.decode(bits);
                    if (symbol <= 15)
                        combined.push_back(symbol);
                    else {
                        int value = 0, n = 0;
                        if (symbol == 16) {
                            if (combined.empty())
                                return false;
                            value = combined.back();
                            n = 3 + int(bits.read(2));
                        } else if (symbol == 17)
                            n = 3 + int(bits.read(3));
                        else if (symbol == 18)
                            n = 11 + int(bits.read(7));
                        else
                            return false;
                        if (int(combined.size()) + n > lc + dc)
                            return false;
                        combined.insert(combined.end(), std::size_t(n), value);
                    }
                }
                literal.assign(combined.begin(), combined.begin() + lc);
                distance.assign(combined.begin() + lc, combined.end());
            }
            if (literal.size() <= 256 || !literal[256])
                return false;
            Huffman litTree(literal), distTree(distance);
            for (;;) {
                int symbol = litTree.decode(bits);
                if (symbol < 256) {
                    if (produced == expected)
                        return false;
                    if (output)
                        output[produced] = char(symbol);
                    ++produced;
                } else if (symbol == 256)
                    break;
                else {
                    if (symbol < 257 || symbol > 285)
                        return false;
                    const int index = symbol - 257;
                    const unsigned size = unsigned(lengths[index]) + bits.read(lengthBits[index]);
                    const int d = distTree.decode(bits);
                    if (d < 0 || d > 29)
                        return false;
                    const unsigned offset = unsigned(distances[d]) + bits.read(distanceBits[d]);
                    if (!offset || offset > produced || size > expected - produced)
                        return false;
                    if (output) {
                        // The source may overlap the destination for a repeated byte sequence.
                        for (unsigned i = 0; i < size; ++i)
                            output[produced + i] = output[produced + i - offset];
                    }
                    produced += size;
                }
            }
        }
        bits.align();
        return produced == expected && bits.atEnd();
    } catch (const std::exception &) {
        return false;
    }
}

bool boundedDeflate(const QByteArray &data, quint64 expected) {
    if (data.size() < 10)
        return false;
    const unsigned cmf = static_cast<unsigned char>(data[4]), flg = static_cast<unsigned char>(data[5]);
    if ((cmf & 15) != 8 || (cmf >> 4) > 7 || ((cmf << 8) | flg) % 31 || (flg & 32))
        return false;
    return decodeDeflate(data, 6, int(data.size()) - 4, expected);
}

struct Entry {
    QString path;
    QByteArray bytes;
};
} // namespace

QByteArray ProjectBundle::inflateRawProject(const QByteArray &deflate, int expandedSize) {
    constexpr int maxImportedProjectBytes = 2 * 1024 * 1024;
    if (deflate.isEmpty() || deflate.size() > maxImportedProjectBytes ||
        expandedSize <= 0 || expandedSize > maxImportedProjectBytes)
        return {};
    QByteArray result(expandedSize, Qt::Uninitialized);
    if (!decodeDeflate(deflate, 0, int(deflate.size()), quint64(expandedSize), result.data()))
        return {};
    return result;
}

bool ProjectBundle::isBundle(const QString &path) {
    QFile file(path);
    return path.endsWith(".robomost", Qt::CaseInsensitive) && file.open(QIODevice::ReadOnly) &&
           file.read(Magic.size()) == Magic;
}

bool ProjectBundle::save(const QString &bundlePath, const QJsonObject &manifest, const QString &projectDir,
                         const QStringList &relativeFiles, QString *error) {
    if (error)
        error->clear();
    if (!bundlePath.endsWith(".robomost", Qt::CaseInsensitive))
        return fail(error, "Это не файл проекта .robomost.");
    if (relativeFiles.size() > MaxFiles)
        return fail(error, "В одном проекте допускается не более 4096 файлов.");
    if (!paths(relativeFiles, error) || !references(manifest, relativeFiles, error))
        return false;
    if (!noSymlinkAncestors(projectDir, error))
        return false;
    const QFileInfo rootInfo(projectDir);
    const auto root = rootInfo.canonicalFilePath();
    if (root.isEmpty() || !rootInfo.isDir())
        return fail(error, "Рабочая папка проекта не найдена.");
    QJsonArray entries;
    qint64 total = 0;
    auto sorted = relativeFiles;
    std::sort(sorted.begin(), sorted.end());
    const auto output = QDir::cleanPath(QFileInfo(bundlePath).absoluteFilePath());
    for (const auto &path : sorted) {
        const auto full = QDir(root).filePath(path);
        if (!noSymlinkAncestors(full, error))
            return false;
        const QFileInfo info(full);
        if (!info.isFile() || !within(root, info.canonicalFilePath()))
            return fail(error, "Файл находится вне рабочей папки или недоступен: " + path);
        if (key(QDir::cleanPath(info.absoluteFilePath())) == key(output))
            return fail(error, "Файл .robomost не может содержать сам себя.");
        if (info.size() > MaxFileBytes || info.size() > MaxTotalBytes - total)
            return fail(error, "Размер файлов проекта превышает 128 МиБ.");
        QFile file(full);
        if (!file.open(QIODevice::ReadOnly))
            return fail(error, "Не удалось прочитать " + path + ": " + file.errorString());
        auto bytes = file.read(MaxFileBytes + 1);
        if (file.error() != QFile::NoError || !file.atEnd())
            return fail(error, "Не удалось полностью прочитать файл: " + path);
        if (bytes.size() > MaxFileBytes || bytes.size() > MaxTotalBytes - total)
            return fail(error, "Размер файлов проекта превышает 128 МиБ.");
        total += bytes.size();
        entries.append(QJsonObject{
            {"path", path},
            {"size", double(bytes.size())},
            {"sha256",
             QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())},
            {"data", QString::fromLatin1(bytes.toBase64())}});
    }
    const auto raw = QJsonDocument(QJsonObject{{"format", "robomost-project-bundle"},
                                               {"version", 1},
                                               {"project", manifest},
                                               {"entries", entries}})
                         .toJson(QJsonDocument::Compact);
    if (raw.size() > MaxExpandedBytes)
        return fail(error, "Описание проекта превышает 256 МиБ.");
    const auto compressed = qCompress(raw, 9);
    if (compressed.isEmpty())
        return fail(error, "Не удалось сжать проект.");
    QByteArray header = Magic;
    append32(header, Version);
    append64(header, quint64(raw.size()));
    header += QCryptographicHash::hash(raw, QCryptographicHash::Sha256);
    QSaveFile out(bundlePath);
    if (!out.open(QIODevice::WriteOnly) || out.write(header) != header.size() ||
        out.write(compressed) != compressed.size() || !out.commit())
        return fail(error, "Не удалось сохранить .robomost: " + out.errorString());
    return true;
}

bool ProjectBundle::open(const QString &bundlePath, const QString &destinationDir, QJsonObject *manifest,
                         QString *error) {
    if (error)
        error->clear();
    if (!bundlePath.endsWith(".robomost", Qt::CaseInsensitive))
        return fail(error, "Это не файл проекта .robomost.");
    QFile file(bundlePath);
    if (!file.open(QIODevice::ReadOnly))
        return fail(error, "Не удалось открыть .robomost: " + file.errorString());
    if (file.size() < HeaderBytes + 10 || file.size() > MaxBundleBytes)
        return fail(error, "Недопустимый размер файла .robomost.");
    const auto header = file.read(HeaderBytes);
    if (header.left(Magic.size()) != Magic)
        return fail(error, "Это не файл проекта .robomost.");
    const auto version = qFromBigEndian<quint32>(reinterpret_cast<const uchar *>(header.constData() + 8));
    if (version != Version)
        return fail(error, "Эта версия .robomost пока не поддерживается.");
    const auto expanded = qFromBigEndian<quint64>(reinterpret_cast<const uchar *>(header.constData() + 12));
    if (!expanded || expanded > quint64(MaxExpandedBytes))
        return fail(error, "Распакованный проект превышает 256 МиБ.");
    const auto compressed = file.read(MaxBundleBytes + 1);
    if (file.error() != QFile::NoError || !file.atEnd() || compressed.size() > MaxBundleBytes ||
        compressed.size() < 10)
        return fail(error, "Файл .robomost обрезан.");
    const auto hinted = qFromBigEndian<quint32>(reinterpret_cast<const uchar *>(compressed.constData()));
    if (hinted != expanded || !boundedDeflate(compressed, expanded))
        return fail(error, "Повреждено сжатое содержимое или превышен размер проекта.");
    const auto raw = qUncompress(compressed);
    if (quint64(raw.size()) != expanded ||
        QCryptographicHash::hash(raw, QCryptographicHash::Sha256) != header.mid(20, 32))
        return fail(error, "Проверка целостности .robomost не пройдена.");
    QJsonParseError parse;
    const auto document = QJsonDocument::fromJson(raw, &parse);
    const auto object = document.object();
    if (parse.error != QJsonParseError::NoError || !document.isObject() ||
        object.value("format").toString() != "robomost-project-bundle" ||
        object.value("version").toInt() != 1 ||
        !object.value("project").isObject() || !object.value("entries").isArray())
        return fail(error, "Неверное описание проекта внутри .robomost.");
    const auto values = object.value("entries").toArray();
    if (values.size() > MaxFiles)
        return fail(error, "В проекте слишком много файлов.");
    QStringList names;
    std::vector<Entry> entries;
    qint64 total = 0;
    entries.reserve(std::size_t(values.size()));
    for (const auto &value : values) {
        if (!value.isObject())
            return fail(error, "Неверная запись файла в .robomost.");
        const auto entry = value.toObject();
        const auto path = entry.value("path").toString();
        const auto size = entry.value("size");
        if (!size.isDouble() || size.toDouble() < 0 || size.toDouble() > MaxFileBytes ||
            std::floor(size.toDouble()) != size.toDouble())
            return fail(error, "Неверный размер файла в .robomost.");
        const qint64 length = qint64(size.toDouble());
        if (length > MaxTotalBytes - total)
            return fail(error, "Размер файлов проекта превышает 128 МиБ.");
        const auto encoded = entry.value("data").toString().toLatin1();
        if (!entry.value("data").isString() || encoded.size() != ((length + 2) / 3) * 4)
            return fail(error, "Неверные данные файла в .robomost: " + path);
        const auto bytes = QByteArray::fromBase64(encoded);
        if (bytes.size() != length || bytes.toBase64() != encoded)
            return fail(error, "Повреждено содержимое файла: " + path);
        const auto digest = entry.value("sha256").toString().toLatin1();
        if (digest.size() != 64 ||
            QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex() != digest)
            return fail(error, "Не совпадает контрольная сумма файла: " + path);
        names.append(path);
        entries.push_back({path, bytes});
        total += length;
    }
    const auto project = object.value("project").toObject();
    if (!paths(names, error) || !references(project, names, error))
        return false;
    const auto destination = QDir::cleanPath(QFileInfo(destinationDir).absoluteFilePath());
    if (destination.isEmpty() || destination == QDir::rootPath())
        return fail(error, "Нельзя распаковать проект в корневую папку.");
    if (!noSymlinkAncestors(destination, error))
        return false;
    QFileInfo destInfo(destination);
    if (destInfo.exists() && (!destInfo.isDir() || !QDir(destination)
                                                        .entryList(QDir::AllEntries | QDir::NoDotAndDotDot |
                                                                   QDir::Hidden | QDir::System)
                                                        .isEmpty()))
        return fail(error, "Для открытия .robomost нужна новая или пустая рабочая папка.");
    const auto parent = QFileInfo(destination).dir().absolutePath();
    if (!QDir().mkpath(parent) || !noSymlinkAncestors(parent, error))
        return fail(error, "Не удалось создать рабочую папку проекта.");
    QTemporaryDir staging(QDir(parent).filePath(".robomost-stage-XXXXXX"));
    if (!staging.isValid())
        return fail(error, "Не удалось создать временную папку проекта.");
    for (const auto &entry : entries) {
        const auto path = QDir(staging.path()).filePath(entry.path);
        if (!QDir().mkpath(QFileInfo(path).dir().absolutePath()))
            return fail(error, "Не удалось создать папку для " + entry.path);
        QSaveFile out(path);
        if (!out.open(QIODevice::WriteOnly) || out.write(entry.bytes) != entry.bytes.size() || !out.commit())
            return fail(error, "Не удалось распаковать " + entry.path + ": " + out.errorString());
    }
    // No destination file is written before the complete archive is validated.
    if (!noSymlinkAncestors(destination, error))
        return false;
    const bool existed = QFileInfo::exists(destination);
    if (existed && !QDir().rmdir(destination))
        return fail(error, "Рабочая папка изменилась во время открытия проекта.");
    if (!QDir().rename(staging.path(), destination)) {
        if (existed)
            QDir().mkpath(destination);
        return fail(error, "Не удалось завершить открытие .robomost.");
    }
    staging.setAutoRemove(false);
    if (manifest)
        *manifest = project;
    return true;
}
} // namespace studio
