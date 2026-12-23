#!/usr/bin/env bash
# Анимация тумана войны: серия кадров `fow_cli demo` с растущим числом шагов,
# склеенная в GIF. Работает потому, что demo детерминирован: при одинаковом
# --seed юниты каждый раз двигаются одинаково.
#
# Использование:
#   scripts/make_gif.sh [OUT.gif] [опции demo...]
#
# Примеры:
#   scripts/make_gif.sh                         # fog.gif, команда 0
#   scripts/make_gif.sh team1.gif --team 1      # глазами команды 1
#   STEPS=1000 EVERY=20 scripts/make_gif.sh long.gif --units 40 --seed 7
#
# Параметры через переменные окружения:
#   STEPS  последний шаг моделирования   (по умолчанию 600)
#   EVERY  шаг между кадрами             (10)
#   SCALE  пикселей на клетку карты       (2)
#   DELAY  пауза между кадрами, 1/100 с   (8)
#   HOLD   показ финального кадра, 1/100 с (150)
#   FOW_CLI путь к fow_cli               (build/release/apps/fow_cli/fow_cli)
# Опции --steps, --scale и --out передавать не нужно: их задаёт сам скрипт.
# Финальный кадр идёт в GIF первым и держится HOLD: программы, которые не
# проигрывают анимацию (редактор слайдов, превью), показывают полную карту,
# а при воспроизведении цикл замыкается без скачка: ... -> STEPS -> EVERY -> ...
# Требуется ImageMagick (magick или convert).
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cli="${FOW_CLI:-$root/build/release/apps/fow_cli/fow_cli}"
steps="${STEPS:-600}"
every="${EVERY:-10}"
scale="${SCALE:-2}"
delay="${DELAY:-8}"
hold="${HOLD:-150}"

out="fog.gif"
if [[ $# -gt 0 && "$1" != --* ]]; then
  out="$1"
  shift
fi

if [[ ! -x "$cli" ]]; then
  echo "fow_cli not found: $cli" >&2
  echo "build it first: cmake --workflow --preset release" >&2
  exit 1
fi
if command -v magick >/dev/null; then
  im=(magick)
elif command -v convert >/dev/null; then
  im=(convert)
else
  echo "ImageMagick is required (magick or convert)" >&2
  exit 1
fi

frames="$(mktemp -d)"
trap 'rm -rf "$frames"' EXIT

list=()
for ((s = every; s <= steps; s += every)); do
  list+=("$(printf '%s/frame_%06d.bmp' "$frames" "$s")")
  "$cli" demo "$@" --steps "$s" --scale "$scale" --out "${list[-1]}" >/dev/null
  printf '\rframes: %d/%d' "${#list[@]}" $((steps / every))
done
echo
if [[ ${#list[@]} -eq 0 ]]; then
  echo "no frames: STEPS must be >= EVERY" >&2
  exit 2
fi

# Сначала финальный кадр (HOLD), затем вся последовательность без него.
"${im[@]}" -loop 0 -delay "$hold" "${list[-1]}" -delay "$delay" "${list[@]:0:${#list[@]}-1}" "$out"
echo "animation written to $out"
