/** @fileoverview Declares the control socket a running instance listens on. */
#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>

#include <functional>

class QLocalServer;

/**
 * Keybinds cannot talk to a running process directly: pressing one runs the
 * binary again. The persistent instance therefore listens on a socket, and a
 * second invocation forwards its command there and exits.
 *
 * One JSON object per connection, newline terminated, answered with one JSON
 * object. Small enough to drive from a shell script, which is also how the
 * end-to-end suite exercises it.
 */

/** Path of the control socket, honouring CALIPER_CONTROL_SOCKET. */
[[nodiscard]] QString controlSocketPath();

/** Whether an instance is listening and answering right now. */
[[nodiscard]] bool controlServerRunning();

/**
 * Sends one command and waits for the reply. Returns false when nothing is
 * listening, which is how callers know to start an instance instead.
 */
[[nodiscard]] bool sendControlCommand(const QJsonObject &command,
                                      QJsonObject &reply, QString &error);

class ControlServer final : public QObject {
  Q_OBJECT
public:
  using Handler = std::function<QJsonObject(const QJsonObject &)>;

  explicit ControlServer(QObject *parent = nullptr);
  ~ControlServer() override;

  /**
   * Starts listening. A socket left behind by a crashed instance is removed
   * first, but only after checking that nothing answers on it — removing a
   * live one would cut off the instance that owns it.
   */
  [[nodiscard]] bool start(Handler handler, QString &error);

private:
  QLocalServer *server_ = nullptr;
  Handler handler_;
};
