#pragma once

#include "QmlUITestBase.h"

/// UI tests for the FlyView camera controls (PhotoVideoControl): the shutter button in
/// timelapse mode, where a second click stops an interval capture (issue #15064), and
/// the buttons which switch between the two video links.
class FlyViewCameraCaptureUITest : public QmlUITestBase
{
    Q_OBJECT

private slots:
    void _testTimelapseShutterStopsCapture();
    void _testMultiVideoButtonsSelectLink();
};
