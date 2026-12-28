#ifndef IMAGE_ALPHA_H
#define IMAGE_ALPHA_H

#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <CoreGraphics/CoreGraphics.h>

#ifdef __x86_64__
#include <emmintrin.h>
#elif __arm64__
#include <arm_neon.h>
#endif

// Makes the translucent pixels of a window capture opaque.

struct cgimage_alpha_restore_context
{
#ifdef __x86_64__
    __m128 inv255;
    __m128 one255;
    __m128 zero;
    __m128i mask_ff;
#elif __arm64__
    float32x4_t inv255;
    float32x4_t one255;
    float32x4_t zero;
    int32x4_t mask_ff;
#endif
};

static inline struct cgimage_alpha_restore_context cgimage_alpha_restore_context_create(void)
{
    struct cgimage_alpha_restore_context context;
#ifdef __x86_64__
    context.inv255 = _mm_set1_ps(1.0f / 255.0f);
    context.one255 = _mm_set1_ps(255.0f);
    context.zero = _mm_set1_ps(0.0f);
    context.mask_ff = _mm_set1_epi32(0xff);
#elif __arm64__
    context.inv255 = vdupq_n_f32(1.0f / 255.0f);
    context.one255 = vdupq_n_f32(255.0f);
    context.zero = vdupq_n_f32(0.0f);
    context.mask_ff = vdupq_n_s32(0xff);
#endif
    return context;
}

static inline void cgimage_restore_alpha_vector(struct cgimage_alpha_restore_context *context, uint32_t *pixel)
{
#ifdef __x86_64__
    __m128i source = _mm_loadu_si128((__m128i *) pixel);
    __m128 r = _mm_cvtepi32_ps(_mm_and_si128(source, context->mask_ff));
    __m128 g = _mm_cvtepi32_ps(_mm_and_si128(_mm_srli_epi32(source,  8), context->mask_ff));
    __m128 b = _mm_cvtepi32_ps(_mm_and_si128(_mm_srli_epi32(source, 16), context->mask_ff));
    __m128 a = _mm_cvtepi32_ps(_mm_and_si128(_mm_srli_epi32(source, 24), context->mask_ff));
    __m128i mask = _mm_castps_si128(_mm_cmpgt_ps(a, context->zero));

    r = _mm_mul_ps(context->one255, _mm_div_ps(r, a));
    g = _mm_mul_ps(context->one255, _mm_div_ps(g, a));
    b = _mm_mul_ps(context->one255, _mm_div_ps(b, a));

    a = context->one255;

    r = _mm_mul_ps(context->inv255, _mm_mul_ps(r, a));
    g = _mm_mul_ps(context->inv255, _mm_mul_ps(g, a));
    b = _mm_mul_ps(context->inv255, _mm_mul_ps(b, a));

    __m128i sr = _mm_cvtps_epi32(r);
    __m128i sg = _mm_slli_epi32(_mm_cvtps_epi32(g),  8);
    __m128i sb = _mm_slli_epi32(_mm_cvtps_epi32(b), 16);
    __m128i sa = _mm_slli_epi32(_mm_cvtps_epi32(a), 24);

    __m128i color = _mm_or_si128(_mm_or_si128(_mm_or_si128(sr, sg), sb), sa);
    __m128i masked_color = _mm_or_si128(_mm_and_si128(mask, color), _mm_andnot_si128(mask, source));
    _mm_storeu_si128((__m128i *) pixel, masked_color);
#elif __arm64__
    int32x4_t source = vld1q_s32((int32_t *) pixel);
    float32x4_t r = vcvtq_f32_s32(vandq_s32(source, context->mask_ff));
    float32x4_t g = vcvtq_f32_s32(vandq_s32(vshlq_u32(source, vdupq_n_s32(-8)),  context->mask_ff));
    float32x4_t b = vcvtq_f32_s32(vandq_s32(vshlq_u32(source, vdupq_n_s32(-16)), context->mask_ff));
    float32x4_t a = vcvtq_f32_s32(vandq_s32(vshlq_u32(source, vdupq_n_s32(-24)), context->mask_ff));
    int32x4_t mask = vreinterpretq_s32_f32(vcgtq_f32(a, context->zero));

    r = vmulq_f32(context->one255, vdivq_f32(r, a));
    g = vmulq_f32(context->one255, vdivq_f32(g, a));
    b = vmulq_f32(context->one255, vdivq_f32(b, a));

    a = context->one255;

    r = vmulq_f32(context->inv255, vmulq_f32(r, a));
    g = vmulq_f32(context->inv255, vmulq_f32(g, a));
    b = vmulq_f32(context->inv255, vmulq_f32(b, a));

    int32x4_t sr = vcvtnq_s32_f32(r);
    int32x4_t sg = vshlq_s32(vcvtnq_s32_f32(g), vdupq_n_s32(8));
    int32x4_t sb = vshlq_s32(vcvtnq_s32_f32(b), vdupq_n_s32(16));
    int32x4_t sa = vshlq_s32(vcvtnq_s32_f32(a), vdupq_n_s32(24));

    int32x4_t color = vorrq_s32(vorrq_s32(vorrq_s32(sr, sg), sb), sa);
    int32x4_t masked_color = vorrq_s32(vandq_s32(color, mask), vbicq_s32(source, mask));
    vst1q_s32((int32_t *) pixel, masked_color);
#endif
}

