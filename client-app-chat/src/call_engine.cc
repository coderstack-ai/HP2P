#include "call_engine.h"

#include "client-app-chat-core-export.h"

#include <QAudioDevice>
#include <QAudioSink>
#include <QAudioSource>
#include <QBuffer>
#include <QCameraDevice>
#include <QDateTime>
#include <QGuiApplication>
#include <QImage>
#include <QMediaDevices>
#include <QPixmap>
#include <QScreen>
#include <QVideoFrame>

namespace {

QByteArray ResampleTo16kMono(const QByteArray &input, const QAudioFormat &format) {
  if (input.isEmpty() || format.sampleRate() <= 0 || format.channelCount() <= 0) {
    return {};
  }
  const int channels = format.channelCount();
  const int src_rate = format.sampleRate();
  QByteArray mono;
  if (format.sampleFormat() == QAudioFormat::Int16) {
    const auto *samples = reinterpret_cast<const qint16 *>(input.constData());
    const int frames = input.size() / (static_cast<int>(sizeof(qint16)) * channels);
    mono.resize(frames * static_cast<int>(sizeof(qint16)));
    auto *out = reinterpret_cast<qint16 *>(mono.data());
    for (int i = 0; i < frames; ++i) {
      int sum = 0;
      for (int c = 0; c < channels; ++c) {
        sum += samples[i * channels + c];
      }
      out[i] = static_cast<qint16>(sum / channels);
    }
  } else if (format.sampleFormat() == QAudioFormat::Float) {
    const auto *samples = reinterpret_cast<const float *>(input.constData());
    const int frames = input.size() / (static_cast<int>(sizeof(float)) * channels);
    mono.resize(frames * static_cast<int>(sizeof(qint16)));
    auto *out = reinterpret_cast<qint16 *>(mono.data());
    for (int i = 0; i < frames; ++i) {
      float sum = 0;
      for (int c = 0; c < channels; ++c) {
        sum += samples[i * channels + c];
      }
      const float value = qBound(-1.0f, sum / channels, 1.0f);
      out[i] = static_cast<qint16>(value * 32767.0f);
    }
  } else {
    return {};
  }

  if (src_rate == CallEngine::kSampleRate) {
    return mono;
  }
  const auto *src = reinterpret_cast<const qint16 *>(mono.constData());
  const int src_frames = mono.size() / static_cast<int>(sizeof(qint16));
  const int dst_frames =
      qMax(1, src_frames * CallEngine::kSampleRate / src_rate);
  QByteArray out_bytes(dst_frames * static_cast<int>(sizeof(qint16)), 0);
  auto *dst = reinterpret_cast<qint16 *>(out_bytes.data());
  for (int i = 0; i < dst_frames; ++i) {
    const int src_index = i * src_rate / CallEngine::kSampleRate;
    dst[i] = src[qMin(src_index, src_frames - 1)];
  }
  return out_bytes;
}

} // namespace

CallEngine::CallEngine(QObject *parent) : QObject(parent) {
  desktop_timer_.setInterval(80);
  connect(&desktop_timer_, &QTimer::timeout, this, &CallEngine::grabDesktop);
  connect(&video_sink_, &QVideoSink::videoFrameChanged, this,
          &CallEngine::onVideoFrame);
}

CallEngine::~CallEngine() { stop(); }

QAudioFormat CallEngine::pcmFormat() const {
  QAudioFormat format;
  format.setSampleRate(kSampleRate);
  format.setChannelCount(1);
  format.setSampleFormat(QAudioFormat::Int16);
  return format;
}

QByteArray CallEngine::toPcm16(const QByteArray &input,
                              const QAudioFormat &format) const {
  return ResampleTo16kMono(input, format);
}

QAudioDevice CallEngine::findAudioInput() const {
  const auto devices = QMediaDevices::audioInputs();
  if (!audio_in_.isEmpty() && !audio_in_.startsWith(QLatin1String("loopback:"))) {
    for (const auto &device : devices) {
      if (QString::fromUtf8(device.id()) == audio_in_) {
        return device;
      }
    }
  }
  return QMediaDevices::defaultAudioInput();
}

QAudioDevice CallEngine::findAudioOutput() const {
  const auto devices = QMediaDevices::audioOutputs();
  if (!audio_out_.isEmpty()) {
    for (const auto &device : devices) {
      if (QString::fromUtf8(device.id()) == audio_out_) {
        return device;
      }
    }
  }
  return QMediaDevices::defaultAudioOutput();
}

bool CallEngine::start(const QString &peer_id, bool video,
                       const QString &audio_in, const QString &audio_out,
                       const QString &video_in) {
  stop();
  peer_id_ = peer_id;
  video_ = video;
  audio_in_ = audio_in;
  audio_out_ = audio_out;
  video_in_ = video_in;
  startAudio();
  if (!started_) {
    return false;
  }
  if (video_) {
    startVideo();
  }
  return started_;
}

