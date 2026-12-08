#ifndef BREAKER_CONTACTS_H
#define BREAKER_CONTACTS_H

#include <stdint.h>

#define COLLISION_SEPARATION 0.02f
#define COLLISION_TIME_EPS 0.000001f
#define COLLISION_VELOCITY_EPS 0.0001f
#define COLLISION_MAX_EVENTS 12
#define COLLISION_MAX_NORMALS 8

typedef struct {
    float time;
    float nx, ny;
    float depth;
} SweepHit;

uint8_t contact_circle_intersects_rect(float x, float y, float radius,
    float rx, float ry, float width, float height);

/* Rectangle coordinates are stationary in the caller's reference frame.
 * For a moving paddle, pass ball velocity relative to the paddle. */
uint8_t contact_sweep_circle_rect(float x, float y, float vx, float vy,
                                  float radius, float rx, float ry,
                                  float width, float height, float limit,
                                  SweepHit *hit);
uint8_t contact_overlap_circle_rect(float x, float y, float vx, float vy,
                                    float radius, float rx, float ry,
                                    float width, float height, SweepHit *hit);
void contact_reflect(float *vx, float *vy, float nx, float ny);
float contact_time_slop(float vx, float vy);

#endif
