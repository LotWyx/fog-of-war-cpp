// Пример из README: минимальное использование публичного API.
#include <iostream>

#include "fow/fog_of_war.hpp"

int main() {
  auto world = fow::FogOfWar::create({.teams = 2, .terrain_seed = 42});
  if (!world) {
    std::cerr << world.error().message << '\n';
    return 1;
  }

  auto scout = world->spawn_unit({.team = 0,
                                  .pos = {20, 20},
                                  .radius = 12,
                                  .shape = fow::VisionShape::Sector90,
                                  .facing = fow::Facing::East});
  if (!scout) {
    std::cerr << scout.error().message << '\n';
    return 1;
  }
  static_cast<void>(world->place_static({.team = 0, .pos = {30, 30}, .radius = 10}));
  static_cast<void>(world->apply(fow::MoveUnit{*scout, {21, 20}, fow::Facing::North}));
  world->update();

  std::cout << "cell (21, 14) visible: " << world->is_visible(0, {21, 14}).value_or(false) << '\n';
  if (auto ok = world->render_bmp("quickstart.bmp", 0, {.scale = 3}); !ok) {
    std::cerr << ok.error().message << '\n';
    return 1;
  }
  std::cout << "frame written to quickstart.bmp\n";
  return 0;
}
