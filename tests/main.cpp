// SPDX-License-Identifier: BSD-3-Clause

#include <gtest/gtest.h>

#include "ui/application.h"

// One headless application for the whole run. The views a test builds are the toolkit's
// own, and they want the fonts, the colours and the loop an application holds; none of
// them needs a session to be drawn in, which is what the captures here are made of too.
int main(int argc, char **argv)
{
    ::testing::InitGoogleTest(&argc, argv);
    cutefish::ui::Application application(argc, argv,
                                         cutefish::ui::Application::Platform::Headless);
    application.setApplicationId("isle-core-tests");
    return RUN_ALL_TESTS();
}
