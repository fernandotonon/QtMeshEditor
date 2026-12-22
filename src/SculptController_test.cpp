// Viewport sculpt brush: setting validation and the no-scene guards (the live drag was verified through the GUI + MCP).

#include "SculptController.h"

#include <gtest/gtest.h>

TEST(SculptController, ValidatesAndClampsBrushSettings)
{
    auto* sc = SculptController::instance();
    EXPECT_TRUE(sc->setMode("Grab"));
    EXPECT_EQ(sc->mode(), "grab");
    EXPECT_FALSE(sc->setMode("melt"));
    EXPECT_EQ(sc->mode(), "grab");
    EXPECT_TRUE(sc->setFalloff("sharp"));
    EXPECT_FALSE(sc->setFalloff("bouncy"));
    EXPECT_TRUE(sc->setMirrorAxis("X"));
    EXPECT_EQ(sc->mirrorAxis(), "x");
    EXPECT_FALSE(sc->setMirrorAxis("w"));
    sc->setRadius(5.0);
    EXPECT_DOUBLE_EQ(sc->radius(), 0.8);
    sc->setRadius(-1.0);
    EXPECT_DOUBLE_EQ(sc->radius(), 0.005);
    sc->setStrength(7.0);
    EXPECT_DOUBLE_EQ(sc->strength(), 1.0);
}

TEST(SculptController, CannotArmWithoutASelectedMeshAndStrokesNeedTheBrushArmed)
{
    auto* sc = SculptController::instance();
    EXPECT_FALSE(sc->enabled());
    EXPECT_FALSE(sc->setEnabled(true));
    EXPECT_FALSE(sc->enabled());
    QString err;
    EXPECT_EQ(sc->strokePoints(nullptr, {QPoint(1, 1)}, {}, &err), -1);
    EXPECT_FALSE(err.isEmpty());
    EXPECT_FALSE(sc->beginStroke(nullptr, QPoint(0, 0)));
}
