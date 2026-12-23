#include <gtest/gtest.h>
#include <QApplication>
#include <QCoreApplication>
#include <QPaintEvent>
#include <QSignalSpy>
#include <QThread>
#include <QStyleFactory>
#include <exception>
#include <OgreException.h>
#include "EditorViewport.h"
#include <QQuickItem>
#include "OgreWidget.h"
#include "mainwindow.h"
#include "Manager.h"
#include "TestHelpers.h"

class EditorViewportTest : public ::testing::Test {
protected:
    static QApplication* app;
    static MainWindow* mainWindow;

    static void SetUpTestSuite() {
        app = qobject_cast<QApplication*>(QCoreApplication::instance());
        ASSERT_NE(app, nullptr);

        app->processEvents();
        Manager::kill();
        QThread::msleep(100);

        constexpr int kMaxMainWindowInitAttempts = 6;
        for (int attempt = 1; attempt <= kMaxMainWindowInitAttempts && !mainWindow; ++attempt) {
            // EGL/Xvfb setup can transiently fail to create the Ogre surface in CI.
            // Reset global manager state between attempts before constructing MainWindow.
            Manager::kill();
            app->processEvents();
            QThread::msleep(75);
            try {
                mainWindow = new MainWindow();
            } catch (const Ogre::Exception& e) {
                GTEST_LOG_(WARNING) << "MainWindow init attempt " << attempt
                                    << " failed: " << e.getFullDescription();
                mainWindow = nullptr;
                Manager::kill();
                app->processEvents();
                QThread::msleep(200 * attempt);
            } catch (const std::exception& e) {
                GTEST_LOG_(WARNING) << "MainWindow init attempt " << attempt
                                    << " failed: " << e.what();
                mainWindow = nullptr;
                Manager::kill();
                app->processEvents();
                QThread::msleep(200 * attempt);
            } catch (...) {
                GTEST_LOG_(WARNING) << "MainWindow init attempt " << attempt
                                    << " failed with unknown exception";
                mainWindow = nullptr;
                Manager::kill();
                app->processEvents();
                QThread::msleep(200 * attempt);
            }
        }
        ASSERT_NE(mainWindow, nullptr) << "Failed to initialize MainWindow for EditorViewport tests";
        // Finish queued scene initialization while the primary Ogre context is
        // current. Destroying a temporary viewport can unbind it on GLX.
        app->processEvents();
    }

    static void TearDownTestSuite() {
        delete mainWindow;
        if (app) app->processEvents();
        mainWindow = nullptr;
    }

    void SetUp() override {
        ASSERT_NE(app, nullptr);
        ASSERT_NE(mainWindow, nullptr);
    }

    void TearDown() override {
        if (app) {
            app->processEvents();
        }
    }
};

QApplication* EditorViewportTest::app = nullptr;
MainWindow* EditorViewportTest::mainWindow = nullptr;

TEST_F(EditorViewportTest, GetMainWindowReturnsParent) {
    EditorViewport viewport(mainWindow, 1);
    EXPECT_EQ(viewport.getMainWindow(), mainWindow);
}

TEST_F(EditorViewportTest, GetOgreWidgetReturnsValid) {
    EditorViewport viewport(mainWindow, 0);
    OgreWidget* ogreWidget = viewport.getOgreWidget();
    EXPECT_NE(ogreWidget, nullptr);
}

TEST_F(EditorViewportTest, NativeSurfaceIsTheOgreRenderWindow) {
    EditorViewport viewport(mainWindow, 7);
    EXPECT_EQ(viewport.surface(), viewport.getOgreWidget());
    EXPECT_EQ(viewport.getOgreWidget()->getIndex(), 7);
    EXPECT_EQ(viewport.windowTitle(), "Viewport 7");
}

TEST_F(EditorViewportTest, PreviewCanFollowOrInheritAnotherViewport) {
    EditorViewport viewport(mainWindow, 7), other(mainWindow, 8);
    viewport.setManualPreview(true);
    EXPECT_TRUE(viewport.manualPreview());
    other.inheritPreview(&viewport);
    EXPECT_TRUE(other.manualPreview());
    viewport.setManualPreview(false);
    EXPECT_FALSE(viewport.manualPreview());
}

TEST_F(EditorViewportTest, WidgetAboutToCloseSignalEmitted) {
    EditorViewport* viewport = new EditorViewport(mainWindow, 0);
    QSignalSpy spy(viewport, &EditorViewport::widgetAboutToClose);
    ASSERT_TRUE(spy.isValid());
    viewport->close();
    // Let Qt deliver close events / deferred deletes before we destroy the viewport.
    if (app) {
        app->processEvents();
    }
    EXPECT_EQ(spy.count(), 1);
    delete viewport;
}
