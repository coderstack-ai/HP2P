#ifndef HP2P_CALL_ENGINE_H_
#define HP2P_CALL_ENGINE_H_

#include <QAudioDevice>
#include <QAudioFormat>
#include <QByteArray>
#include <QCamera>
#include <QImage>
#include <QMediaCaptureSession>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QVideoSink>

class QAudioSink;
class QAudioSource;
class QIODevice;

class CallEngine : public QObject {
  Q_OBJECT

public:
  static constexpr int kSampleRate = 16000;
  static constexpr int kAudioKind = 1;
  static constexpr int kVideoKind = 2;

  explicit CallEngine(QObject *parent = nullptr);
  ~CallEngine() override;

  bool start(const QString &peer_id, bool video, const QString &audio_in,
             const QString &audio_out, const QString &video_in);
  void stop();
  void pushRemoteAudio(const QByteArray &pcm);

signals:
  void localJpeg(const QByteArray &jpeg);
  void failed(const QString &error);

private:
  QAudioFormat pcmFormat() const;
  QByteArray toPcm16(const QByteArray &input, const QAudioFormat &format) const;
  void startAudio();
  void startVideo();
  void onMicReady();
  void onVideoFrame();
  void grabDesktop();
  void sendJpeg(const QImage &image);
  QAudioDevice findAudioInput() const;
  QAudioDevice findAudioOutput() const;

  QString peer_id_;
  QString audio_in_;
  QString audio_out_;
  QString video_in_;
  bool video_ = false;
  bool started_ = false;
  QAudioSource *audio_source_ = nullptr;
  QAudioSink *audio_sink_ = nullptr;
  QIODevice *mic_io_ = nullptr;
  QIODevice *play_io_ = nullptr;
  QAudioFormat mic_format_;
  QByteArray play_buffer_;
  QCamera *camera_ = nullptr;
  QMediaCaptureSession capture_;
  QVideoSink video_sink_;
  QTimer desktop_timer_;
  qint64 last_video_ms_ = 0;
};

#endif
