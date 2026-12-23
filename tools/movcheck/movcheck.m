/* movcheck: open a finished movie with AVFoundation and say what is in it,
 * for the checks of plans/16-record-screenshots.md.
 *
 *   movcheck MOVIE [--pixel N:X,Y]... [--compare N PIC.png] [--wav F.wav]
 *                  [--frame-png N OUT.png]
 *
 * Prints:
 *   SIZE w h               the picture's size
 *   FRAMES n               frames, every one decoded
 *   VIDEO s                the picture track's length in seconds
 *   FIRST s                the first frame's time
 *   STEP min max           the shortest and longest time between frames
 *   AUDIO n channels rate  sound samples (stereo pairs counted once)
 *   PIXEL n x y RRGGBB     a dot of frame n (frames count from 0)
 *   COMPARE n mean bad swapped
 *       frame n read at the middle of each dot of PIC.png (placed as the
 *       recorder places a picture of its size): the mean difference per
 *       colour, the dots off by more than 48 in any colour, and the mean
 *       difference with red and blue swapped
 *   WAV wav w movie m differ d silent z
 *       the movie's sound against F.wav: w samples in the file, m in the
 *       movie, d of the samples both have differ, z of the movie's samples
 *       past the file's end are silent
 * Exit 1 if the movie cannot be read.
 */
#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../runtime/frontend/record.h"
#include "../../runtime/util/png.h"
#include "../../runtime/util/wav.h"

#define MAXQ 64

static int die(const char *msg)
{
    printf("ERROR %s\n", msg);
    return 1;
}

