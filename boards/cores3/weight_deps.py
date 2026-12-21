Import("env")
env.Depends("$BUILD_DIR/src/weights.S.o", [
    env.File("../../work/" + name) for name in
    ("tts.raw", "yomi-active.raw", "decoder.bin", "stage.lzma", "voice.h")
])

# Keep build-machine paths out of __FILE__ in Arduino and library diagnostics.
from pathlib import Path

framework = Path(env.PioPlatform().get_package_dir("framework-arduinoespressif32"))
for folder, label in [(framework, "arduino"), (Path(env.subst("$PROJECT_DIR")), "cores3"),
                      (Path(env.subst("$PROJECT_LIBDEPS_DIR")), "libraries")]:
    env.Append(CCFLAGS=[f"-fmacro-prefix-map={folder.resolve()}={label}"])

# The initial OTA selector must come from the same framework as the bootloader.
selector = Path(env.subst("$BUILD_DIR")) / "boot_app0.bin"
selector.parent.mkdir(parents=True, exist_ok=True)
payload = (framework / "tools/partitions/boot_app0.bin").read_bytes()
if not selector.exists() or selector.read_bytes() != payload:
    selector.write_bytes(payload)
