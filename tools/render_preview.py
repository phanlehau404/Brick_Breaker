"""Compile and render the real game UI. Requires GCC and Pillow on the host.

Run from any directory: python tools/render_preview.py
Generated files stay in build/ui-preview, outside the firmware source tree.
"""
from pathlib import Path
import shutil
import subprocess

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "ui-preview"
OUT.mkdir(parents=True, exist_ok=True)
gcc = shutil.which("gcc")
if not gcc:
    raise SystemExit("GCC is required to run the UI renderer.")
sound_exe = OUT / "check-buzzer.exe"
subprocess.run([
    gcc, "-std=c11", "-Wall", "-Wextra", "-Werror",
    "-include", str(ROOT / "tools/buzzer_host.h"), "-I", str(ROOT / "Core/Inc"),
    str(ROOT / "tools/check_buzzer.c"), str(ROOT / "Core/Src/buzzer.c"),
    "-o", str(sound_exe),
], check=True)
subprocess.run([str(sound_exe), str(OUT / "sound-trace.csv")], check=True)
button_exe = OUT / "check-buttons.exe"
subprocess.run([
    gcc, "-std=c11", "-Wall", "-Wextra", "-Werror",
    "-include", str(ROOT / "tools/buttons_host.h"), "-I", str(ROOT / "Core/Inc"),
    str(ROOT / "tools/check_buttons.c"), str(ROOT / "Core/Src/button.c"),
    "-o", str(button_exe),
], check=True)
subprocess.run([str(button_exe)], check=True)
lcd_exe = OUT / "check-lcd.exe"
subprocess.run([
    gcc, "-std=c11", "-Wall", "-Wextra", "-Werror",
    "-include", str(ROOT / "tools/lcd_host.h"), "-I", str(ROOT / "Core/Inc"),
    str(ROOT / "tools/check_lcd.c"), str(ROOT / "Core/Src/lcd.c"),
    "-o", str(lcd_exe),
], check=True)
subprocess.run([str(lcd_exe)], check=True)
exe = OUT / "ui-preview.exe"
subprocess.run([
    gcc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-Wno-sign-compare",
    "-include", str(ROOT / "tools/sensor_host.h"), "-I", str(ROOT / "Core/Inc"),
    str(ROOT / "tools/ui_preview.c"), str(ROOT / "Core/Src/breaker_render.c"),
    str(ROOT / "tools/check_collisions.c"),
    str(ROOT / "Core/Src/breaker_session.c"),
    str(ROOT / "Core/Src/sensor.c"),
    str(ROOT / "Core/Src/breaker_runtime.c"), str(ROOT / "Core/Src/software_timer.c"),
    str(ROOT / "Core/Src/breaker_contacts.c"), str(ROOT / "Core/Src/breaker_motion.c"),
    "-lm", "-o", str(exe),
], check=True)
subprocess.run([str(exe), str(OUT)], check=True)

names = ["01-start", "02-ready", "03-playing", "04-paused", "05-results",
         "06-no-lives", "07-new-game", "08-powerups"]
labels = ["START", "LIFE LOST / READY", "PLAY / BTN 1 + 2", "BTN 1 / PAUSE",
          "BTN 2 / END RUN", "NO LIVES / RESULTS", "BTN 3 / NEW GAME",
          "POWER-UPS / 3 BALLS"]
sheet = Image.new("RGB", (4 * 272 + 24, 790), "#080c18")
draw = ImageDraw.Draw(sheet)
font = ImageFont.load_default(size=15)
draw.text((24, 15), "NEON BREAKER   /   STM32 LCD 240 x 320   /   TARGET 50 HZ", fill="#e8f4ff", font=font)
for i, (name, label) in enumerate(zip(names, labels)):
    with Image.open(OUT / (name + ".ppm")) as screen:
        screen.save(OUT / (name + ".png"))
        x, y = 24 + (i % 4) * 272, 51 + (i // 4) * 382
        sheet.paste(screen, (x, y))
        draw.text((x, y + 329), label, fill="#88a0b8", font=font)
sheet.save(OUT / "overview.png")
controls = Image.new("RGB", (3 * 272 + 24, 400), "#080c18")
draw = ImageDraw.Draw(controls)
draw.text((24, 15), "NEW CONTROLS   /   BTN 1 - 2 - 3", fill="#e8f4ff", font=font)
for i, index in enumerate([3, 4, 6]):
    x = 24 + i * 272
    with Image.open(OUT / (names[index] + ".png")) as screen:
        controls.paste(screen, (x, 51))
    draw.text((x, 380), labels[index], fill="#88a0b8", font=font)
controls.save(OUT / "controls-preview.png")
reveal_frames = []
for frame in range(19):
    with Image.open(OUT / f"reveal-{frame:02d}.ppm") as screen:
        reveal_frames.append(screen.convert("RGB"))
durations = [40] * 19  # Each captured frame covers two 20 ms updates.
durations[0], durations[-1] = 400, 1000
reveal_frames[0].save(OUT / "brick-reveal.gif", save_all=True,
                      append_images=reveal_frames[1:], duration=durations,
                      loop=0, disposal=2)
reveal_sheet = Image.new("RGB", (3 * 272 + 24, 790), "#080c18")
draw = ImageDraw.Draw(reveal_sheet)
draw.text((24, 15), "BRICK REVEAL   /   TOP TO BOTTOM   /   0.72 SECONDS", fill="#e8f4ff", font=font)
for index, frame in enumerate([0, 2, 5, 9, 14, 18]):
    x, y = 24 + (index % 3) * 272, 51 + (index // 3) * 382
    reveal_sheet.paste(reveal_frames[frame], (x, y))
    draw.text((x, y + 329), f"{frame * 2 / 50:.2f} s", fill="#88a0b8", font=font)
reveal_sheet.save(OUT / "brick-reveal.png")
print(f"Preview: {OUT / 'overview.png'}")
