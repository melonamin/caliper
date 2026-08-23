/** @fileoverview Control-socket checks, with a real server in-process. */
#include "control-smoke.hpp"

#include "control.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonObject>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QThread>

namespace {

/** Answers like the persistent instance does, so the reply shape is real. */
QJsonObject echoHandler(const QJsonObject &command) {
  if (command.value(QStringLiteral("command")).toString() ==
      QStringLiteral("explode")) {
    return {{QStringLiteral("ok"), false},
            {QStringLiteral("error"), QStringLiteral("no")}};
  }
  return {{QStringLiteral("ok"), true},
          {QStringLiteral("echo"), command.value(QStringLiteral("command"))},
          {QStringLiteral("guides"), 3}};
}

/**
 * The server only answers while an event loop is turning. In use it has its
 * own process; here it gets its own thread, so the code under test is the
 * real one rather than a hand-pumped imitation.
 */
class ServerThread final : public QThread {
public:
  QString startError;
  bool started = false;
  QSemaphore ready;

protected:
  void run() override {
    ControlServer server;
    started = server.start(echoHandler, startError);
    ready.release();
    if (started)
      exec();
  }
};

} // namespace

bool runControlRoundTripSmoke(QString &error) {
  const QTemporaryDir directory;
  if (!directory.isValid()) {
    error = QStringLiteral("Could not create a temporary socket directory");
    return false;
  }
  const QByteArray previous = qgetenv("CALIPER_CONTROL_SOCKET");
  qputenv("CALIPER_CONTROL_SOCKET",
          QDir(directory.path()).filePath(QStringLiteral("c.sock")).toUtf8());

  bool ok = true;
  QString reason;
  {
    ServerThread server;
    server.start();
    server.ready.acquire();
    if (!server.started) {
      error = QStringLiteral("Server would not start: %1").arg(server.startError);
      ok = false;
    }

    if (ok && !controlServerRunning()) {
      error = QStringLiteral("A started server did not report as running");
      ok = false;
    }

    if (ok) {
      QJsonObject reply;
      const QJsonObject command{{QStringLiteral("command"),
                                 QStringLiteral("guide")},
                                {QStringLiteral("orientation"),
                                 QStringLiteral("vertical")}};
      if (!sendControlCommand(command, reply, reason)) {
        error = QStringLiteral("Command did not get through: %1").arg(reason);
        ok = false;
      } else if (!reply.value(QStringLiteral("ok")).toBool() ||
                 reply.value(QStringLiteral("echo")).toString() !=
                     QStringLiteral("guide") ||
                 reply.value(QStringLiteral("guides")).toInt() != 3) {
        error = QStringLiteral("Reply came back wrong");
        ok = false;
      }
    }

    // Several commands in a row must all be served: a keybind is pressed
    // repeatedly, and a server that handles one connection is useless.
    if (ok) {
      for (int i = 0; i < 5 && ok; ++i) {
        QJsonObject reply;
        if (!sendControlCommand(
                QJsonObject{{QStringLiteral("command"), QStringLiteral("ping")}},
                reply, reason) ||
            !reply.value(QStringLiteral("ok")).toBool()) {
          error = QStringLiteral("Command %1 in a row failed: %2")
                      .arg(i + 1)
                      .arg(reason);
          ok = false;
        }
      }
    }

    // A handler reporting failure must still reach the caller as a reply
    // rather than as a dropped connection.
    if (ok) {
      QJsonObject reply;
      if (!sendControlCommand(
              QJsonObject{{QStringLiteral("command"), QStringLiteral("explode")}},
              reply, reason)) {
        error = QStringLiteral("A failing command lost its reply: %1").arg(reason);
        ok = false;
      } else if (reply.value(QStringLiteral("ok")).toBool()) {
        error = QStringLiteral("A failing command reported success");
        ok = false;
      }
    }

    server.quit();
    server.wait();
  }

  if (previous.isEmpty())
    qunsetenv("CALIPER_CONTROL_SOCKET");
  else
    qputenv("CALIPER_CONTROL_SOCKET", previous);
  return ok;
}

bool runControlLifecycleSmoke(QString &error) {
  const QTemporaryDir directory;
  if (!directory.isValid()) {
    error = QStringLiteral("Could not create a temporary socket directory");
    return false;
  }
  const QByteArray previous = qgetenv("CALIPER_CONTROL_SOCKET");
  const QString path =
      QDir(directory.path()).filePath(QStringLiteral("c.sock"));
  qputenv("CALIPER_CONTROL_SOCKET", path.toUtf8());

  bool ok = true;
  QString reason;

  // With nothing listening, sending must fail clearly so the caller knows to
  // start an instance rather than assume the command landed.
  QJsonObject reply;
  if (controlServerRunning()) {
    error = QStringLiteral("Reported a server before one was started");
    ok = false;
  } else if (sendControlCommand(
                 QJsonObject{{QStringLiteral("command"), QStringLiteral("ping")}},
                 reply, reason)) {
    error = QStringLiteral("Sending to nobody reported success");
    ok = false;
  }

  // A crashed instance leaves the socket file behind; starting must clear it
  // rather than refuse to listen forever after one bad exit.
  if (ok) {
    QFile stale(path);
    if (stale.open(QIODevice::WriteOnly)) {
      stale.write(QByteArrayLiteral("leftover"));
      stale.close();
    }
    ControlServer server;
    if (!server.start(echoHandler, reason)) {
      error = QStringLiteral("A stale socket file blocked startup: %1")
                  .arg(reason);
      ok = false;
    }

    // A second instance must refuse rather than steal the socket from the
    // first, which would leave the first running but unreachable.
    if (ok) {
      ControlServer second;
      QString secondReason;
      if (second.start(echoHandler, secondReason)) {
        error = QStringLiteral("A second server took over the socket");
        ok = false;
      }
    }
  }

  if (previous.isEmpty())
    qunsetenv("CALIPER_CONTROL_SOCKET");
  else
    qputenv("CALIPER_CONTROL_SOCKET", previous);
  return ok;
}
