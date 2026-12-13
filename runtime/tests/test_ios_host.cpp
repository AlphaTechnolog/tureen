#include "check.h"
#include "fake_pal.h"
#include "host.h"

using namespace tureen;
namespace {
constexpr char manifest[] = R"({"app":{"id":"dev.tureen.test","name":"Test","version":"1.0.0"}})";
constexpr char origin[] = "http://127.0.0.1:5173";
}
TEST(release_serves_bundle_but_never_trusts_dev_server) {
  fake::reset();
  Runtime rt;
  CHECK(ios::launch<false>(rt, manifest, [](std::string_view path) -> std::optional<AssetFile> {
    if (path == "/index.html") return AssetFile{"hello", "text/html"};
    return std::nullopt;
  }, origin));
  auto *w = fake::window();
  CHECK(!fake::navigate_allowed(w, "http://127.0.0.1:5173/"));
  auto response = fake::response(fake::request(w, "GET", "tureen://app/"));
  CHECK(response && response->status == 200 && response->body == "hello");
}
TEST(dev_admits_only_the_configured_origin) {
  fake::reset();
  Runtime rt;
  CHECK(!ios::launch<true>(rt, manifest, {}, "http://192.0.2.1:5173"));
  CHECK(ios::launch<true>(rt, manifest, {}, origin));
  CHECK(fake::navigate_allowed(fake::window(), "http://127.0.0.1:5173/"));
  CHECK(!fake::navigate_allowed(fake::window(), "http://127.0.0.1:5174/"));
}
// P5a: the manifest's window chrome fields reach WindowOptions unchanged.
TEST(manifest_window_chrome_reaches_options) {
  WindowSpec w;
  w.label = "main";
  w.width = 1000;
  w.height = 700;
  w.visible = false;
  w.min_width = 640;
  w.min_height = 480;
  w.center = false;
  w.background_color = "#1e1e1eff";
  w.title_bar_style = TitleBarStyle::Overlay;
  w.hidden_title = true;
  w.theme = WindowTheme::Dark;
  w.state = true;
  w.prevent_overflow = false;
  WindowOptions o;
  app::apply_window_spec(w, o);
  CHECK_EQ(o.label, std::string("main"));
  CHECK_EQ(o.width, 1000);
  CHECK_EQ(o.height, 700);
  CHECK(!o.visible);
  CHECK_EQ(o.min_width, 640);
  CHECK_EQ(o.min_height, 480);
  CHECK(!o.center);
  CHECK_EQ(o.background_color, std::string("#1e1e1eff"));
  CHECK(o.title_bar_style == TitleBarStyle::Overlay);
  CHECK(o.hidden_title);
  CHECK(o.theme == WindowTheme::Dark);
  CHECK(o.state);
  CHECK(!o.prevent_overflow);
  CHECK(o.from_manifest);
}
TEST_MAIN
