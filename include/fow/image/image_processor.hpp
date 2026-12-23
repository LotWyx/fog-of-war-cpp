// Многопоточная обработка изображений: строки делятся на полосы, полосы
// обрабатываются параллельно в общем пуле потоков TaskPool.
#pragma once

#include "fow/concurrency/task_pool.hpp"
#include "fow/error.hpp"
#include "fow/image/image.hpp"

namespace fow::imaging {

// Сдвиг яркости каждого канала с насыщением в [0, 255].
void adjust_brightness(Image& img, int delta, TaskPool& pool);

// Смешивание с цветом: c' = c + (tint - c) * strength, strength в [0, 1].
Result<void> tint(Image& img, Rgba color, float strength, TaskPool& pool);

// Наложение слоя src в точку (x, y) с альфа-смешиванием
// (альфа пикселя src, умноженная на общую непрозрачность opacity).
Result<void> overlay(Image& dst, const Image& src, long x, long y, float opacity, TaskPool& pool);

}  // namespace fow::imaging
