# Unix System Resource Monitor — Batch F3

A terminal-based Linux resource monitor written in C++ using `/proc`, POSIX APIs and ncurses.

## Features
- CPU utilization from `/proc/stat`
- RAM usage from `/proc/meminfo`
- Root filesystem usage through `statvfs`
- Running process list with PID, name, state, CPU percentage and resident memory
- CPU or memory based process ranking
- Threshold labels: LOW (<30%), NORMAL (30–<70%), HIGH (70–<90%), CRITICAL (>=90%)
- Configurable refresh interval (1–10 seconds)
- Optional CSV snapshots in `resource_log.csv`

## Requirements
Ubuntu/Linux, g++, make, and ncurses development headers.

## Install and build
```bash
sudo apt update
sudo apt install build-essential libncurses-dev
make
```

## Run
```bash
./resource_monitor
```

## Keyboard controls
- `C`: sort processes by CPU
- `M`: sort processes by resident memory
- `+` / `-`: increase/decrease refresh interval
- `L`: toggle CSV logging
- `Q`: quit

The program reads Linux kernel information exposed through `/proc`. It does not change system settings or terminate processes.