static void cgimage_restore_alpha_pixels(uint32_t *pixel, size_t pixel_count)
{
    struct cgimage_alpha_restore_context context = cgimage_alpha_restore_context_create();
    size_t vector_count = pixel_count & ~(size_t) 3;

    for (size_t i = 0; i < vector_count; i += 4) {
        cgimage_restore_alpha_vector(&context, pixel + i);
    }

    size_t remainder = pixel_count - vector_count;
    if (remainder) {
        uint32_t tail[4] = {0};
        memcpy(tail, pixel + vector_count, sizeof(uint32_t) * remainder);
        cgimage_restore_alpha_vector(&context, tail);
        memcpy(pixel + vector_count, tail, sizeof(uint32_t) * remainder);
    }
}

static CGImageRef cgimage_restore_alpha(CGImageRef image) CF_RETURNS_RETAINED
{
    size_t width = CGImageGetWidth(image);
    size_t height = CGImageGetHeight(image);
    if (!width || !height || width > SIZE_MAX / 4) return NULL;

    size_t pitch = width * 4;
    if (height > SIZE_MAX / pitch) return NULL;

    uint8_t *data = (uint8_t *) calloc(height, pitch);
    if (!data) return NULL;

    // A window capture's own colour space and pixel layout make the draw a copy. Any
    // other space or layout converts every pixel, several times slower, and
    // CoreGraphics keeps a buffer the size of the image cached for the life of the
    // process. A space a bitmap cannot use falls back to device RGB. The restore
    // treats the three colour channels alike and finds alpha in the high byte of
    // each pixel, where this layout keeps it.
    CGColorSpaceRef source = CGImageGetColorSpace(image);
    bool own_space = source && CGColorSpaceGetModel(source) == kCGColorSpaceModelRGB && CGColorSpaceSupportsOutput(source);
    CGColorSpaceRef color_space = own_space ? CGColorSpaceRetain(source) : CGColorSpaceCreateDeviceRGB();
    if (!color_space) {
        free(data);
        return NULL;
    }

    CGContextRef context = CGBitmapContextCreate(data, width, height, 8, pitch, color_space, kCGBitmapByteOrder32Little | kCGImageAlphaPremultipliedFirst);
    CGColorSpaceRelease(color_space);
    if (!context) {
        free(data);
        return NULL;
    }

    CGContextDrawImage(context, CGRectMake(0, 0, width, height), image);
    cgimage_restore_alpha_pixels((uint32_t *) data, width * height);

    CGImageRef result = CGBitmapContextCreateImage(context);
    CGContextRelease(context);

    free(data);
    return result;
}

#endif
