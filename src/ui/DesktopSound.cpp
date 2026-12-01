#include "DesktopSound.h"

#include <QFile>
#include <QProcess>
#include <QStandardPaths>
#include <QTimer>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#endif

namespace studio {
namespace {
constexpr int MaxFileBytes = 32 * 1024 * 1024;
constexpr double Pi = 3.14159265358979323846;

void append16(QByteArray &out, quint16 value) {
    out.append(char(value & 255));
    out.append(char((value >> 8) & 255));
}

void append32(QByteArray &out, quint32 value) {
    append16(out, quint16(value & 65535));
    append16(out, quint16(value >> 16));
}

quint16 le16(const QByteArray &data, int offset) {
    return qFromLittleEndian<quint16>(reinterpret_cast<const uchar *>(data.constData() + offset));
}

quint32 le32(const QByteArray &data, int offset) {
    return qFromLittleEndian<quint32>(reinterpret_cast<const uchar *>(data.constData() + offset));
}

quint16 be16(const QByteArray &data, int offset) {
    return qFromBigEndian<quint16>(reinterpret_cast<const uchar *>(data.constData() + offset));
}

QByteArray failure(QString *error, const QString &message) {
    if (error)
        *error = message;
    return {};
}

QByteArray waveFile(const QByteArray &pcm, int sampleRate, int channels, int bits) {
    const int block = channels * bits / 8;
    QByteArray out;
    out.reserve(44 + pcm.size() + (pcm.size() & 1));
    out.append("RIFF", 4);
    append32(out, 36u + quint32(pcm.size()) + quint32(pcm.size() & 1));
    out.append("WAVEfmt ", 8);
    append32(out, 16);
    append16(out, 1);
    append16(out, quint16(channels));
    append32(out, quint32(sampleRate));
    append32(out, quint32(sampleRate * block));
    append16(out, quint16(block));
    append16(out, quint16(bits));
    out.append("data", 4);
    append32(out, quint32(pcm.size()));
    out.append(pcm);
    if (pcm.size() & 1)
        out.append(char(0));
    return out;
}

void scaleVolume(QByteArray &pcm, int bits, int requestedVolume) {
    const int volume = std::clamp(requestedVolume, 0, 100);
    if (volume == 100)
        return;
    if (bits == 8) {
        for (int i = 0; i < pcm.size(); ++i) {
            const int sample = uchar(pcm[i]) - 128;
            pcm[i] = char(128 + sample * volume / 100);
        }
    } else {
        for (int i = 0; i + 1 < pcm.size(); i += 2) {
            const qint16 sample = qint16(le16(pcm, i));
            const qint16 scaled = qint16(int(sample) * volume / 100);
            qToLittleEndian<quint16>(quint16(scaled), reinterpret_cast<uchar *>(pcm.data() + i));
        }
    }
}

QByteArray decodeWave(const QByteArray &data, int volume, QString *error) {
    if (data.size() < 12 || data.mid(0, 4) != "RIFF" || data.mid(8, 4) != "WAVE")
        return failure(error, "Файл не содержит WAV RIFF.");
    const quint64 riffEnd = quint64(le32(data, 4)) + 8;
    if (riffEnd < 12 || riffEnd > quint64(data.size()))
        return failure(error, "Обрезанный WAV RIFF.");
    int rate = 0, channels = 0, bits = 0, block = 0;
    QByteArray pcm;
    bool haveFormat = false, haveData = false;
    for (quint64 pos = 12; pos + 8 <= riffEnd;) {
        const int offset = int(pos);
        const quint32 size = le32(data, offset + 4);
        const quint64 end = pos + 8 + quint64(size);
        if (end > riffEnd)
            return failure(error, "Обрезанный блок WAV.");
        const QByteArray tag = data.mid(offset, 4);
        if (tag == "fmt ") {
            if (size < 16 || le16(data, offset + 8) != 1)
                return failure(error, "Поддерживается несжатый PCM WAV.");
            channels = le16(data, offset + 10);
            const quint32 frequency = le32(data, offset + 12);
            block = le16(data, offset + 20);
            bits = le16(data, offset + 22);
            if ((channels != 1 && channels != 2) || (bits != 8 && bits != 16) || frequency < 1000 ||
                frequency > 192000 || block != channels * bits / 8 ||
                le32(data, offset + 16) != frequency * quint32(block))
                return failure(error, "WAV должен содержать PCM 8/16 бит, моно или стерео.");
            rate = int(frequency);
            haveFormat = true;
        } else if (tag == "data") {
            pcm.append(data.constData() + offset + 8, int(size));
            haveData = true;
        }
        pos = end + (size & 1);
    }
    if (!haveFormat || !haveData || pcm.isEmpty() || pcm.size() % block != 0)
        return failure(error, "В WAV нет полных звуковых отсчётов.");
    scaleVolume(pcm, bits, volume);
    return waveFile(pcm, rate, channels, bits);
}

QByteArray decodeRsf(const QByteArray &data, int volume, QString *error) {
    if (data.size() < 8)
        return failure(error, "Файл звука короче заголовка RSF.");
    const int format = be16(data, 0), size = be16(data, 2), rate = be16(data, 4);
    if (format != 0x0100 && format != 0x0101)
        return failure(error, "Поддерживаются WAV и EV3 RSF/RSO (PCM или ADPCM).");
    if (size <= 0 || size > data.size() - 8 || rate < 1000 || rate > 48000)
        return failure(error, "Неверная длина или частота RSF.");
    QByteArray pcm;
    if (format == 0x0100)
        pcm = data.mid(8, size);
    else {
        // EV3's unsigned 8-bit IMA variant, matching the firmware and vendored
        // c4ev3 decoder: initial predictor 127/index 20, high nibble first.
        static const int steps[] = {
            7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,   21,    23,
            25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,   73,    80,
            88,    97,    107,   118,   130,   143,   157,   173,   190,   209,   230,  253,   279,
            307,   337,   371,   408,   449,   494,   544,   598,   658,   724,   796,  876,   963,
            1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,  2272,  2499,  2749, 3024,  3327,
            3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,  9493, 10442, 11487,
            12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};
        static const int shifts[] = {-1, -1, -1, -1, 2, 4, 6, 8};
        int predictor = 127, index = 20;
        pcm.reserve(size * 2);
        for (int i = 0; i < size; ++i)
            for (int shift : {4, 0}) {
                const int nibble = (uchar(data[8 + i]) >> shift) & 15;
                const int step = steps[index], code = nibble & 7;
                const int change = (step >> 3) + ((code & 4) ? step : 0) + ((code & 2) ? step >> 1 : 0) +
                                   ((code & 1) ? step >> 2 : 0);
                predictor = std::clamp(predictor + ((nibble & 8) ? -change : change), 0, 255);
                index = std::clamp(index + shifts[code], 0, 88);
                pcm.append(char(predictor));
            }
    }
    scaleVolume(pcm, 8, volume);
    return waveFile(pcm, rate, 1, 8);
}
} // namespace

DesktopSound::DesktopSound(QObject *parent) : QObject(parent), m_finished(new QTimer(this)) {
    m_finished->setSingleShot(true);
    connect(m_finished, &QTimer::timeout, this, [this] { stop(); });
}

DesktopSound::~DesktopSound() {
    stop();
}

QByteArray DesktopSound::toneWave(int frequency, int milliseconds, int volume) {
    frequency = std::clamp(frequency, 0, 20000);
    milliseconds = std::clamp(milliseconds, 0, 60000);
    volume = std::clamp(volume, 0, 100);
    if (milliseconds == 0)
        return {};
    constexpr int rate = 44100;
    const int samples = int(qint64(rate) * milliseconds / 1000);
    QByteArray pcm;
    pcm.reserve(samples * 2);
    const double amplitude = 16000.0 * volume / 100.0;
    const int fade = std::min(rate / 200, samples / 2);
    for (int i = 0; i < samples; ++i) {
        const double edge =
            fade == 0 ? 1.0 : std::min({1.0, double(i) / fade, double(samples - 1 - i) / fade});
        const qint16 sample = qint16(std::lround(std::sin(2 * Pi * frequency * i / rate) * amplitude * edge));
        append16(pcm, quint16(sample));
    }
    return waveFile(pcm, rate, 1, 16);
}

QByteArray DesktopSound::fileWave(const QByteArray &data, int volume, QString *error) {
    if (error)
        error->clear();
    if (data.size() > MaxFileBytes)
        return failure(error, "Файл звука больше 32 МБ.");
    return data.startsWith("RIFF") ? decodeWave(data, volume, error) : decodeRsf(data, volume, error);
}

int DesktopSound::waveDurationMs(const QByteArray &wave) {
    if (wave.size() < 44 || wave.mid(0, 4) != "RIFF" || wave.mid(8, 4) != "WAVE" || wave.mid(36, 4) != "data")
        return 0;
    const quint32 rate = le32(wave, 28), bytes = le32(wave, 40);
    if (!rate || quint64(bytes) + 44 > quint64(wave.size()))
        return 0;
    return int(std::min<quint64>((quint64(bytes) * 1000 + rate - 1) / rate,
                                 quint64(std::numeric_limits<int>::max())));
}

void DesktopSound::playTone(int frequency, int milliseconds, int volume) {
    if (milliseconds <= 0) {
        stop();
        m_error.clear();
        return;
    }
    startWave(toneWave(frequency, milliseconds, volume));
}

bool DesktopSound::playFile(const QString &path, int volume) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        m_error = file.errorString();
        stop();
        return false;
    }
    if (file.size() > MaxFileBytes) {
        m_error = "Файл звука больше 32 МБ.";
        stop();
        return false;
    }
    const auto wave = fileWave(file.readAll(), volume, &m_error);
    if (wave.isEmpty()) {
        stop();
        return false;
    }
    return startWave(wave);
}

