// DiskLens — anim.h / anim.c
// Tiny timer-based easing system (spec item 15). Every animated value
// eases toward its target; the UI ticks at ~60fps and repaints while
// anything is still moving. New animations plug in by adding an Anim.
#ifndef DISKLENS_ANIM_H
#define DISKLENS_ANIM_H
#include "common.h"

typedef struct {
    float cur;      // current value
    float target;   // value we are easing toward
    float speed;    // higher = snappier (8-14 is subtle, 20+ is instant-ish)
} Anim;

static inline void AnimInit(Anim* a, float v, float speed) {
    a->cur = v; a->target = v; a->speed = speed;
}
static inline void AnimSet(Anim* a, float target) { a->target = target; }
// Advance one frame; returns TRUE while still moving.
static inline BOOL AnimStep(Anim* a, float dt) {
    float diff = a->target - a->cur;
    if (diff > -0.001f && diff < 0.001f) { a->cur = a->target; return FALSE; }
    a->cur += diff * (1.0f - expf(-a->speed * dt));
    return TRUE;
}
static inline float EaseOutCubic(float t) {
    if (t < 0) t = 0; if (t > 1) t = 1;
    float u = 1.0f - t;
    return 1.0f - u * u * u;
}
#endif
