#include "breaker_contacts.h"
#include <math.h>

static float clampf(float value, float lo, float hi) {
    return fminf(fmaxf(value, lo), hi);
}

uint8_t contact_circle_intersects_rect(float x, float y, float radius,
                          float rx, float ry, float width, float height) {
    float dx = x - clampf(x, rx, rx + width);
    float dy = y - clampf(y, ry, ry + height);
    return dx * dx + dy * dy < radius * radius;
}

float contact_time_slop(float vx, float vy) {
    return fminf(COLLISION_TIME_EPS, COLLISION_SEPARATION * 0.25f /
                 fmaxf(1.0f, fabsf(vx) + fabsf(vy)));
}

uint8_t contact_overlap_circle_rect(float x, float y, float vx, float vy,
                                    float radius, float rx, float ry,
                                    float width, float height, SweepHit *hit) {
    float dx = x - clampf(x, rx, rx + width);
    float dy = y - clampf(y, ry, ry + height);
    float distance2 = dx * dx + dy * dy;
    if (radius <= 0 || distance2 > radius * radius + 0.00001f) return 0;
    hit->time = 0;
    if (distance2 > 0.0000001f) {
        float distance = sqrtf(distance2);
        hit->nx = dx / distance;
        hit->ny = dy / distance;
        hit->depth = fmaxf(radius - distance, 0);
    } else {
        /* An embedded center exits through its nearest face. Direction breaks
         * ties so contact resolution does not depend on rectangle traversal. */
        const float distances[4] = {x - rx, rx + width - x, y - ry, ry + height - y};
        const float nx[4] = {-1, 1, 0, 0};
        const float ny[4] = {0, 0, -1, 1};
        int face = 0;
        for (int i = 1; i < 4; ++i) {
            float dot = vx * nx[i] + vy * ny[i];
            float best_dot = vx * nx[face] + vy * ny[face];
            if (distances[i] < distances[face] - 0.00001f ||
                (fabsf(distances[i] - distances[face]) <= 0.00001f && dot < best_dot))
                face = i;
        }
        hit->nx = nx[face];
        hit->ny = ny[face];
        hit->depth = radius + distances[face];
    }
    return 1;
}

static void take_hit(float t, float nx, float ny, float vx, float vy,
                     float limit, SweepHit *best, uint8_t *found) {
    float tolerance = contact_time_slop(vx, vy);
    if (t < -tolerance || t > limit + tolerance ||
        vx * nx + vy * ny >= -COLLISION_VELOCITY_EPS) return;
    t = clampf(t, 0, limit);
    if (!*found || t < best->time) {
        best->time = t;
        best->nx = nx;
        best->ny = ny;
        best->depth = 0;
        *found = 1;
    }
}

uint8_t contact_sweep_circle_rect(float x, float y, float vx, float vy,
                                  float radius, float rx, float ry,
                                  float width, float height, float limit,
                                  SweepHit *hit) {
    if (radius <= 0 || limit < 0) return 0;
    if (contact_overlap_circle_rect(x, y, vx, vy, radius, rx, ry, width, height, hit)) {
        if (hit->depth > COLLISION_SEPARATION * 0.1f ||
            vx * hit->nx + vy * hit->ny < -COLLISION_VELOCITY_EPS) return 1;
    }
    float end_x = x + vx * limit, end_y = y + vy * limit;
    if (fmaxf(x, end_x) + radius < rx || fminf(x, end_x) - radius > rx + width ||
        fmaxf(y, end_y) + radius < ry || fminf(y, end_y) - radius > ry + height) return 0;

    uint8_t found = 0;
    float t, at;
    if (vx > COLLISION_VELOCITY_EPS) {
        t = (rx - radius - x) / vx;
        at = y + vy * t;
        if (at >= ry && at <= ry + height) take_hit(t, -1, 0, vx, vy, limit, hit, &found);
    } else if (vx < -COLLISION_VELOCITY_EPS) {
        t = (rx + width + radius - x) / vx;
        at = y + vy * t;
        if (at >= ry && at <= ry + height) take_hit(t, 1, 0, vx, vy, limit, hit, &found);
    }
    if (vy > COLLISION_VELOCITY_EPS) {
        t = (ry - radius - y) / vy;
        at = x + vx * t;
        if (at >= rx && at <= rx + width) take_hit(t, 0, -1, vx, vy, limit, hit, &found);
    } else if (vy < -COLLISION_VELOCITY_EPS) {
        t = (ry + height + radius - y) / vy;
        at = x + vx * t;
        if (at >= rx && at <= rx + width) take_hit(t, 0, 1, vx, vy, limit, hit, &found);
    }

    /* Four circular arcs complete the rounded rectangle. An expanded AABB
     * alone would falsely collide in the square regions outside these arcs. */
    float a = vx * vx + vy * vy;
    if (a <= COLLISION_VELOCITY_EPS * COLLISION_VELOCITY_EPS) return found;
    if (!isfinite(a)) return found;
    float speed = sqrtf(a), ux = vx / speed, uy = vy / speed;
    float tolerance = contact_time_slop(vx, vy);
    for (int corner = 0; corner < 4; ++corner) {
        float cx = rx + ((corner & 1) ? width : 0);
        float cy = ry + ((corner & 2) ? height : 0);
        float ox = x - cx, oy = y - cy;
        float b = ox * ux + oy * uy;
        float c = ox * ox + oy * oy - radius * radius;
        float discriminant = b * b - c;
        if (discriminant < 0 || b >= 0) continue;
        float root = sqrtf(discriminant);
        /* Stable entry root, avoiding cancellation for fast/far-away balls. */
        t = c / ((-b + root) * speed);
        if (t < -tolerance || t > limit + tolerance) continue;
        float hx = x + vx * t - cx, hy = y + vy * t - cy;
        if (((corner & 1) ? hx < -0.00001f : hx > 0.00001f) ||
            ((corner & 2) ? hy < -0.00001f : hy > 0.00001f)) continue;
        float length = sqrtf(hx * hx + hy * hy);
        if (length <= 0.00001f) continue;
        take_hit(t, hx / length, hy / length, vx, vy, limit, hit, &found);
    }
    return found;
}

void contact_reflect(float *vx, float *vy, float nx, float ny) {
    float into = *vx * nx + *vy * ny;
    if (into >= -COLLISION_VELOCITY_EPS) return;
    *vx -= 2.0f * into * nx;
    *vy -= 2.0f * into * ny;
}
