/**
 * @fileoverview Runs Caliper's headless suite, one check per exit code.
 *
 * Each check returns a distinct non-zero code so a CI failure names itself
 * without needing the log.
 */
#include "capture-smoke.hpp"
#include "control-smoke.hpp"
#include "edges-smoke.hpp"
#include "live-smoke.hpp"
#include "loupe-smoke.hpp"
#include "measure-smoke.hpp"
#include "recognise-smoke.hpp"
#include "session-smoke.hpp"
#include "settings-smoke.hpp"
#include "tools-smoke.hpp"
#include "overlay-smoke.hpp"

#include "theme.hpp"

#include <QApplication>

#include <QDir>
#include <QTemporaryDir>

#include <cstdio>

namespace {

struct Check {
  const char *name;
  bool (*run)(QString &error);
  int failureCode;
};

} // namespace

int main(int argc, char **argv) {
  const QApplication application(argc, argv);
  // Whatever theme this machine happens to have must not decide whether the
  // checks pass, so the palette is pinned before anything runs.
  theme::loadOmarchyTheme(QColor(QStringLiteral("#ff375f")));
  // Guides are shared through the session file, and the checks add some. Point
  // that at a scratch path so a real session on this machine is never touched.
  const QTemporaryDir sessionDirectory;
  if (!sessionDirectory.isValid()) {
    std::fprintf(stderr, "caliper-smoke: no temporary session directory\n");
    return 69;
  }
  qputenv("CALIPER_SESSION_FILE",
          QDir(sessionDirectory.path())
              .filePath(QStringLiteral("session.json"))
              .toUtf8());

  const Check checks[] = {
      {"coordinate space", runCoordinateSpaceSmoke, 70},
      {"runtime directory", runRuntimeDirectorySmoke, 71},
      {"hyprland instance", runHyprlandInstanceSmoke, 98},
      {"cursor seeding", runCursorSeedSmoke, 97},
      {"theme parsing", runThemeParseSmoke, 96},
      {"save annotated", runSaveAnnotatedSmoke, 95},
      {"edge primitives", runEdgePrimitivesSmoke, 75},
      {"snap rect", runSnapRectSmoke, 76},
      {"snap tolerance", runSnapToleranceSmoke, 77},
      {"snap to bounds", runSnapToBoundsSmoke, 78},
      {"measure gaps", runMeasureGapsSmoke, 84},
      {"snap endpoint", runSnapEndpointSmoke, 85},
      {"edge guards", runEdgeGuardSmoke, 79},
      {"colour sampling", runColorSampleSmoke, 88},
      {"loupe region", runLoupeRegionSmoke, 89},
      {"live tile policy", runLiveTilePolicySmoke, 113},
      {"live tile bounds", runLiveTileBoundsSmoke, 114},
      {"colour vision", runColorVisionSmoke, 111},
      {"loupe placement", runLoupePlacementSmoke, 90},
      {"measure formatting", runMeasureFormatSmoke, 80},
      {"control round trip", runControlRoundTripSmoke, 102},
      {"control lifecycle", runControlLifecycleSmoke, 103},
      {"session round trip", runSessionRoundTripSmoke, 99},
      {"session salvage", runSessionSalvageSmoke, 100},
      {"session file", runSessionFileSmoke, 101},
      {"settings", runSettingsSmoke, 119},
      {"text recognition", runRecogniseSmoke, 120},
      {"session paint", runSessionPaintSmoke, 104},
      {"guide near", runGuideNearSmoke, 105},
      {"frames", runFrameSmoke, 107},
      {"rulers", runRulerSmoke, 108},
      {"guide grid", runGuideGridSmoke, 117},
      {"tool options", runToolOptionsSmoke, 118},
      {"overlay image", runOverlayImageSmoke, 109},
      {"screen templates", runScreenTemplateSmoke, 110},
      {"control panel", runControlPanelSmoke, 112},
      {"session commands", runSessionCommandSmoke, 106},
      {"overlay render", runOverlayRenderSmoke, 72},
      {"overlay cursor", runOverlayCursorSmoke, 73},
      {"overlay hover measure", runOverlayHoverMeasureSmoke, 81},
      {"overlay drag snap", runOverlayDragSnapSmoke, 82},
      {"overlay gaps", runOverlayGapsSmoke, 86},
      {"overlay ruler", runOverlayRulerSmoke, 87},
      {"overlay loupe", runOverlayLoupeSmoke, 91},
      {"overlay guides", runOverlayGuidesSmoke, 92},
      {"overlay pins", runOverlayPinsSmoke, 93},
      {"overlay export", runOverlayExportSmoke, 94},
      {"overlay key card", runOverlayKeyCardSmoke, 115},
      {"overlay adjust", runOverlayAdjustSmoke, 116},
      {"overlay tolerance", runOverlayToleranceSmoke, 83},
      // Escape runs an event loop, so it goes last.
      {"overlay escape", runOverlayEscapeSmoke, 74},
  };

  for (const Check &check : checks) {
    QString error;
    if (!check.run(error)) {
      // Plain stdio, not qWarning: Qt's logging can be filtered out by the
      // environment, and a test suite that reports nothing is worse than one
      // that fails loudly.
      std::fprintf(stderr, "caliper-smoke: %s failed: %s\n", check.name,
                   qPrintable(error));
      return check.failureCode;
    }
    std::fprintf(stdout, "caliper-smoke: %s ok\n", check.name);
    std::fflush(stdout);
  }
  return 0;
}
