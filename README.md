# Fog of War — система тумана войны с кэшированием видимости на основе constexpr-матриц

Курсовой проект по дисциплине «Программирование на C++», вариант 13.

![CI](https://github.com/LotWyx/fog-of-war-cpp/actions/workflows/ci.yml/badge.svg)

## Требования

- CMake ≥ 3.24, Ninja
- Компилятор с C++23: GCC ≥ 13, Clang ≥ 17 или MSVC ≥ 19.35
- Необязательно: Boost ≥ 1.81, GoogleTest (если не найден — скачивается автоматически)

## Сборка в Linux

```bash
cmake --workflow --preset release
```

Команда выполняет конфигурацию, сборку и запуск тестов. То же по шагам:

```bash
cmake --preset release
cmake --build --preset release
ctest --preset release
```

## Сборка в Windows (через Conan)

В «Developer PowerShell for VS 2022»:

```bash
pip install "conan>=2.0" ninja
conan profile detect
conan install . --output-folder=build/conan --build=missing -s build_type=Release -s compiler.cppstd=23
cmake --preset msvc-release
cmake --build --preset msvc-release
ctest --preset msvc-release
```

В Linux так же работает пресет `conan-release`.

## Команды

Утилита после сборки: `build/release/apps/fow_cli/fow_cli`.

```bash
cd build/release/apps/fow_cli

./fow_cli version                                   # версия
./fow_cli demo --units 40 --towers 4 --steps 400    # демонстрация, кадр сохраняется в fog.bmp
./fow_cli demo --team 1 --out fog1.bmp              # та же карта глазами команды 1
./fow_cli bench --units 256                         # производительность (цель ТЗ: ≥ 1000 обновлений/с)
./fow_cli bench --towers 40 --no-cache              # то же без кэша зданий, для сравнения

./fow_cli brightness fog.bmp bright.bmp 40          # яркость
./fow_cli tint fog.bmp night.bmp 20 30 90 0.35      # тонирование цветом
./fow_cli overlay fog.bmp night.bmp mixed.bmp 0 0 0.5   # наложение изображений
```

Основные опции `demo` и `bench`:

| Опция | По умолчанию | Описание |
|---|---|---|
| `--teams N` | 2 | число команд (1–4) |
| `--units N` | 24 | юнитов на команду |
| `--towers N` | 3 | зданий на команду |
| `--steps N` | 300 | шагов моделирования (`demo`) |
| `--updates N` | 2000 | число обновлений (`bench`) |
| `--seed S` | 42 | зерно генерации карты |
| `--threads N` | 0 | потоков (0 — по числу ядер) |
| `--team T` | 0 | для какой команды рисовать кадр |
| `--scale S` | 3 | пикселей на клетку |
| `--out FILE` | fog.bmp | файл кадра |
| `--no-cache` | — | отключить кэш зданий |

Другие программы:

```bash
./build/release/bench/fow_bench          # полный набор бенчмарков
./build/release/tests/fow_tests          # unit-тесты
scripts/make_gif.sh fog.gif              # GIF-анимация (нужен ImageMagick)
```

Подробное описание — в [руководстве пользователя](docs/Руководство_пользователя.pdf).