/* the asset's tracks of one kind (loaded, waiting for them) */
static NSArray *tracks(AVAsset *asset, AVMediaType type)
{
    __block NSArray *got = nil;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    [asset loadTracksWithMediaType:type completionHandler:^(NSArray *t, NSError *e) {
        (void)e;
        got = t;
        dispatch_semaphore_signal(done);
    }];
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
    return got ? got : @[];
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: movcheck MOVIE [--pixel N:X,Y]... [--compare N PIC.png] [--wav F.wav] [--frame-png N OUT.png]\n");
        return 2;
    }
    struct { long n; int x, y; } pq[MAXQ];
    int npq = 0;
    long cmp_n = -1, png_n = -1;
    const char *cmp_png = NULL, *wav_path = NULL, *out_png = NULL;
    for (int a = 2; a < argc; a++) {
        if (!strcmp(argv[a], "--pixel") && a + 1 < argc && npq < MAXQ) {
            if (sscanf(argv[++a], "%ld:%d,%d", &pq[npq].n, &pq[npq].x, &pq[npq].y) != 3) return die("bad --pixel");
            npq++;
        } else if (!strcmp(argv[a], "--compare") && a + 2 < argc) {
            cmp_n = strtol(argv[++a], NULL, 10);
            cmp_png = argv[++a];
        } else if (!strcmp(argv[a], "--wav") && a + 1 < argc) {
            wav_path = argv[++a];
        } else if (!strcmp(argv[a], "--frame-png") && a + 2 < argc) {
            png_n = strtol(argv[++a], NULL, 10);
            out_png = argv[++a];
        } else {
            return die("bad option");
        }
    }
    @autoreleasepool {
        NSURL *url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:argv[1]]];
        AVURLAsset *asset = [AVURLAsset URLAssetWithURL:url options:nil];
        NSArray *vt = tracks(asset, AVMediaTypeVideo), *at = tracks(asset, AVMediaTypeAudio);
        if ([vt count] < 1) return die("no picture track");
        AVAssetTrack *v = vt[0];
        CGSize sz = [v naturalSize];
        printf("SIZE %d %d\n", (int)sz.width, (int)sz.height);

        /* the reference picture for --compare */
        uint32_t *ref = NULL;
        unsigned rw = 0, rh = 0;
        char err[256];
        if (cmp_png && png_read(cmp_png, &ref, &rw, &rh, err, sizeof err)) return die(err);

        /* every frame, decoded */
        NSError *e = nil;
        AVAssetReader *r = [AVAssetReader assetReaderWithAsset:asset error:&e];
        if (!r) return die("cannot read the movie");
        AVAssetReaderTrackOutput *vo = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:v
            outputSettings:@{ (id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA) }];
        [r addOutput:vo];
        if (![r startReading]) return die("cannot start reading the picture");
        long n = 0;
        double first = 0, prev = 0, smin = 1e9, smax = 0, last = 0;
        CMSampleBufferRef sb;
        while ((sb = [vo copyNextSampleBuffer])) {
            CVImageBufferRef img = CMSampleBufferGetImageBuffer(sb);
            if (!img) { CFRelease(sb); continue; }
            double t = CMTimeGetSeconds(CMSampleBufferGetPresentationTimeStamp(sb));
            if (n == 0) first = t;
            else {
                double d = t - prev;
                if (d < smin) smin = d;
                if (d > smax) smax = d;
            }
            prev = t;
            last = t + CMTimeGetSeconds(CMSampleBufferGetDuration(sb));
            int want = n == cmp_n || n == png_n;
            for (int i = 0; i < npq; i++) want |= pq[i].n == n;
            if (want) {
                CVPixelBufferLockBaseAddress(img, kCVPixelBufferLock_ReadOnly);
                const uint8_t *base = CVPixelBufferGetBaseAddress(img);
                size_t stride = CVPixelBufferGetBytesPerRow(img);
                int W = (int)CVPixelBufferGetWidth(img), H = (int)CVPixelBufferGetHeight(img);
#define PX(x, y) (*(const uint32_t *)(base + (size_t)(y) * stride + (size_t)(x) * 4) & 0xFFFFFFu)
                for (int i = 0; i < npq; i++)
                    if (pq[i].n == n && pq[i].x >= 0 && pq[i].x < W && pq[i].y >= 0 && pq[i].y < H)
                        printf("PIXEL %ld %d %d %06X\n", n, pq[i].x, pq[i].y, PX(pq[i].x, pq[i].y));
                if (n == cmp_n) {
                    int ox, oy, ow, oh;
                    record_place(rw, rh, &ox, &oy, &ow, &oh);
                    double sum = 0, ssum = 0;
                    long bad = 0;
                    for (unsigned y = 0; y < rh; y++)
                        for (unsigned x = 0; x < rw; x++) {
                            int mx = ox + (int)(((double)x + 0.5) * ow / rw), my = oy + (int)(((double)y + 0.5) * oh / rh);
                            uint32_t m = PX(mx < W ? mx : W - 1, my < H ? my : H - 1), c = ref[y * rw + x];
                            int dr = abs((int)((m >> 16) & 255) - (int)((c >> 16) & 255));
                            int dg = abs((int)((m >> 8) & 255) - (int)((c >> 8) & 255));
                            int db = abs((int)(m & 255) - (int)(c & 255));
                            int sr = abs((int)((m >> 16) & 255) - (int)(c & 255));
                            int sb2 = abs((int)(m & 255) - (int)((c >> 16) & 255));
                            sum += dr + dg + db;
                            ssum += sr + dg + sb2;
                            if (dr > 48 || dg > 48 || db > 48) bad++;
                        }
                    printf("COMPARE %ld %.2f %ld %.2f\n", n, sum / (3.0 * rw * rh), bad, ssum / (3.0 * rw * rh));
                }
                if (n == png_n) {
                    uint32_t *out = malloc((size_t)W * H * 4);
                    for (int y = 0; y < H; y++)
                        for (int x = 0; x < W; x++) out[y * W + x] = PX(x, y);
                    if (png_write(out_png, out, (unsigned)W, (unsigned)H)) printf("ERROR cannot write %s\n", out_png);
                    free(out);
                }
#undef PX
                CVPixelBufferUnlockBaseAddress(img, kCVPixelBufferLock_ReadOnly);
            }
            CFRelease(sb);
            n++;
        }
        if (r.status == AVAssetReaderStatusFailed) return die("the picture cannot be read to the end");
        printf("FRAMES %ld\n", n);
        printf("VIDEO %.6f\n", CMTimeGetSeconds(v.timeRange.duration));
        printf("FIRST %.6f\n", first);
        printf("STEP %.6f %.6f\n", n > 1 ? smin : 0, n > 1 ? smax : 0);
        (void)last;
        if (cmp_n >= n && cmp_png) printf("ERROR no frame %ld to compare\n", cmp_n);

        /* the sound */
        if ([at count] < 1) { printf("AUDIO 0 0 0\n"); return 0; }
        AVAssetTrack *a = at[0];
        AVAssetReader *ra = [AVAssetReader assetReaderWithAsset:asset error:&e];
        AVAssetReaderTrackOutput *ao = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:a outputSettings:@{
            AVFormatIDKey: @(kAudioFormatLinearPCM), AVLinearPCMBitDepthKey: @16, AVLinearPCMIsFloatKey: @NO,
            AVLinearPCMIsBigEndianKey: @NO, AVLinearPCMIsNonInterleaved: @NO }];
        [ra addOutput:ao];
        if (![ra startReading]) return die("cannot start reading the sound");
        size_t cap = 1 << 20, ns = 0;
        int16_t *pcm = malloc(cap * 4);
        int channels = 0;
        double rate = 0;
        while ((sb = [ao copyNextSampleBuffer])) {
            const AudioStreamBasicDescription *d =
                CMAudioFormatDescriptionGetStreamBasicDescription(CMSampleBufferGetFormatDescription(sb));
            if (d) { channels = (int)d->mChannelsPerFrame; rate = d->mSampleRate; }
            size_t k = (size_t)CMSampleBufferGetNumSamples(sb);
            if (ns + k > cap) { while (ns + k > cap) cap *= 2; pcm = realloc(pcm, cap * 4); }
            CMBlockBufferRef bb = CMSampleBufferGetDataBuffer(sb);
            if (bb && channels == 2) CMBlockBufferCopyDataBytes(bb, 0, k * 4, pcm + 2 * ns);
            ns += k;
            CFRelease(sb);
        }
        if (ra.status == AVAssetReaderStatusFailed) return die("the sound cannot be read to the end");
        printf("AUDIO %zu %d %.0f\n", ns, channels, rate);
        if (wav_path) {
            int16_t *w;
            uint32_t wn, wr;
            if (wav_read(wav_path, &w, &wn, &wr, err, sizeof err)) return die(err);
            size_t same = ns < wn ? ns : wn, differ = 0, silent = 0;
            for (size_t i = 0; i < same; i++) differ += pcm[2 * i] != w[2 * i] || pcm[2 * i + 1] != w[2 * i + 1];
            for (size_t i = wn; i < ns; i++) silent += !pcm[2 * i] && !pcm[2 * i + 1];
            printf("WAV wav %u movie %zu differ %zu silent %zu\n", (unsigned)wn, ns, differ, silent);
            free(w);
        }
        free(pcm);
        free(ref);
    }
    return 0;
}
