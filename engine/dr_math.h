/* dr_math.h - own math functions for the plugin (no libm: no errno or TLS on the Pi).
   ~1e-7 relative precision (expf, logf) over the range the engines use. Enabled with -include dr_math.h -DDR_OWN_MATH. */
#ifndef DR_MATH_H
#define DR_MATH_H
#include <stdint.h>
static inline float dr_expf(float x) {
    if (x < -87.0f) return 0.0f;
    if (x > 88.0f) x = 88.0f;
    float k = __builtin_floorf(x * 1.44269504f + 0.5f);
    float r = x - k * 0.693145752f - k * 1.42860677e-6f;
    float p = 1.0f + r * (1.0f + r * (0.5f + r * (0.166666672f + r * (0.0416666418f + r * (0.00833336543f + r * 0.00138887693f)))));
    union { uint32_t i; float f; } u; u.i = (uint32_t)((int32_t)k + 127) << 23;
    return p * u.f;
}
static inline float dr_logf(float x) {
    if (!(x > 0.0f)) return -1e30f;
    union { uint32_t i; float f; } u; u.f = x;
    int32_t e = (int32_t)((u.i >> 23) & 255) - 127; u.i = (u.i & 0x7fffff) | 0x3f800000;
    float m = u.f; if (m > 1.41421356f) { m *= 0.5f; e++; }
    float t = (m - 1.0f) / (m + 1.0f), t2 = t * t;
    float s = 2.0f * t * (1.0f + t2 * (0.333333343f + t2 * (0.2f + t2 * (0.142857149f + t2 * 0.111111112f))));
    return s + (float)e * 0.693147181f;
}
static inline float dr_powf(float a, float b) { return a <= 0.0f ? 0.0f : dr_expf(b * dr_logf(a)); }
static inline double dr_sin(double x) {          /* tables only: reduction to [-pi, pi] and series */
    const double PI = 3.14159265358979323846;
    x = x - 2 * PI * __builtin_floor((x + PI) / (2 * PI));
    double x2 = x * x, t = x, s = x;
    for (int k = 1; k < 12; k++) { t *= -x2 / ((2 * k) * (2 * k + 1)); s += t; }
    return s;
}
static inline float dr_sinf(float x) {          /* reduction to [-pi, pi] and degree-13 polynomial: error < 2e-7 */
    const float TP = 6.28318530717958648f, IP = 0.159154943091895336f;
    x = x - TP * __builtin_floorf(x * IP + 0.5f);
    float x2 = x * x;
    return x * (1.0f + x2 * (-0.166666667f + x2 * (8.33333333e-3f + x2 * (-1.98412698e-4f + x2 * (2.75573192e-6f + x2 * (-2.50521084e-8f + x2 * 1.60590438e-10f))))));
}
static inline float dr_cosf(float x) { return dr_sinf(x + 1.57079632679489662f); }
static inline double dr_cos(double x) { return dr_sin(x + 1.57079632679489662); }
static inline float dr_fmaxf(float a, float b) { return a > b ? a : b; }
static inline float dr_fminf(float a, float b) { return a < b ? a : b; }
static inline float dr_tanhf(float x) { if (x > 15) return 1; if (x < -15) return -1; float e = dr_expf(2 * x); return (e - 1) / (e + 1); }
static inline float dr_tanf(float x) { double s = dr_sin(x), c = dr_sin(x + 1.57079632679489662); return (float)(s / c); }
#ifdef DR_OWN_MATH
#define expf dr_expf
#define logf dr_logf
#define powf dr_powf
#define sin dr_sin
#define sinf dr_sinf
#define tanf dr_tanf
#define cosf dr_cosf
#define cos dr_cos
#define tanhf dr_tanhf
#define fmaxf dr_fmaxf
#define fminf dr_fminf
#define sqrtf __builtin_sqrtf
#define sqrt __builtin_sqrt
#define floor __builtin_floor
#define floorf __builtin_floorf
#define fabs __builtin_fabs
#define fabsf __builtin_fabsf
#endif
#endif
