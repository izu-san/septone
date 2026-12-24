#include <cairo.h>
#include <fontconfig/fontconfig.h>
#include <gtest/gtest.h>

namespace {
// Release shared caches only after every test has destroyed its renderers.
class GraphicsEnvironment : public testing::Environment {
    void TearDown() override {
        cairo_debug_reset_static_data();
        FcFini();
    }
};

auto *const environment =
    testing::AddGlobalTestEnvironment(new GraphicsEnvironment);
} // namespace