bool DesktopSound::startWave(QByteArray wave) {
    stop();
    m_error.clear();
    m_duration = waveDurationMs(wave);
    if (m_duration <= 0) {
        m_error = "Пустой звуковой файл.";
        return false;
    }
    m_wave = std::move(wave);
#ifdef Q_OS_WIN
    if (!PlaySoundW(reinterpret_cast<LPCWSTR>(m_wave.constData()), nullptr,
                    SND_MEMORY | SND_ASYNC | SND_NODEFAULT)) {
        m_wave.clear();
        m_error = "Windows не удалось воспроизвести звук.";
        return false;
    }
#else
    const QString player = QStandardPaths::findExecutable("aplay");
    if (player.isEmpty()) {
        m_wave.clear();
        m_error = "Для звука в Linux установи ALSA aplay.";
        return false;
    }
    auto *process = new QProcess(this);
    m_process = process;
    process->setStandardOutputFile(QProcess::nullDevice());
    process->setStandardErrorFile(QProcess::nullDevice());
    connect(process, &QProcess::started, this, [this, process] {
        if (m_process == process) {
            process->write(m_wave);
            process->closeWriteChannel();
        }
    });
    connect(process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            [this, process](int code, QProcess::ExitStatus status) {
                if (m_process == process) {
                    m_process = nullptr;
                    m_playing = false;
                    m_finished->stop();
                    m_wave.clear();
                    if (code != 0 || status != QProcess::NormalExit)
                        m_error = "ALSA не удалось воспроизвести звук.";
                }
                process->deleteLater();
            });
    connect(process, &QProcess::errorOccurred, this, [this, process](QProcess::ProcessError error) {
        if (m_process == process) {
            m_error = process->errorString();
            m_playing = false;
            if (error == QProcess::FailedToStart) {
                m_process = nullptr;
                m_finished->stop();
                m_wave.clear();
                process->deleteLater();
            }
        }
    });
    process->start(player, {"-q", "-"});
#endif
    m_playing = true;
    m_elapsed.start();
    m_finished->start(m_duration + 100);
    return true;
}

void DesktopSound::stop() {
    m_finished->stop();
#ifdef Q_OS_WIN
    if (m_playing)
        PlaySoundW(nullptr, nullptr, 0);
#else
    if (m_process) {
        auto *process = m_process;
        m_process = nullptr;
        process->disconnect(this);
        process->kill();
        process->waitForFinished(100);
        delete process;
    }
#endif
    m_playing = false;
    m_wave.clear();
}

bool DesktopSound::isPlaying() const {
    return m_playing && m_elapsed.isValid() && m_elapsed.elapsed() < m_duration;
}

QString DesktopSound::lastError() const {
    return m_error;
}

} // namespace studio
