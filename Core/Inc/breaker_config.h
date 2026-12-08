#ifndef BREAKER_CONFIG_H
#define BREAKER_CONFIG_H

/* Board layout and gameplay tuning; all velocities are pixels/second. */
#define SCREEN_WIDTH 240
#define SCREEN_HEIGHT 320
#define UI_BAR_HEIGHT 30
#define BRICK_GAP 2

#define BRICK_ROWS 6
#define BRICK_COLS 7
#define BRICK_WIDTH 32
#define BRICK_HEIGHT 16
#define BRICK_ROW_REVEAL_SECONDS 0.12f

#define PADDLE_WIDTH 70
#define PADDLE_HEIGHT 10

#define BALL_RADIUS (7.0f * 1.20f)
#define MAX_BALLS 3

#define INITIAL_LIVES 3
#define MAX_LIVES 3
#define MAX_SIZE_STACKS 2
#define MAX_SPEED_STACKS 2

/* Physical BTN labels are one-based; button_clicked IDs are zero-based. */
#define GAME_BUTTON_PAUSE 0
#define GAME_BUTTON_END 1
#define GAME_BUTTON_NEW 2
#define GAME_BUTTON_POT_MODE 4 /* Logic BTN 5; screen label stays BTN 4. */
#define GAME_BUTTON_LEFT 8  /* Physical BTN 9 */
#define GAME_BUTTON_RIGHT 10 /* Physical BTN 11 */

#define BALL_BASE_SPEED_MULT 1.20f
#define BALL_SPEED_SCALE (1.15f * 0.90f * BALL_BASE_SPEED_MULT)
#define BALL_PADDLE_X_LIMIT (146.3f * BALL_BASE_SPEED_MULT) // Horizontal rebound at paddle edges, before bonuses.
#define BALL_LAUNCH_X_MAX (60.0f * BALL_SPEED_SCALE)
#define BALL_SPLIT_X_OFFSET (15.0f * BALL_SPEED_SCALE)
#define BALL_MIN_PLAY_SPEED 130.0f
/* sin(20 degrees): prevent nearly horizontal, prolonged side-wall rallies. */
#define BALL_MIN_VERTICAL_RATIO 0.3420201433f
#define BALL_LEVEL_SPEED_MULT 1.15f
#define BALL_GROW_MULT 1.20f
#define BALL_POWER_SPEED_MULT 1.10f
#define GAME_TARGET_FPS 50
#define GAME_FRAME_DT (1.0f / GAME_TARGET_FPS)
#define PADDLE_MAX_SPEED 240.0f
#define PADDLE_ACCELERATION 6000.0f
#define PADDLE_BRAKING 12000.0f


// --- Macro for clamping values ---
#define CLAMP(val, min, max) ((val) < (min) ? (min) : ((val) > (max) ? (max) : (val)))


#endif
