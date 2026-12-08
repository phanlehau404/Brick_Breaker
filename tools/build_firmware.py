"""Build the STM32 firmware without an IDE. Requires GNU Tools for STM32.

python tools/build_firmware.py [--toolchain PATH_TO_BIN_DIRECTORY]
ARM_GCC_BIN, PATH, and the standard Windows STM32CubeIDE installs are searched.
The project name in .project determines the build directory and artifact names.
"""
from pathlib import Path
import argparse
import os
import shutil
import subprocess
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]


def find_compiler(directory):
    if directory:
        for name in ("arm-none-eabi-gcc.exe", "arm-none-eabi-gcc"):
            candidate = Path(directory) / name
            if candidate.is_file():
                return candidate.resolve()
        raise SystemExit(f"ARM GCC was not found in {directory}")
    installed = shutil.which("arm-none-eabi-gcc")
    if installed:
        return Path(installed).resolve()
    if os.name == "nt":
        candidates = sorted(Path("C:/ST").glob(
            "STM32CubeIDE_*/STM32CubeIDE/plugins/"
            "com.st.stm32cube.ide.mcu.externaltools.gnu-tools-for-stm32.*/"
            "tools/bin/arm-none-eabi-gcc.exe"), reverse=True)
        if candidates:
            return candidates[0]
    raise SystemExit("Install GNU Tools for STM32 or pass --toolchain PATH_TO_BIN.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--toolchain", default=os.environ.get("ARM_GCC_BIN"))
    args = parser.parse_args()
    compiler = find_compiler(args.toolchain)
    executable_suffix = compiler.suffix

    def companion(name):
        return str(compiler.parent / ("arm-none-eabi-" + name + executable_suffix))

    project_name = ET.parse(ROOT / ".project").findtext("name")
    if not project_name or Path(project_name).name != project_name or project_name in {".", ".."}:
        raise SystemExit("The .project file must contain a valid project name.")
    output = ROOT / "build" / project_name
    output.mkdir(parents=True, exist_ok=True)
    sources = (sorted((ROOT / "Core/Src").glob("*.c")) +
               sorted((ROOT / "Drivers/STM32F4xx_HAL_Driver/Src").glob("*.c")) +
               sorted((ROOT / "Core/Startup").glob("*.s")))
    architecture = ["-mcpu=cortex-m4", "-mthumb", "-mfpu=fpv4-sp-d16", "-mfloat-abi=hard"]
    includes = ["Core/Inc", "Drivers/STM32F4xx_HAL_Driver/Inc",
                "Drivers/STM32F4xx_HAL_Driver/Inc/Legacy", "Drivers/CMSIS/Include",
                "Drivers/CMSIS/Device/ST/STM32F4xx/Include"]
    options = [*architecture, "-std=gnu11", "-Os", "-Wall", "-ffunction-sections",
               "-fdata-sections", "-fstack-usage", "-DUSE_HAL_DRIVER", "-DSTM32F407xx",
               *["-I" + str(ROOT / directory) for directory in includes]]
    log_path = output / "build.log"
    with log_path.open("w", encoding="utf-8") as log:
        def run(command):
            result = subprocess.run(command, stdout=log, stderr=subprocess.STDOUT)
            if result.returncode:
                log.flush()
                print(log_path.read_text(encoding="utf-8")[-8000:])
                raise SystemExit(f"Build failed; see {log_path}")

        objects = []
        for source in sources:
            obj = (output / "obj" / source.relative_to(ROOT)).with_suffix(".o")
            obj.parent.mkdir(parents=True, exist_ok=True)
            run([str(compiler), *options, "-c", str(source), "-o", str(obj)])
            objects.append(str(obj))

        elf = output / (project_name + ".elf")
        run([str(compiler), *architecture, *objects,
             "-T" + str(ROOT / "STM32F407ZGTX_FLASH.ld"),
             "--specs=nano.specs", "--specs=nosys.specs", "-Wl,--gc-sections",
             "-Wl,-Map=" + str(elf.with_suffix(".map")),
             "-Wl,--start-group", "-lc", "-lm", "-Wl,--end-group", "-o", str(elf)])
        run([companion("objcopy"), "-O", "binary", str(elf), str(elf.with_suffix(".bin"))])
    diagnostics = log_path.read_text(encoding="utf-8").strip()
    if diagnostics:
        print(diagnostics)
    print(f"Firmware built from {len(sources)} source files: {elf}")
    subprocess.run([companion("size"), str(elf)], check=True)


if __name__ == "__main__":
    main()
