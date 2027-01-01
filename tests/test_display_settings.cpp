#include <assert.h>
#include <initializer_list>

#include "../src/olhos/display_settings.h"

constexpr bool settings_behavior() {
  using namespace display;
  Settings base;
  Settings next;
  assert(parse_settings(R"({"brilho":32,"relogio":true,"inatividade_segundos":12,"rotacao":"auto"})", base, next));
  assert(next.brightness == 32 && next.clock && next.idle_seconds == 12 && next.rotation == Rotation::Auto);
  assert(parse_settings(R"({"rotacao":270})", next, next));
  assert(next.brightness == 32 && next.clock && next.idle_seconds == 12 && next.rotation == Rotation::Deg270);
  assert(parse_settings(R"({"estilo_relogio":"analogico"})", next, next));
  assert(next.clock_style == ClockStyle::Analog && next.clock && next.idle_seconds == 12);
  assert(unpack(pack(next)).clock_style == ClockStyle::Analog);
  assert(unpack(pack(base)).clock_style == ClockStyle::Digital);
  assert(!parse_settings(R"({"estilo_relogio":"ampm"})", next, next));
  for (const char *bad : {"", "[]", "{}", R"({"brilho":0})", R"({"brilho":101})", R"({"brilho":-1})",
                         R"({"brilho":1.5})", R"({"brilho":01})", R"({"brilho":50,"rotacao":45})",
                         R"({"rotacao":"90"})", R"({"relogio":"true"})", R"({"inatividade_segundos":0})",
                         R"({"inatividade_segundos":3601})", R"({"rotacao":90,"rotacao":270})",
                         R"({"brilho":50,"bogus":true})", R"({"brilho":50,})", R"({"brilho":50}junk)"}) {
    assert(!parse_settings(bad, next, next));
    assert(next.brightness == 32 && next.rotation == Rotation::Deg270);
  }
  assert(unpack(pack(next)) == next);
  assert(unpack(0) == base);
  assert(unpack(0xffffffffu) == base);
  assert(rotation_degrees(Rotation::Deg270) == 270);

  for (uint8_t turn = 0; turn < 4; ++turn) {
    const Point expected[] = {{100, 70}, {395, 100}, {365, 395}, {70, 365}};
    const Point xy = to_screen({100, 70}, turn, 466);
    assert(xy.x == expected[turn].x && xy.y == expected[turn].y);
    const Point back = to_logical(xy, turn, 466);
    assert(back.x == 100 && back.y == 70);
    assert(is_panel_swipe(to_logical(to_screen({233, 45}, turn, 466), turn, 466),
                          to_logical(to_screen({231, 156}, turn, 466), turn, 466), 466));
  }
  assert(!is_panel_swipe({233, 165}, {231, 255}, 466));
  assert(!is_panel_swipe({190, 60}, {295, 135}, 466));
  assert(!is_panel_swipe({233, 130}, {231, 40}, 466));

  AutoRotate automatic;
  assert(automatic.sample(1.f, 0.f, 0.f, 0) == 0);
  assert(automatic.sample(1.f, 0.f, 0.f, 260) == 0);
  assert(automatic.sample(1.f, 0.f, 0.f, 560) == 1);
  assert(automatic.sample(0.f, 0.f, 1.f, 600) == 1);
  assert(automatic.sample(0.7f, 0.7f, 0.f, 890) == 1);
  assert(automatic.sample(0.f, 2.f, 0.f, 990) == 1);
  assert(automatic.sample(0.f, 1.f, 0.f, 1000) == 1);
  assert(automatic.sample(0.f, 0.f, 1.f, 1180) == 1);
  assert(automatic.sample(0.f, 1.f, 0.f, 1220) == 1);
  assert(automatic.sample(0.f, 1.f, 0.f, 1490) == 1);
  assert(automatic.sample(0.f, 1.f, 0.f, 1740) == 2);
  automatic.reset(3);
  assert(automatic.sample(0.f, 0.f, -1.f, 1800) == 3);

  assert(!clock_due(base, 0, 60000, false, true));
  assert(!clock_due(next, 0, 20000, true, true));
  assert(!clock_due(next, 0, 20000, false, false));
  assert(!clock_due(next, 0, 11999, false, true));
  assert(clock_due(next, 0, 12000, false, true));
  assert(clock_due(next, 0xfffffff0u, 12000, false, true));
  return true;
}

static_assert(settings_behavior(), "regression in the display settings");

