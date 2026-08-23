/** @fileoverview The control socket a running instance listens on. */
#include "control.hpp"

#include "capture.hpp"

#include <QDir>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>

namespace {
/** Long enough for a busy instance to answer, short enough not to hang a key. */
constexpr int kConnectTimeoutMs = 400;
constexpr int kReplyTimeoutMs = 2000;
} // namespace

QString controlSocketPath() {
  if (QString override = qEnvironmentVariable("CALIPER_CONTROL_SOCKET");
      !override.isEmpty())
    return override;
  const QString runtime = secureRuntimeDirectory();
  if (runtime.isEmpty())
    return {};
  return QDir(runtime).filePath(QStringLiteral("control.sock"));
}

bool controlServerRunning() {
  const QString path = controlSocketPath();
  if (path.isEmpty())
    return false;
  QLocalSocket socket;
  socket.connectToServer(path);
  const bool connected = socket.waitForConnected(kConnectTimeoutMs);
  socket.abort();
  return connected;
}

bool sendControlCommand(const QJsonObject &command, QJsonObject &reply,
                        QString &error) {
  const QString path = controlSocketPath();
  if (path.isEmpty()) {
    error = QStringLiteral("No runtime directory for the control socket");
    return false;
  }

  QLocalSocket socket;
  socket.connectToServer(path);
  if (!socket.waitForConnected(kConnectTimeoutMs)) {
    error = QStringLiteral("No Caliper instance is running");
    return false;
  }

  socket.write(QJsonDocument(command).toJson(QJsonDocument::Compact));
  socket.write("\n");
  if (!socket.waitForBytesWritten(kReplyTimeoutMs)) {
    error = QStringLiteral("Could not send the command");
    return false;
  }

  QByteArray response;
  while (!response.contains('\n')) {
    if (!socket.waitForReadyRead(kReplyTimeoutMs)) {
      error = QStringLiteral("The running instance did not answer");
      return false;
    }
    response.append(socket.readAll());
  }
  socket.disconnectFromServer();

  QJsonParseError parseError;
  const QJsonDocument document =
      QJsonDocument::fromJson(response.trimmed(), &parseError);
  if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
    error = QStringLiteral("The running instance sent nonsense: %1")
                .arg(parseError.errorString());
    return false;
  }
  reply = document.object();
  return true;
}

ControlServer::ControlServer(QObject *parent) : QObject(parent) {}

ControlServer::~ControlServer() {
  if (server_)
    server_->close();
}

bool ControlServer::start(Handler handler, QString &error) {
  const QString path = controlSocketPath();
  if (path.isEmpty()) {
    error = QStringLiteral("No runtime directory for the control socket");
    return false;
  }
  handler_ = std::move(handler);

  // A crash leaves the socket file behind and listening would fail on it. It
  // is only safe to remove once nothing answers, or a second instance would
  // cut the first one off from its keybinds.
  if (controlServerRunning()) {
    error = QStringLiteral("Another Caliper instance is already running");
    return false;
  }
  QLocalServer::removeServer(path);

  server_ = new QLocalServer(this);
  if (!server_->listen(path)) {
    error = QStringLiteral("Could not listen on %1: %2")
                .arg(path, server_->errorString());
    return false;
  }

  connect(server_, &QLocalServer::newConnection, this, [this] {
    while (QLocalSocket *connection = server_->nextPendingConnection()) {
      connect(connection, &QLocalSocket::disconnected, connection,
              &QLocalSocket::deleteLater);
      connect(connection, &QLocalSocket::readyRead, connection, [this, connection] {
        const QByteArray line = connection->readLine();
        if (line.isEmpty())
          return;
        const QJsonDocument document = QJsonDocument::fromJson(line.trimmed());
        QJsonObject reply;
        if (!document.isObject()) {
          reply = QJsonObject{{QStringLiteral("ok"), false},
                              {QStringLiteral("error"),
                               QStringLiteral("expected one JSON object")}};
        } else {
          reply = handler_ ? handler_(document.object()) : QJsonObject{};
        }
        connection->write(QJsonDocument(reply).toJson(QJsonDocument::Compact));
        connection->write("\n");
        connection->flush();
        connection->disconnectFromServer();
      });
    }
  });
  return true;
}
