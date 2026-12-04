#pragma once

#include "UnitTest.h"

/// How the video settings end up in the uri of the video receiver.
class VideoManagerSettingsTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _testUdpUrlWithPortOnly_data();
    void _testUdpUrlWithPortOnly();
    void _testMultiVideoSelectsLink_data();
    void _testMultiVideoSelectsLink();
    void _testEmptyUriIsStoredOnce();
};
