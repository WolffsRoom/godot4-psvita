#ifndef GXM_SHADOW_PROJECTION_H
#define GXM_SHADOW_PROJECTION_H

#include <math.h>

// Projects an already flattened triangle list onto a local horizontal plane.
// Keeping every triangle preserves concave silhouettes; the bridge uses MIN
// blending so overlapping projected triangles darken the receiver only once.
static inline int gxm_shadow_project_triangles(const float *source, unsigned count,
        float direction_x, float direction_y, float direction_z, float ground_y, float *out) {
    if (!source || !out || !count || count % 3 || fabsf(direction_y) < 0.0001f) return 0;
    for (unsigned i = 0; i < count; i++) {
        const float *p = source + i * 3;
        float distance = (ground_y - p[1]) / direction_y;
        out[i * 3] = p[0] + direction_x * distance;
        out[i * 3 + 1] = ground_y;
        out[i * 3 + 2] = p[2] + direction_z * distance;
    }
    return (int)count;
}

#endif
