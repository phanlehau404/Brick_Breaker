#ifndef BREAKER_MODEL_H
#define BREAKER_MODEL_H

#include <stdint.h>
#include "breaker_config.h"

typedef enum { CONTROL_BUTTONS, CONTROL_POTENTIOMETER } PaddleControl;

// Enum for Game Status
typedef enum {
    GAME_START_SCREEN,
    GAME_PLAYING,
    GAME_PAUSED,
    GAME_OVER
} BreakerMode;

typedef enum {
    GAME_END_NO_LIVES,
    GAME_END_BY_PLAYER
} BreakerEndReason;

// Enum for brick state
typedef enum {
    BRICK_STATE_INCOMING,   // hidden or being revealed from top to bottom
    BRICK_STATE_ACTIVE,     // ready for collision
    BRICK_STATE_DESTROYED
} BrickPhase;

// Enum for special brick types
typedef enum {
    BRICK_SPECIAL_NONE,
    BRICK_SPECIAL_BALL,
    BRICK_SPECIAL_PLUS,
    BRICK_SPECIAL_GROW,
    BRICK_SPECIAL_SPEED
} BrickEffect;

// Structure for a single brick
typedef struct {
    uint16_t x;
    int16_t y;
    uint16_t width, height;
    uint16_t color;
    BrickPhase state;
    BrickEffect special;
    uint8_t hits_left;
    float hit_flash;
    uint8_t reveal_height;  // Visible pixels, from the brick's top edge downward.
} BreakerBrick;

// Structure for the ball
typedef struct {
    float x, y;
    float prev_x, prev_y; // Preserve fractional pixels between frames.
    float dx, dy;        // Pixels per second, including fractional speed boosts.
    uint16_t color;
    float radius;
    float prev_radius;    // Erase the old size after a growth power-up.
    float speed_scale;    // Level and global speed bonuses, retained on rebound.
    uint8_t size_stacks;  // Local to this ball, never copied to a new ball.
} BreakerBall;

// Structure for the paddle
typedef struct {
    float x; // Preserve fractional movement between frames.
    uint16_t y;
    float prev_x;
    uint16_t width;
    uint16_t height;
    uint16_t color;
    float velocity; // Pixels per second; acceleration/braking are time based.
} BreakerPaddle;

// Structure for the entire game state
typedef struct {
    BreakerBrick bricks[BRICK_ROWS][BRICK_COLS];
    BreakerBall balls[MAX_BALLS];
    uint8_t ball_count;
    BreakerPaddle paddle;
    uint32_t score;
    uint8_t lives;
    uint8_t level;
    uint8_t speed_stacks; // Global to the run; new balls also receive this bonus.
    float brick_reveal_elapsed;
    uint8_t brick_dropping;
    BreakerMode status;
    BreakerEndReason end_reason;
    uint8_t waiting_for_launch;
    uint8_t launch_armed; // Require released direction keys before a fresh launch.
    uint8_t show_new_game_screen;
    PaddleControl control;
    uint16_t pot_sample;
    uint8_t pot_valid;
    float pot_anchor;
    int8_t resume_direction; // Carry a brief resume tap to the next game update.
} BreakerState;


#endif
