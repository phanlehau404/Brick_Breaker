# NeonBreaker

Firmware game Brick Breaker for the BKIT-ARM4 board with STM32F407 and a
240 x 320 RGB565 LCD. The game provides two paddle-control modes, multi-hit
bricks, special rewards, continuous collision detection, and arcade sound.

## Choose a control mode

| Initial-screen label | Action | Firmware input |
| --- | --- | --- |
| BTN 1 / BUTTON | Use BTN 7 (left) and BTN 9 (right) | IDs 8 and 10 for movement |
| BTN 4 / KNOB | Use the potentiometer | Selection uses logic BTN 5, ID 4 |

Press the board's RESET button to return to mode selection. BTN 3 starts a
new run in the selected mode.

The potentiometer uses PC1 / ADC1 channel 11. The 20%-80% ADC range maps to
the full paddle travel: values at or below 819 reach the left edge, and
values at or above 3276 reach the right edge. DMA acquires samples at a
1 ms service interval. Position filtering and a deadband suppress jitter.
See [potentiometer input](docs/potentiometer-input.md).

## Play

- Each run starts with 3 lives, 1 ball, 0 points, level 1 and 42 bricks (6 x 7).
- Press a direction button, or turn the knob in potentiometer mode, to launch.
- BTN 1 pauses with a small card over the frozen playfield. BTN 1 or a fresh
  paddle-control action resumes the same run. Release a direction held through
  pause before pressing it again.
- BTN 2 ends the run during play and opens the results screen.
- BTN 3 on the results screen resets score, lives, level, balls and rewards.
- Destroying a brick awards 10 points; surviving hits do not award points.
- Clearing all bricks advances the level. Losing all balls costs one life.

![Game screens](docs/ui-preview.png)

## Bricks and rewards

Durability and special effects are generated independently.

| Probability | Hits required | Color |
| --- | --- | --- |
| 60% | 1 | Cyan |
| 20% | 2 | Amber |
| 20% | 3 | Purple |

Hits reduce durability and update the color to match the remaining hit count.
Surviving bricks flash a white border for 100 ms. Simultaneous ball impacts
count individually, while destruction pays its reward only once.

| Effect | Probability | Reward on destruction |
| --- | --- | --- |
| None | 65% | Points |
| Ball | 7.5% | One extra ball, maximum 3 |
| Plus | 7.5% | One extra life, maximum 3 |
| Ball with plus | 10% | Enlarge the collecting ball by 20%, at most twice |
| Lightning | 10% | Accelerate all balls by 10%, at most twice |

Bricks reveal from top to bottom over 0.72 seconds. Incoming rows only become
collidable once fully revealed. Probabilities apply to generation, so exact
counts vary between boards.

## Movement, display and sound

The simulation targets 50 updates per second. The ball-speed floor is
130 px/s before level/reward multipliers. Each level increases speed by 15%.
A 20-degree minimum angle prevents prolonged horizontal rallies. Swept
circle/rectangle collision tests account for the moving paddle, rounded
brick corners and multiple contacts within an update.

Button movement uses a 240 px/s paddle limit, acceleration, braking and
fractional positions. Inputs are scanned every 5 ms with three stable samples
required for a state change; brief taps are buffered.

The LCD renderer composes 240 x 16 pixel RAM tiles before transmitting them.
Dirty regions restore backgrounds and overlapping sprites together. The
180 x 80 pixel pause-card region is restored on resume. Hardware TE/VSYNC
synchronization is not configured.

Twelve nonblocking audio cues distinguish launch, paddle contact, tough-brick
hits, destruction, rewards, levels, life loss, results and pause/resume.
See [sound design](docs/sound-design.md).

## Code organization

| Module | Responsibility |
| --- | --- |
| `breaker_config.h` | Layout, input, movement and reward settings |
| `breaker_model.h` | Shared game-state types |
| `breaker_runtime.c/.h` | Mode selection, controls and update orchestration |
| `breaker_session.c/.h` | Run setup, boards, durability, levels and rewards |
| `breaker_motion.c/.h` | World stepping and collision response |
| `breaker_contacts.c/.h` | Collision geometry and vector reflection |
| `breaker_render.c/.h` | Scene composition, pause card and dirty regions |
| `breaker_palette.h` | RGB565 colors |
| `sensor.c/.h` | Potentiometer acquisition through ADC/DMA |
| `buzzer.c/.h` | Prioritized sound sequencer |
| `button.c/.h` | SPI input decoding, debounce and buffered events |

Headers live in `Core/Inc`, implementations in `Core/Src`. `main.c` initializes
board peripherals and runs the game loop. [Module notes](docs/code-organization.md)
provide more detail. The source tree and build scripts are self-contained in
this directory.

## Build and verify

```sh
python tools/render_preview.py
python tools/render_sound_preview.py
python tools/build_firmware.py
```

Host checks require GCC, Python and Pillow. Firmware builds require GNU Tools
for STM32; pass `--toolchain PATH_TO_BIN` or set `ARM_GCC_BIN` if necessary.
The firmware project is `NeonBreaker`, configured by `NeonBreaker.ioc` and the
STM32CubeIDE project files. Script outputs are in `build/NeonBreaker`:
`NeonBreaker.elf`, `NeonBreaker.bin`, `NeonBreaker.map` and build diagnostics.
The CubeIDE Debug target produces `Debug/NeonBreaker.elf`.

Tests cover button decoding, ADC/DMA acquisition and recovery, mode selection,
brick durability and rewards, collisions, pause-card restoration, LCD tile
composition and sound sequencing. Generated images and audio previews remain
in `build`. Host tests do not replace checking the display, inputs and buzzer
on the board.

## Platform components and licenses

The project uses STM32 HAL/CMSIS and generated MCU startup/peripheral code.
Their license files are under `Drivers`; notices for code and font resources
remain with the corresponding files. These platform components are included
locally and do not require another game project to build.
