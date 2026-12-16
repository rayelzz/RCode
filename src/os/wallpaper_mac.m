/* 内置 SVG 以主屏分辨率栅格化。自选照片用 ImageIO 直接解码到目标尺寸并应用方向信息。 */
#import <Cocoa/Cocoa.h>
#import <ImageIO/ImageIO.h>
#include <stdlib.h>

unsigned char *yc_wallpaper_pixels(const void *bytes, size_t length, bool preset, int *width, int *height) {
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
        NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL
            pixelsWide:*width pixelsHigh:*height bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO
            colorSpaceName:NSDeviceRGBColorSpace bitmapFormat:0
            bytesPerRow:*width * 4 bitsPerPixel:32];
        NSGraphicsContext *ctx = [NSGraphicsContext graphicsContextWithBitmapImageRep:bitmap];
        if (!ctx) return NULL;
        [NSGraphicsContext saveGraphicsState];
        NSGraphicsContext.currentContext = ctx;
        [image drawInRect:NSMakeRect(0, 0, *width, *height)];
        [NSGraphicsContext restoreGraphicsState];
        size_t size = (size_t)*width * *height * 4;
        unsigned char *pixels = malloc(size);
        if (pixels) memcpy(pixels, bitmap.bitmapData, size);
        return pixels;
    }
}

