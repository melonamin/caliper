/** @fileoverview Declares the persistent, click-through tool surface. */
#pragma once

#include "control.hpp"
#include "session.hpp"
#include "tools.hpp"

#include <QJsonObject>
#include <QObject>
#include <QRect>
#include <QVector>
#include <QWidget>

class QPainter;
class QScreen;

/** One click-through layer surface, covering a single monitor. */
class PersistentSurface final : public QWidget {
  Q_OBJECT
public:
  PersistentSurface(QScreen *screen, QWidget *parent = nullptr);

  void setSession(const Session &session);
  void setHighlightedGuide(int index);

protected:
  void paintEvent(QPaintEvent *event) override;

private:
  Session session_;
  QRect monitorGeometry_;
  int highlightedGuide_ = -1;
};

/**
 * Owns the surfaces, the session, and the control socket. Editing runs on a
 * separate input-taking surface created on entry and destroyed on exit:
 * flipping input on a live layer surface does not reliably take effect.
 */
class PersistentOverlay final : public QObject {
  Q_OBJECT
public:
  explicit PersistentOverlay(QObject *parent = nullptr);

  /** Loads the saved session, shows the surfaces, and starts listening. */
  [[nodiscard]] bool start(QString &error);

  /** Runs one control command and returns the reply to send back. */
  QJsonObject handleCommand(const QJsonObject &command);

  [[nodiscard]] const Session &session() const { return session_; }
  /** Replaces the session and repaints. Also used by the checks. */
  void setSession(const Session &session);
  [[nodiscard]] bool editing() const { return editing_; }
  /** Runs a panel button's command, placing new items where they can be seen. */
  void activatePanelButton(const PanelButton &button);
  /** Whether the panel is showing its screen-size list. */
  [[nodiscard]] bool screensMenuOpen() const { return screensMenu_; }
  void setScreensMenu(bool open);

private:
  void rebuildSurfaces();
  void refresh();
  [[nodiscard]] bool persist(QString &error);
  void setEditing(bool editing);

  Session session_;
  QVector<PersistentSurface *> surfaces_;
  QVector<QWidget *> editSurfaces_;
  QWidget *panel_ = nullptr;
  bool screensMenu_ = false;
  ControlServer control_;
  bool editing_ = false;
};
