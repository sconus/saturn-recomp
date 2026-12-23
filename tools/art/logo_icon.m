/* The launcher's icon from Serge's logo (tools/art/source/logo.jpg):
 *
 *   cc -fobjc-arc tools/art/logo_icon.m -framework AppKit -o logo_icon
 *   ./logo_icon tools/art/source/logo.jpg AppIcon.iconset
 *   iconutil -c icns AppIcon.iconset -o launcher/AppIcon.icns
 *
 * A rounded square with the usual margin of Mac icons. From 128 points up it
 * is the whole logo; below that the lettering cannot be read, so it is the
 * dragon's head alone. */
#import <AppKit/AppKit.h>

static int draw(CGImageRef logo, int px, int head, NSString *to)
{
    CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    CGContextRef c = CGBitmapContextCreate(NULL, (size_t)px, (size_t)px, 8, 0, cs, kCGImageAlphaPremultipliedLast);
    CGColorSpaceRelease(cs);
    if (!c) return -1;
    CGContextSetInterpolationQuality(c, kCGInterpolationHigh);
    double m = px * (head ? 0.04 : 100.0 / 1024), side = px - 2 * m, r = side * 0.225;
    CGRect box = CGRectMake(m, m, side, side);
    CGPathRef p = CGPathCreateWithRoundedRect(box, r, r, NULL);
    CGContextAddPath(c, p);
    CGContextClip(c);
    CGPathRelease(p);
    double w = (double)CGImageGetWidth(logo);
    /* the head, as parts of the logo's width, from its top left */
    CGImageRef part = head ? CGImageCreateWithImageInRect(logo, CGRectMake(w * 0.34, w * 0.135, w * 0.32, w * 0.32)) : CGImageRetain(logo);
    double pw = (double)CGImageGetWidth(part), ph = (double)CGImageGetHeight(part);
    double k = side / (pw > ph && !head ? ph : pw);
    CGContextDrawImage(c, CGRectMake(m, m + side - ph * k, pw * k, ph * k), part);
    CGImageRelease(part);
    CGImageRef out = CGBitmapContextCreateImage(c);
    CGContextRelease(c);
    NSData *png = [[[NSBitmapImageRep alloc] initWithCGImage:out] representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    CGImageRelease(out);
    return [png writeToFile:to atomically:YES] ? 0 : -1;
}

int main(int argc, char **argv)
{
    @autoreleasepool {
        if (argc != 3) { fprintf(stderr, "usage: logo_icon LOGO OUT.iconset\n"); return 2; }
        NSBitmapImageRep *rep = [NSBitmapImageRep imageRepWithData:[NSData dataWithContentsOfFile:@(argv[1])]];
        if (!rep) { fprintf(stderr, "logo_icon: cannot read %s\n", argv[1]); return 1; }
        [NSFileManager.defaultManager createDirectoryAtPath:@(argv[2]) withIntermediateDirectories:YES attributes:nil error:NULL];
        static const int pts[] = { 16, 32, 128, 256, 512 };
        for (int i = 0; i < 5; i++)
            for (int x = 1; x <= 2; x++) {
                NSString *to = [NSString stringWithFormat:@"%s/icon_%dx%d%s.png", argv[2], pts[i], pts[i], x == 2 ? "@2x" : ""];
                if (draw(rep.CGImage, pts[i] * x, pts[i] < 128, to)) { fprintf(stderr, "logo_icon: cannot write %s\n", to.UTF8String); return 1; }
            }
    }
    return 0;
}
