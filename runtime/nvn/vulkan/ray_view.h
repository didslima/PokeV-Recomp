#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <math.h>

typedef struct {
    float eye[3], right[3];
    uint64_t frame;
} RayView;

static inline bool ray_view_update(RayView *view, uint64_t frame, const float *pc) {
    float len2 = 0;
    for (int i = 0; i < 3; i++) {
        if (!isfinite(pc[16 + i])) return false;
        len2 += pc[i] * pc[i];
    }
    if (!isfinite(len2) || len2 < 1e-10f) return false;
    float inv = 1.0f / sqrtf(len2);
    for (int i = 0; i < 3; i++) {
        view->eye[i] = pc[16 + i];
        view->right[i] = pc[i] * inv;
    }
    view->frame = frame;
    return true;
}

static inline float ray_distance2(const RayView *a, const RayView *b) {
    float sum = 0;
    for (int i = 0; i < 3; i++) {
        float d = a->eye[i] - b->eye[i];
        sum += d * d;
    }
    return sum;
}

// Keep the last complete scene while a new one builds. Walking four units,
// turning about 35 degrees, or streaming new objects eventually refreshes it.
static inline bool ray_needs_refresh(const RayView *last, const RayView *now) {
    if (!now->frame || now->frame <= last->frame) return false;
    if (!last->frame) return true;
    uint64_t age = now->frame - last->frame;
    if (age < 24) return false;
    float dot = 0;
    for (int i = 0; i < 3; i++) dot += last->right[i] * now->right[i];
    return age >= 240 || dot < .82f || ray_distance2(last, now) >= 16;
}

// Solve previousInvVP * transform = currentInvVP once, in double precision.
// Applying the two transforms separately in a fragment loses precision when
// the camera is kilometres from the world origin. Matrices are column-major.
static inline bool ray_clip_transform(float *out, const float *prev, const float *cur) {
    double a[4][8];
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) {
            a[r][c] = prev[4*c+r];
            a[r][4+c] = cur[4*c+r];
            if (!isfinite(a[r][c]) || !isfinite(a[r][4+c])) return false;
        }
    for (int c = 0; c < 4; ++c) {
        int pivot = c;
        for (int r = c+1; r < 4; ++r)
            if (fabs(a[r][c]) > fabs(a[pivot][c])) pivot = r;
        if (fabs(a[pivot][c]) < 1e-14) return false;
        if (pivot != c) for (int j = 0; j < 8; ++j) {
            double t = a[pivot][j];
            a[pivot][j] = a[c][j];
            a[c][j] = t;
        }
        double scale = 1.0 / a[c][c];
        for (int j = 0; j < 8; ++j) a[c][j] *= scale;
        for (int r = 0; r < 4; ++r) if (r != c) {
            double factor = a[r][c];
            for (int j = 0; j < 8; ++j) a[r][j] -= factor*a[c][j];
        }
    }
    for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 4; ++c) {
            out[4*c+r] = (float)a[r][4+c];
            if (!isfinite(out[4*c+r])) return false;
        }
    return true;
}

// Remove the world translation before taking fragment derivatives. The
// third inverse VP column is the homogeneous camera position. Its XYZ
// components cancel exactly even when the eye is rounded to a float.
static inline void ray_relative_inverse(float *out, const float *pc) {
    for (int c=0;c<4;c++) {
        float w=pc[4*c+3];
        for (int r=0;r<3;r++)
            out[4*c+r]=c==2 ? 0.f : (float)((double)pc[4*c+r]-(double)pc[16+r]*w);
        out[4*c+3]=w;
    }
}

// Decompose an inverse VP into an orthonormal camera and a projection.
// Columns in the renderer correspond to rows in NGX's row-vector convention.
static inline bool ray_camera_matrices(float *view, float *projection, const float *pc) {
    for (int i=0;i<16;i++) view[i]=0;
    float inv[16]={0};
    view[15]=inv[15]=1;
    for (int i=0;i<3;i++) {
        float axis[3];
        for (int j=0;j<3;j++)
            axis[j]=i<2?pc[i*4+j]:pc[12+j]-pc[16+j]*pc[15];
        for (int k=0;k<i;k++) {
            float dot=0;
            for (int j=0;j<3;j++) dot+=axis[j]*view[j*4+k];
            for (int j=0;j<3;j++) axis[j]-=dot*view[j*4+k];
        }
        float length=sqrtf(axis[0]*axis[0]+axis[1]*axis[1]+axis[2]*axis[2]);
        if (!(length>1e-8f)) return false;
        for (int j=0;j<3;j++) {
            inv[i*4+j]=view[j*4+i]=axis[j]/length;
            view[12+i]-=view[j*4+i]*pc[16+j];
        }
        inv[12+i]=pc[16+i];
    }
    return ray_clip_transform(projection,pc,inv);
}
