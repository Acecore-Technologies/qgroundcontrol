#pragma once

#include "QmlUITestBase.h"

/// UI test for the Taisync link data box of the Fly View: shown only when enabled in the settings, displays the
/// received link data and collapses to a button.
class FlyViewLinkDataUITest : public QmlUITestBase
{
    Q_OBJECT

private slots:
    void _testLinkDataBox();
};
