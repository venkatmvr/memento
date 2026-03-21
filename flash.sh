#!/usr/bin/env bash
# flash.sh — PicoMate C SDK build + flash tool
#
# Commands:
#   ./flash.sh              — build + flash via BOOTSEL (default)
#   ./flash.sh build        — build only, no flash
#   ./flash.sh server       — start food-manager API on :9091 in background
#   ./flash.sh help         — show this message
#
# Credentials (pass as env vars or they fall back to placeholders):
#   WIFI_SSID, WIFI_PASS, HOST_IP, HOST_PORT

set -euo pipefail
cd "$(dirname "$0")"

WIFI_SSID="${WIFI_SSID:-myssid}"
WIFI_PASS="${WIFI_PASS:-mypassword}"
HOST_IP="${HOST_IP:-192.168.1.100}"
HOST_PORT="${HOST_PORT:-9091}"
BOOTSEL_VOLUME="/Volumes/RPI-RP2"
SDK_PATH="$HOME/.pico-sdk/sdk/2.2.0"

# ─────────────────────────────────────────────────────────────────────────────

usage() {
  grep '^#' "$0" | sed 's/^# \?//'
  exit 0
}

build() {
  echo "==> Building picomate (Release)..."
  mkdir -p build
  cd build
  cmake .. \
      -DWIFI_SSID="$WIFI_SSID" \
      -DWIFI_PASS="$WIFI_PASS" \
      -DHOST_IP="$HOST_IP" \
      -DHOST_PORT="$HOST_PORT" \
      -DPICO_SDK_PATH="$SDK_PATH" \
      -DPICO_BOARD=pico_w \
      -DCMAKE_BUILD_TYPE=Release
  make -j"$(sysctl -n hw.logicalcpu 2>/dev/null || echo 4)"
  cd ..
  echo "    $(ls -lh build/picomate.uf2 | awk '{print $5, $9}')"
}

wait_for_bootsel() {
  if [ -d "${BOOTSEL_VOLUME}" ]; then return 0; fi
  echo ""
  echo "  *** BOOTSEL mode required ***"
  echo "  Hold BOOTSEL button, plug USB, then release."
  echo "  Waiting for ${BOOTSEL_VOLUME}..."
  echo ""
  while [ ! -d "${BOOTSEL_VOLUME}" ]; do sleep 0.5; printf "."; done
  echo ""
  sleep 1   # let macOS finish mounting
  echo "  Pico W detected."
}

flash_uf2() {
  wait_for_bootsel
  local uf2="build/picomate.uf2"
  echo "==> Flashing ${uf2}..."
  python3 - "${uf2}" "${BOOTSEL_VOLUME}" <<'FLASH_PY'
import sys, os
src, dst = sys.argv[1], os.path.join(sys.argv[2], os.path.basename(sys.argv[1]))
size = os.path.getsize(src)
written = 0
with open(src, 'rb') as fin, open(dst, 'wb') as fout:
    while True:
        data = fin.read(65536)
        if not data: break
        fout.write(data)
        written += len(data)
        print(f'\r  {written//1024}K / {size//1024}K ({written*100//size}%)', end='', flush=True)
    fout.flush(); os.fsync(fout.fileno())
print(f'\n  Write complete ({written} bytes).')
FLASH_PY
  for i in $(seq 1 10); do
    sleep 1
    if [ ! -d "${BOOTSEL_VOLUME}" ]; then
      echo "==> Done. Pico W rebooted."; return 0
    fi
  done
  echo "WARNING: volume still mounted after 10s — verify flash manually." >&2
}

# ─── Commands ────────────────────────────────────────────────────────────────

cmd="${1:-flash}"
shift || true

case "${cmd}" in
  flash)
    build
    flash_uf2
    ;;
  build)
    build
    ;;
  server)
    FOOD_DIR="${HOME}/projects/rust/food"
    LOG="${FOOD_DIR}/manager.log"
    if pgrep -f "food-manager" > /dev/null 2>&1; then
      echo "==> food-manager already running (PID $(pgrep -f food-manager))"
    else
      echo "==> Starting food-manager on :9091 (log: ${LOG})"
      (cd "${FOOD_DIR}" && cargo run --release -p food-manager >> "${LOG}" 2>&1) &
      disown
      sleep 2
      if pgrep -f "food-manager" > /dev/null 2>&1; then
        echo "==> food-manager started (PID $(pgrep -f food-manager))"
      else
        echo "ERROR: food-manager failed to start — check ${LOG}" >&2; exit 1
      fi
    fi
    ;;
  help|-h|--help)
    usage
    ;;
  *)
    echo "Unknown command: ${cmd}"
    usage
    ;;
esac
