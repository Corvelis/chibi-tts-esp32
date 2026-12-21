#!/usr/bin/env bash
# Isolate ESP-IDF and its Python environment from the PlatformIO installation.
set -euo pipefail
: "${RUNNER_TEMP:?set RUNNER_TEMP to a temporary directory}"
export PLATFORMIO_CORE_DIR="$RUNNER_TEMP/pio-idf"
export IDF_PATH="$PLATFORMIO_CORE_DIR/packages/framework-espidf"
export IDF_TOOLS_PATH="$RUNNER_TEMP/tools-idf" ESP_IDF_VERSION=6.0
export IDF_COMPONENT_CACHE_PATH="$RUNNER_TEMP/components-idf"
export IDF_PYTHON_ENV_PATH="$RUNNER_TEMP/python-idf"
pio pkg install -g -t platformio/framework-espidf@4.60000.0
python -m venv "$IDF_PYTHON_ENV_PATH"
source "$IDF_PYTHON_ENV_PATH/bin/activate"
python "$IDF_PATH/tools/idf_tools.py" install riscv32-esp-elf esp-rom-elfs
constraints="$IDF_TOOLS_PATH/espidf.constraints.v6.0.txt"
curl -fsSL --retry 2 https://dl.espressif.com/dl/esp-idf/espidf.constraints.v6.0.txt -o "$constraints"
python -m pip install -r "$IDF_PATH/tools/requirements/requirements.core.txt" -c "$constraints"
compilers=("$IDF_TOOLS_PATH"/tools/riscv32-esp-elf/*/riscv32-esp-elf/bin)
roms=("$IDF_TOOLS_PATH"/tools/esp-rom-elfs/*)
export ESP_ROM_ELF_DIR="${roms[0]}"
export PATH="$IDF_PATH/tools:${compilers[0]}:$PATH"
python "$IDF_PATH/tools/idf.py" -C boards/corep4x build
