#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QObject>
#include <QString>

class QProcess;
class QTimer;

namespace studio {

// One asynchronous desktop speaker. All volume changes are applied to samples,
// never to the user's system mixer. No Qt Multimedia installation is required.
class DesktopSound final : public QObject {
  public:
    explicit DesktopSound(QObject *parent = nullptr);
    ~DesktopSound() override;

    void playTone(int frequency, int milliseconds, int volume = 50);
    bool playFile(const QString &path, int volume = 50);
    void stop();
    bool isPlaying() const;
    QString lastError() const;

    // Pure conversion helpers also allow software checks without audio devices.
    // WAV input: uncompressed PCM, mono/stereo, 8/16 bit. RSF/RSO input: EV3 raw
    // unsigned 8-bit PCM (0x0100) or the EV3 IMA ADPCM variant (0x0101).
    static QByteArray toneWave(int frequency, int milliseconds, int volume = 50);
    static QByteArray fileWave(const QByteArray &data, int volume = 100, QString *error = nullptr);
    static int waveDurationMs(const QByteArray &wave);

  private:
    bool startWave(QByteArray wave);

    QByteArray m_wave;
    QString m_error;
    QProcess *m_process = nullptr;
    QTimer *m_finished = nullptr;
    QElapsedTimer m_elapsed;
    int m_duration = 0;
    bool m_playing = false;
};

} // namespace studio
