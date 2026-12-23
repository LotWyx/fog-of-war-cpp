// Демонстрация: неверное использование шаблона даёт понятную ошибку концепта.
// Файл НЕ должен компилироваться:
//   clang++ -std=c++23 -Iinclude -fsyntax-only docs/examples/concept_error.cpp
#include <bitset>

#include "fow/core/visibility.hpp"

struct NotAMap {  // нет is_opaque(), width(), height()
  int size = 0;
};

int main() {
  NotAMap map;
  std::bitset<64> out;
  // Ошибка: NotAMap не удовлетворяет концепту fow::Occluder.
  return static_cast<int>(fow::cast_vision(map, fow::Point{1, 1}, fow::kCircleMask<3>, out));
}
