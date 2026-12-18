#!/usr/bin/env bash
# Полная синхронизация исходников на Raspberry Pi.
# Использование: ./scripts/sync.sh [pi_user@host]
set -euo pipefail

PI="${1:-pi@172.20.10.14}"
ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

echo "Источник: $ROOT"
echo "Приёмник: $PI:~/robotcar"
echo

rsync -avR --delete \
  --exclude '.git' \
  --exclude 'build-desktop' \
  --exclude 'build-robot' \
  --exclude '.DS_Store' \
  \
  CMakeLists.txt README.md \
  common \
  config \
  robot \
  desktop \
  scripts \
  "$PI:~/robotcar/"

echo
echo "Готово. Сборка на расбе:"
echo "  cd ~/robotcar && cmake --build build-robot -j2"
echo "  sudo ./build-robot/robot/robotcar config/config.json"
