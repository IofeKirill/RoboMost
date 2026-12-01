#include "ui/DesktopSound.h"

#include <QCoreApplication>
#include <QDebug>
#include <QtEndian>
#include <algorithm>
#include <cmath>

namespace {
int checks = 0;

void check(bool yes, const char *text) {
    ++checks;
    if (!yes)
        qFatal("Desktop sound check failed: %s", text);
}

quint32 number(const QByteArray &data, int offset) {
    return qFromLittleEndian<quint32>(reinterpret_cast<const uchar *>(data.constData() + offset));
}

qint16 sample(const QByteArray &data, int index) {
    return qint16(
        qFromLittleEndian<quint16>(reinterpret_cast<const uchar *>(data.constData() + 44 + index * 2)));
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    using studio::DesktopSound;
    const auto tone = DesktopSound::toneWave(440, 1000, 100);
    check(tone.startsWith("RIFF") && tone.mid(8, 8) == "WAVEfmt " && tone.mid(36, 4) == "data",
          "synthesized output is a complete standard PCM WAV");
    check(number(tone, 4) + 8 == quint32(tone.size()) && number(tone, 40) == 44100 * 2,
          "RIFF and PCM lengths match requested real duration");
    check(DesktopSound::waveDurationMs(tone) == 1000, "tone duration is in milliseconds");
    int crossings = 0, peak = 0;
    for (int i = 1; i < 44100; ++i) {
        crossings += sample(tone, i - 1) <= 0 && sample(tone, i) > 0;
        peak = std::max(peak, std::abs(int(sample(tone, i))));
    }
    check(crossings >= 439 && crossings <= 441 && peak > 15000 && peak <= 16000,
          "tone PCM contains requested 440Hz signal without clipping");
    check(sample(tone, 0) == 0 && sample(tone, 44099) == 0,
          "short amplitude ramps avoid clicks at the beginning and end");
    const auto muted = DesktopSound::toneWave(440, 100, 0);
    bool silent = true;
    for (int i = 44; i < muted.size(); ++i)
        silent = silent && muted[i] == 0;
    check(silent && DesktopSound::waveDurationMs(muted) == 100, "zero volume keeps duration with silent PCM");
    check(DesktopSound::toneWave(440, 0, 100).isEmpty(), "zero duration does not allocate an audio clip");

    QString error;
    const auto quiet = DesktopSound::fileWave(tone, 25, &error);
    check(error.isEmpty() && quiet.size() == tone.size(),
          "PCM volume conversion preserves format and length");
    int quietPeak = 0;
    for (int i = 0; i < 44100; ++i)
        quietPeak = std::max(quietPeak, std::abs(int(sample(quiet, i))));
    check(quietPeak >= 3990 && quietPeak <= 4000,
          "file volume is applied to samples rather than system volume");

    auto chunks = tone.left(12);
    chunks.append("JUNK", 4);
    chunks.append(QByteArray::fromHex("03000000"));
    chunks.append("abc", 3);
    chunks.append(char(0));
    chunks.append(tone.mid(12));
    qToLittleEndian<quint32>(quint32(chunks.size() - 8), reinterpret_cast<uchar *>(chunks.data() + 4));
    check(DesktopSound::fileWave(chunks, 100, &error) == tone,
          "WAV decoder skips unknown and odd-sized padded chunks");
    auto truncated = tone.left(tone.size() - 2);
    check(DesktopSound::fileWave(truncated, 100, &error).isEmpty() && !error.isEmpty(),
          "truncated WAV is rejected before native audio playback");
    auto badRate = tone;
    qToLittleEndian<quint32>(0, reinterpret_cast<uchar *>(badRate.data() + 24));
    check(DesktopSound::fileWave(badRate, 100, &error).isEmpty() && !error.isEmpty(),
          "invalid PCM clock is rejected without division by zero");
    auto compressed = tone;
    qToLittleEndian<quint16>(3, reinterpret_cast<uchar *>(compressed.data() + 20));
    check(DesktopSound::fileWave(compressed, 100, &error).isEmpty() && !error.isEmpty(),
          "unsupported float/compressed WAV is not falsely accepted as PCM");

    const auto rsf = QByteArray::fromHex("010000041f4000000080ff40");
    const auto raw = DesktopSound::fileWave(rsf, 100, &error);
    check(error.isEmpty() && raw.mid(44, 4) == QByteArray::fromHex("0080ff40"),
          "raw RSF big-endian header and unsigned 8-bit samples decode correctly");
    check(number(raw, 24) == 8000 && number(raw, 40) == 4 && DesktopSound::waveDurationMs(raw) == 1,
          "RSF sample rate and original byte count remain exact");
    const auto half = DesktopSound::fileWave(rsf, 50, &error);
    check(half.mid(44, 4) == QByteArray::fromHex("4080bf60"),
          "unsigned PCM volume scaling is centered on 128");
    const auto adpcm = DesktopSound::fileWave(QByteArray::fromHex("010100021f400000001f"), 100, &error);
    check(error.isEmpty() && adpcm.mid(44, 4) == QByteArray::fromHex("858a9955"),
          "EV3 ADPCM predictor and high-nibble-first order match brick decoder");
    auto odd = DesktopSound::fileWave(QByteArray::fromHex("010000011f40000080"), 100, &error);
    check(odd.size() == 46 && number(odd, 40) == 1 && number(odd, 4) == 38,
          "odd mono 8-bit data gets RIFF padding outside the audio samples");
    check(DesktopSound::fileWave(QByteArray::fromHex("010000081f40000000"), 100, &error).isEmpty(),
          "RSF length cannot read beyond the supplied data");
    check(DesktopSound::fileWave(QByteArray(), 100, &error).isEmpty() && !error.isEmpty(),
          "empty file reports a readable decode error");
    check(DesktopSound::waveDurationMs(QByteArray("RIFF")) == 0,
          "invalid playback header has no invented duration");

    DesktopSound speaker;
    check(!speaker.isPlaying(), "speaker starts idle without accessing an audio device");
    check(!speaker.playFile("/this-file-does-not-exist-ev3-audio.wav") && !speaker.lastError().isEmpty() &&
              !speaker.isPlaying(),
          "missing sound file produces a useful error and leaves speaker stopped");
    speaker.stop();
    qInfo() << checks << "desktop sound checks passed (no audio device used)";
}
