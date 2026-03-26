#!/usr/bin/env bash
# flash.sh — Memento monorepo build + deploy tool
#
# Commands:
#   ./flash.sh              — build firmware + flash to Memento
#   ./flash.sh build        — build firmware only (no flash)
#   ./flash.sh monitor      — open serial monitor (Ctrl+] to exit)
#   ./flash.sh server       — start food-manager API server on :9091
#   ./flash.sh help         — show this message
#
# Firmware credentials (pass as env vars):
#   WIFI_SSID, WIFI_PASS, HOST_IP, HOST_PORT

set -uo pipefail
cd "$(dirname "$0")"
REPO_ROOT="$(pwd)"

WIFI_SSID="${WIFI_SSID:-myssid}"
WIFI_PASS="${WIFI_PASS:-mypassword}"
HOST_IP="${HOST_IP:-192.168.1.100}"
HOST_PORT="${HOST_PORT:-9091}"

# Source ESP-IDF if not already in PATH
if ! command -v idf.py &>/dev/null; then
    source ~/esp/esp-idf/export.sh 2>&1 || true
fi

if ! command -v idf.py &>/dev/null; then
    echo "ERROR: idf.py not found after sourcing export.sh" >&2
    exit 1
fi

# Auto-detect Memento USB port
PORT="${PORT:-}"
PORT=$(ls /dev/cu.usbmodem* 2>/dev/null | head -1 || true)
if [ -z "$PORT" ]; then
    PORT=$(ls /dev/cu.SLAB_USBtoUART* 2>/dev/null | head -1 || true)
fi

# ─────────────────────────────────────────────────────────────────────────────

usage() {
  grep '^#' "$0" | sed 's/^# \?//'
  exit 0
}

build() {
  echo "==> Building firmware (WIFI_SSID=${WIFI_SSID} HOST_IP=${HOST_IP})..."
  cd "${REPO_ROOT}/firmware"
  idf.py reconfigure || { echo "ERROR: reconfigure failed"; exit 1; }
  idf.py build       || { echo "ERROR: build failed"; exit 1; }
  cd "${REPO_ROOT}"
  echo "==> Build complete."
}

flash_esp() {
  if [ -z "$PORT" ]; then
    echo "ERROR: Memento not found. Plug it in and try again."
    echo "  Available ports: $(ls /dev/cu.* 2>/dev/null | tr '\n' ' ')"
    exit 1
  fi
  echo "==> Flashing to $PORT..."
  cd "${REPO_ROOT}/firmware"
  idf.py -p "$PORT" flash
  cd "${REPO_ROOT}"
}

# ─── Commands ────────────────────────────────────────────────────────────────

cmd="${1:-flash}"
shift || true

case "${cmd}" in
  flash)
    build
    flash_esp
    ;;
  build)
    build
    ;;
  monitor)
    if [ -z "$PORT" ]; then echo "ERROR: no port found"; exit 1; fi
    cd "${REPO_ROOT}/firmware"
    idf.py -p "$PORT" monitor
    cd "${REPO_ROOT}"
    ;;
  server)
    LOG="${REPO_ROOT}/server/manager.log"
    if pgrep -f "food-manager" > /dev/null 2>&1; then
      echo "==> food-manager already running (PID $(pgrep -f food-manager))"
    else
      echo "==> Starting food-manager on :9091 (log: ${LOG})"
      (cd "${REPO_ROOT}" && cargo run --release -p food-manager >> "${LOG}" 2>&1) &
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
