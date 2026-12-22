/* 内置 SVG 以主屏分辨率栅格化。自选照片用 ImageIO 直接解码到目标尺寸并应用方向信息。
 * 像素直接画进单独的映射（os/memzone.h），用完即还给系统，不经过 NSBitmapImageRep 自己的缓冲再复制一份。 */
#import <Cocoa/Cocoa.h>
#import <ImageIO/ImageIO.h>
#include "os/memzone.h"
#include <string.h>

unsigned char *yc_wallpaper_pixels(const void *bytes, size_t length, bool preset, int *width, int *height, size_t *mapped) {
    unsigned char *pixels = NULL;
    size_t size = 0;
    @autoreleasepool {
        NSData *data = [NSData dataWithBytesNoCopy:(void *)bytes length:length freeWhenDone:NO];
        NSImage *image = nil;
        if (preset) {
            image = [[NSImage alloc] initWithData:data];
            *width = 3440;
            *height = 1440;
        } else {
            CGImageSourceRef src = CGImageSourceCreateWithData((__bridge CFDataRef)data, NULL);
            if (!src) return NULL;
            NSDictionary *options = @{(id)kCGImageSourceCreateThumbnailFromImageAlways:@YES,
                                      (id)kCGImageSourceCreateThumbnailWithTransform:@YES,
                                      (id)kCGImageSourceThumbnailMaxPixelSize:@4096};
            CGImageRef photo = CGImageSourceCreateThumbnailAtIndex(src, 0, (__bridge CFDictionaryRef)options);
            CFRelease(src);
            if (!photo) return NULL;
            *width = (int)CGImageGetWidth(photo);
            *height = (int)CGImageGetHeight(photo);
            image = [[NSImage alloc] initWithCGImage:photo size:NSMakeSize(*width, *height)];
            CGImageRelease(photo);
        }
        if (!image.valid || *width <= 0 || *height <= 0) return NULL;
        size = (size_t)*width * (size_t)*height * 4;
        pixels = yc_mzone_map(size);
        if (!pixels) return NULL;
        NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:&pixels
            pixelsWide:*width pixelsHigh:*height bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO
            colorSpaceName:NSDeviceRGBColorSpace bitmapFormat:0
            bytesPerRow:*width * 4 bitsPerPixel:32];
        NSGraphicsContext *ctx = bitmap ? [NSGraphicsContext graphicsContextWithBitmapImageRep:bitmap] : nil;
        if (!ctx) {
            yc_mzone_unmap(pixels, size);
            return NULL;
        }
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext = ctx;
        [image drawInRect:NSMakeRect(0, 0, *width, *height)];
        [ctx flushGraphics];
        [NSGraphicsContext restoreGraphicsState];
    }
    *mapped = size;
    yc_mem_trim();
    return pixels;
}

void *yc_wallpaper_map(size_t size) { return yc_mzone_map(size); }
void yc_wallpaper_release(void *pixels, size_t mapped) { yc_mzone_unmap(pixels, mapped); }

/* 上下翻转，原地进行。 */
static void flip_rows(unsigned char *p, size_t stride, int h) {
    unsigned char row[4096 * 4];
    if (stride > sizeof row) return;
    for (int a = 0, b = h - 1; a < b; a++, b--) {
        memcpy(row, p + (size_t)a * stride, stride);
        memcpy(p + (size_t)a * stride, p + (size_t)b * stride, stride);
        memcpy(p + (size_t)b * stride, row, stride);
    }
}

/* RGBA8 压成 ASTC 4x4（每像素 8 位，占用是四分之一）。只处理不透明的图，边长裁到 4 的倍数（最多少 3 行、3 列）。
 * ImageIO 写出的块从最下面一行开始，所以先把像素翻过来；失败时翻回去，原来的 RGBA8 照常可用。
 * 结果末尾多留 tail 字节，给调用方写存盘用的标记。 */
unsigned char *yc_wallpaper_astc(unsigned char *rgba, int *width, int *height, size_t tail, size_t *mapped) {
    int w = *width & ~3, h = *height & ~3;
    size_t stride = (size_t)*width * 4, want = (size_t)(w / 4) * (size_t)(h / 4) * 16;
    if (w < 4 || h < 4 || stride > 4096 * 4) return NULL;
    /* 渐变叠加的取整会让不透明的图出现 253、254：肉眼没有差别，按不透明算。 */
    for (size_t i = 3, n = stride * (size_t)*height; i < n; i += 4) if (rgba[i] < 250) return NULL;
    unsigned char *blocks = NULL;
    flip_rows(rgba, stride, h);
    @autoreleasepool {
        NSMutableData *file = [NSMutableData data];
        CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
        CGDataProviderRef source = CGDataProviderCreateWithData(NULL, rgba, stride * (size_t)h, NULL);
        CGImageRef image = CGImageCreate((size_t)w, (size_t)h, 8, 32, stride, space,
            (CGBitmapInfo)kCGImageAlphaNoneSkipLast, source, NULL, false, kCGRenderingIntentDefault);
        CGImageDestinationRef out = CGImageDestinationCreateWithData((__bridge CFMutableDataRef)file, CFSTR("org.khronos.astc"), 1, NULL);
        if (image && out) {
            CGImageDestinationAddImage(out, image, (__bridge CFDictionaryRef)@{(id)kCGImageDestinationLossyCompressionQuality:@1.0});
            const unsigned char *b = file.bytes;
            /* 文件头 16 字节：标识、块的尺寸、图的尺寸（各 3 字节，小端）。对不上就不用。 */
            if (CGImageDestinationFinalize(out) && file.length >= 16 + want && (b = file.bytes) && !memcmp(b, "\x13\xab\xa1\x5c\x04\x04\x01", 7) &&
                (b[7] | b[8] << 8 | b[9] << 16) == w && (b[10] | b[11] << 8 | b[12] << 16) == h && (blocks = yc_mzone_map(want + tail)))
                memcpy(blocks, b + 16, want);
        }
        if (out) CFRelease(out);
        CGImageRelease(image);
        CGDataProviderRelease(source);
        CGColorSpaceRelease(space);
    }
    yc_mem_trim();
    if (!blocks) {
        flip_rows(rgba, stride, h);
        return NULL;
    }
    *width = w;
    *height = h;
    *mapped = want + tail;
    return blocks;
}