void CallEngine::stop() {
  desktop_timer_.stop();
  if (camera_ != nullptr) {
    camera_->stop();
    capture_.setCamera(nullptr);
    camera_->deleteLater();
    camera_ = nullptr;
  }
  if (audio_source_ != nullptr) {
    audio_source_->stop();
    audio_source_->deleteLater();
    audio_source_ = nullptr;
  }
  mic_io_ = nullptr;
  if (audio_sink_ != nullptr) {
    audio_sink_->stop();
    audio_sink_->deleteLater();
    audio_sink_ = nullptr;
  }
  play_io_ = nullptr;
  play_buffer_.clear();
  started_ = false;
}

void CallEngine::startAudio() {
  const auto input = findAudioInput();
  const auto output = findAudioOutput();
  QAudioFormat in_format = pcmFormat();
  if (!input.isFormatSupported(in_format)) {
    in_format = input.preferredFormat();
  }
  QAudioFormat out_format = pcmFormat();
  if (!output.isFormatSupported(out_format)) {
    out_format = output.preferredFormat();
  }

  audio_source_ = new QAudioSource(input, in_format, this);
  audio_sink_ = new QAudioSink(output, out_format, this);
  mic_format_ = in_format;
  mic_io_ = audio_source_->start();
  play_io_ = audio_sink_->start();
  if (mic_io_ == nullptr || play_io_ == nullptr) {
    emit failed(QStringLiteral("无法打开音频设备"));
    stop();
    return;
  }
  connect(mic_io_, &QIODevice::readyRead, this, &CallEngine::onMicReady);
  started_ = true;
}

void CallEngine::startVideo() {
  if (video_in_.startsWith(QLatin1String("desktop:"))) {
    desktop_timer_.start();
    return;
  }
  QCameraDevice chosen = QMediaDevices::defaultVideoInput();
  if (!video_in_.isEmpty()) {
    for (const auto &device : QMediaDevices::videoInputs()) {
      if (QString::fromUtf8(device.id()) == video_in_) {
        chosen = device;
        break;
      }
    }
  }
  if (chosen.isNull()) {
    emit failed(QStringLiteral("未找到摄像头"));
    return;
  }
  camera_ = new QCamera(chosen, this);
  capture_.setCamera(camera_);
  capture_.setVideoSink(&video_sink_);
  camera_->start();
}

void CallEngine::onMicReady() {
  if (!started_ || mic_io_ == nullptr || peer_id_.isEmpty()) {
    return;
  }
  const auto raw = mic_io_->readAll();
  const auto pcm = toPcm16(raw, mic_format_);
  if (!pcm.isEmpty()) {
    ChatCoreSendStream(peer_id_.toUtf8().constData(), kAudioKind,
                       reinterpret_cast<const uint8_t *>(pcm.constData()),
                       static_cast<uint32_t>(pcm.size()));
  }
  if (play_io_ != nullptr && !play_buffer_.isEmpty()) {
    const auto written = play_io_->write(play_buffer_);
    if (written > 0) {
      play_buffer_.remove(0, static_cast<int>(written));
    }
  }
}

void CallEngine::pushRemoteAudio(const QByteArray &pcm) {
  if (!started_ || play_io_ == nullptr || pcm.isEmpty()) {
    return;
  }
  play_buffer_.append(pcm);
  const int max_bytes = kSampleRate * 2 / 5;
  if (play_buffer_.size() > max_bytes) {
    play_buffer_.remove(0, play_buffer_.size() - max_bytes);
  }
  const auto written = play_io_->write(play_buffer_);
  if (written > 0) {
    play_buffer_.remove(0, static_cast<int>(written));
  }
}

void CallEngine::onVideoFrame() {
  if (!started_ || !video_) {
    return;
  }
  const auto now = QDateTime::currentMSecsSinceEpoch();
  if (now - last_video_ms_ < 80) {
    return;
  }
  last_video_ms_ = now;
  const QVideoFrame frame = video_sink_.videoFrame();
  if (!frame.isValid()) {
    return;
  }
  sendJpeg(frame.toImage());
}

void CallEngine::grabDesktop() {
  if (!started_ || !video_) {
    return;
  }
  int index = 0;
  const auto text = video_in_.mid(QStringLiteral("desktop:").size());
  index = text.toInt();
  const auto screens = QGuiApplication::screens();
  QScreen *screen = QGuiApplication::primaryScreen();
  if (index >= 0 && index < screens.size()) {
    screen = screens[index];
  }
  if (screen == nullptr) {
    return;
  }
  sendJpeg(screen->grabWindow(0).toImage());
}

void CallEngine::sendJpeg(const QImage &image) {
  if (image.isNull() || peer_id_.isEmpty()) {
    return;
  }
  QImage scaled = image;
  if (scaled.width() > 640) {
    scaled = scaled.scaledToWidth(640, Qt::SmoothTransformation);
  }
  QByteArray jpeg;
  QBuffer buffer(&jpeg);
  buffer.open(QIODevice::WriteOnly);
  if (!scaled.save(&buffer, "JPG", 55) || jpeg.isEmpty()) {
    return;
  }
  ChatCoreSendStream(peer_id_.toUtf8().constData(), kVideoKind,
                     reinterpret_cast<const uint8_t *>(jpeg.constData()),
                     static_cast<uint32_t>(jpeg.size()));
  emit localJpeg(jpeg);
}
