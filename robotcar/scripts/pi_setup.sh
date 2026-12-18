#!/usr/bin/env bash
# Полное восстановление Raspberry Pi после переустановки SD-карты.
# Запускать на Pi из корня проекта:  sudo bash scripts/pi_setup.sh
# Идемпотентно: можно запускать повторно.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PIGPIO_TAG="v79"
PIGPIO_PREFIX="/usr/local"

say() { echo -e "\n=== $* ==="; }

# ---------------------------------------------------------------- 1. пакеты
say "1/6 Базовые пакеты"
export DEBIAN_FRONTEND=noninteractive
sudo apt-get update
sudo apt-get install -y --no-install-recommends \
    build-essential cmake pkg-config git rsync ca-certificates \
    qt6-base-dev libopencv-dev python3-pip

# --------------------------------------------------------------- 2. pigpio
say "2/6 pigpio (GPIO)"
install_pigpio_pc() {
    # Сборка из исходников не ставит pkg-config-файл — создаём его руками.
    sudo mkdir -p "${PIGPIO_PREFIX}/lib/pkgconfig"
    sudo tee "${PIGPIO_PREFIX}/lib/pkgconfig/pigpio.pc" >/dev/null <<'EOF'
prefix=/usr/local
exec_prefix=${prefix}
libdir=${exec_prefix}/lib
includedir=${prefix}/include

Name: pigpio
Description: Raspberry Pi GPIO library
Version: 79
Libs: -L${libdir} -lpigpio
Cflags: -I${includedir}
EOF
    sudo ldconfig
}

if pkg-config --exists pigpio; then
    echo "pigpio уже установлен: $(pkg-config --modversion pigpio)"
elif [ -f "${PIGPIO_PREFIX}/lib/libpigpio.so" ]; then
    echo "Библиотека уже собрана, добавляем pkg-config-файл"
    install_pigpio_pc
else
    if [ ! -d /tmp/pigpio ]; then
        sudo rm -rf /tmp/pigpio
        git clone --depth 1 -b "$PIGPIO_TAG" https://github.com/joan2937/pigpio /tmp/pigpio
    fi
    sudo make -C /tmp/pigpio -j"$(nproc)"
    sudo make -C /tmp/pigpio install
    sudo ldconfig
    install_pigpio_pc
fi
echo "pigpio: $(pkg-config --modversion pigpio) ($(pkg-config --libs pigpio))"

# ВАЖНО: демон pigpiod НЕ включаем — приложение само вызывает gpioInitialise()
# (прямой режим). Одновременная работа демона и библиотеки ломает GPIO.

# --------------------------------------------------------------- 3. камера
say "3/6 Камера"
CAM_TOOL=""
for t in rpicam-vid libcamera-vid raspivid; do
    if command -v "$t" >/dev/null 2>&1; then CAM_TOOL="$t"; break; fi
done
if [ -z "$CAM_TOOL" ]; then
    sudo apt-get install -y rpicam-apps || true
    for t in rpicam-vid libcamera-vid raspivid; do
        if command -v "$t" >/dev/null 2>&1; then CAM_TOOL="$t"; break; fi
    done
fi
if [ -n "$CAM_TOOL" ]; then
    echo "Инструмент захвата: $CAM_TOOL"
    ls -l /dev/video* 2>/dev/null || echo "нет /dev/video* — проверь подключение камеры"
else
    echo "ВНИМАНИЕ: не найдено ни rpicam-vid, ни libcamera-vid, ни raspivid."
    echo "  sudo apt install -y rpicam-apps"
    echo "  sudo raspi-config                        # Interface Options -> Camera -> Enable"
fi

# ---------------------------------------------------------------- 4. сборка
say "4/6 Сборка robotcar"
cd "$ROOT"
cmake -B build-robot -DBUILD_DESKTOP=OFF -DBUILD_ROBOT=ON
cmake --build build-robot -j"$(nproc)"

# --------------------------------------------------------------- 5. сервис
say "5/6 systemd-юнит robotcar.service"
sudo tee /etc/systemd/system/robotcar.service >/dev/null <<EOF
[Unit]
Description=RobotCar robot daemon
After=network-online.target
Wants=network-online.target

[Service]
Type=simple
User=root
WorkingDirectory=$ROOT
ExecStart=$ROOT/build-robot/robot/robotcar $ROOT/config/config.json
Restart=on-failure
RestartSec=3
StandardOutput=append:/var/log/robotcar.out
StandardError=append:/var/log/robotcar.out

[Install]
WantedBy=multi-user.target
EOF
sudo systemctl daemon-reload
sudo systemctl enable robotcar.service
sudo systemctl restart robotcar.service
sleep 2

# ---------------------------------------------------------------- 6. проверка
say "6/6 Проверка"
# Скрипт часто запускают через sudo — возвращаем владельца пользователю,
# иначе следующая обычная пересборка упрётся в "Permission denied".
sudo chown -R "$(id -u):$(id -g)" "$ROOT" 2>/dev/null || true
systemctl is-enabled robotcar.service || true
systemctl is-active  robotcar.service || true
ss -ltn | grep -E '5051|5052|5053' || echo "порты не слушаются — смотри лог"
sudo tail -n 25 /var/log/robotcar.log 2>/dev/null || true

say "Готово"
echo "Логи:   sudo journalctl -u robotcar -f"
echo "Лог-файл: sudo tail -f /var/log/robotcar.log"
echo "Остановить: sudo systemctl stop robotcar"