constexpr bool hybrid_style_keeps_existing_settings() {
  using namespace display;
  const Settings digital = unpack(0x300ca0u);
  const Settings analog = unpack(0xb00ca0u);
  Settings hybrid;
  if (!parse_settings(R"({"estilo_relogio":"hibrido"})", analog, hybrid)) return false;
  return digital.clock_style == ClockStyle::Digital && analog.clock_style == ClockStyle::Analog &&
         hybrid.clock_style == ClockStyle::Hybrid &&
         hybrid.brightness == 32 && hybrid.clock && hybrid.idle_seconds == 12 &&
         hybrid.rotation == Rotation::Deg270 && unpack(pack(hybrid)) == hybrid &&
         next_clock_style(digital.clock_style) == analog.clock_style &&
         next_clock_style(analog.clock_style) == hybrid.clock_style &&
         next_clock_style(hybrid.clock_style) == digital.clock_style &&
         unpack(0x1b00ca0u) == Settings{};
}

static_assert(hybrid_style_keeps_existing_settings(), "hybrid style persists alongside legacy styles");

constexpr bool default_face_keeps_existing_settings() {
  using namespace display;
  const Settings old = unpack(0x300ca0u);  // saved before the setting existed
  Settings next;
  if (old.default_face || old.brightness != 32) return false;
  if (!parse_settings(R"({"animacao":"padrao"})", old, next) || !next.default_face || next == old) return false;
  if (next.brightness != 32 || next.idle_seconds != 12 || !(unpack(pack(next)) == next)) return false;
  for (const char *bad : {R"({"animacao":"clawd"})", R"({"animacao":true})",
                         R"({"animacao":"padrao","animacao":"por_agente"})"})
    if (parse_settings(bad, next, next) || !next.default_face) return false;
  return parse_settings(R"({"animacao":"por_agente"})", next, next) && next == old &&
         unpack(0x4300ca0u) == Settings{};
}

static_assert(default_face_keeps_existing_settings(), "animation choice persists alongside legacy records");

constexpr bool settings_pages_follow_horizontal_swipes() {
  using namespace display;
  SettingsPanel panel;
  assert(!panel.is_open());
  panel.open(1000);
  assert(panel.is_open() && panel.page() == SettingsPage::Brightness);
  assert(!panel.swipe({100, 225}, {205, 226}));  // first page, no previous
  assert(!panel.swipe({300, 225}, {255, 226}));  // too short
  assert(!panel.swipe({300, 225}, {205, 298}));  // diagonal
  assert(!panel.swipe({300, 225}, {290, 130}));  // vertical
  for (int turn = 0; turn < 4; ++turn) {
    const auto point = [turn](Point p) { return to_logical(to_screen(p, turn, 466), turn, 466); };
    assert(panel.swipe(point({310, 215}), point({220, 219})) && panel.page() == SettingsPage::Clock);
    assert(panel.swipe(point({305, 230}), point({210, 230})) && panel.page() == SettingsPage::Rotation);
    assert(panel.swipe(point({305, 230}), point({210, 230})) && panel.page() == SettingsPage::Battery);
    assert(!panel.swipe(point({305, 230}), point({210, 230})) && panel.page() == SettingsPage::Battery);
    assert(panel.swipe(point({210, 190}), point({305, 189})) && panel.page() == SettingsPage::Rotation);
    assert(panel.swipe(point({210, 190}), point({305, 189})) && panel.page() == SettingsPage::Clock);
    assert(panel.swipe(point({210, 210}), point({305, 209})) && panel.page() == SettingsPage::Brightness);
  }
  assert(panel.swipe({300, 225}, {210, 225}));
  panel.close();
  assert(!panel.is_open() && !panel.swipe({300, 225}, {210, 225}));
  panel.open(4000);
  return panel.page() == SettingsPage::Brightness;
}

constexpr bool settings_close_only_after_touch_inactivity() {
  display::SettingsPanel panel;
  panel.open(120);
  assert(!panel.expire(15119));
  panel.interact(15119);
  assert(!panel.expire(15120));
  assert(!panel.expire(30118));
  assert(panel.expire(30119) && !panel.is_open());
  assert(!panel.expire(45000));
  panel.open(0xfffffff0u);
  assert(!panel.expire(14983));
  return panel.expire(14984);
}

static_assert(display::battery_percent(0) == -1 && display::battery_percent(3000) == 0 &&
              display::battery_percent(3300) == 0 && display::battery_percent(3750) == 30 &&
              display::battery_percent(3850) == 55 && display::battery_percent(4150) == 100 &&
              display::battery_percent(4300) == 100, "battery charge from voltage");
static_assert(settings_pages_follow_horizontal_swipes(), "horizontal navigation across display settings");
static_assert(settings_close_only_after_touch_inactivity(), "return to eyes after 15 seconds without input");

int main() { return settings_behavior() ? 0 : 1; }
