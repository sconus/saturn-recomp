/* Recording to a .mov with AVFoundation (see record.h). Objective-C with
 * ARC, adapted from the NES recomp's record_mac.m.
 *
 * The writer is fed in game time, never the Mac's clock: a frame starts
 * where the one before it ended (the sum of the frames' own lengths, in
 * 1/90000 s), and each block of sound at the number of samples before it
 * (1/44100 s). What the writer is not ready for waits in a queue (pump),
 * so no frame or sample is dropped.
 */
#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "record.h"

#define VIDEO_TS   90000              /* the picture's clock: 1/90000 s */
#define MAX_QUEUED 120                /* frames waiting before the game waits (2 s) */

static AVAssetWriter *writer;
static AVAssetWriterInput *video_in, *audio_in;
static AVAssetWriterInputPixelBufferAdaptor *adaptor;
static CMAudioFormatDescriptionRef audio_fmt;
static long long frames, samples;
static long double vtime;             /* where the last frame ends, in seconds */
static char movie_path[1024];

int record_active(void) { return writer != nil; }
long long record_frames(void) { return frames; }
long long record_samples(void) { return samples; }

static void drop_writer(void)
{
    adaptor = nil;
    video_in = audio_in = nil;
    writer = nil;
    if (audio_fmt) CFRelease(audio_fmt);
    audio_fmt = NULL;
}

static int fail(const char *what, NSError *err)
{
    fprintf(stderr, "cannot record to %s: %s%s%s\n", movie_path, what, err ? ": " : "",
            err ? [[err localizedDescription] UTF8String] : "");
    drop_writer();
    return -1;
}

int record_start(const char *path)
{
    if (writer) return 0;
    @autoreleasepool {
        snprintf(movie_path, sizeof movie_path, "%s", path);
        NSURL *url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
        [[NSFileManager defaultManager] removeItemAtURL:url error:nil];
        NSError *err = nil;
        writer = [[AVAssetWriter alloc] initWithURL:url fileType:AVFileTypeQuickTimeMovie error:&err];
        if (!writer) return fail("no writer", err);
        writer.movieTimeScale = VIDEO_TS;
        /* small pieces: a crash leaves a movie that plays to the last one */
        writer.movieFragmentInterval = CMTimeMake(1, 1);

        NSDictionary *colour = @{
            AVVideoColorPrimariesKey: AVVideoColorPrimaries_ITU_R_709_2,
            AVVideoTransferFunctionKey: AVVideoTransferFunction_ITU_R_709_2,
            AVVideoYCbCrMatrixKey: AVVideoYCbCrMatrix_ITU_R_709_2,
        };
        NSDictionary *vs = @{
            AVVideoCodecKey: AVVideoCodecTypeH264,
            AVVideoWidthKey: @(RECORD_W),
            AVVideoHeightKey: @(RECORD_H),
            AVVideoColorPropertiesKey: colour,
            AVVideoCompressionPropertiesKey: @{
                AVVideoAverageBitRateKey: @(24000000),
                AVVideoExpectedSourceFrameRateKey: @(60),
                AVVideoMaxKeyFrameIntervalKey: @(60),
                AVVideoProfileLevelKey: AVVideoProfileLevelH264HighAutoLevel,
                AVVideoAllowFrameReorderingKey: @NO,       /* frames in order: simpler to read back */
            },
        };
        video_in = [[AVAssetWriterInput alloc] initWithMediaType:AVMediaTypeVideo outputSettings:vs];
        /* "Real time", as for a camera: frames come at the game's pace.
         * Without it the writer stops taking frames after about a second
         * (found in the NES recomp's checks). */
        video_in.expectsMediaDataInRealTime = YES;
        video_in.mediaTimeScale = VIDEO_TS;
        NSDictionary *pb = @{
            (id)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
            (id)kCVPixelBufferWidthKey: @(RECORD_W),
            (id)kCVPixelBufferHeightKey: @(RECORD_H),
        };
        adaptor = [[AVAssetWriterInputPixelBufferAdaptor alloc] initWithAssetWriterInput:video_in
                                                                sourcePixelBufferAttributes:pb];

        AudioStreamBasicDescription asbd = { 0 };
        asbd.mSampleRate = RECORD_RATE;
        asbd.mFormatID = kAudioFormatLinearPCM;
        asbd.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
        asbd.mBytesPerPacket = 4;
        asbd.mFramesPerPacket = 1;
        asbd.mBytesPerFrame = 4;
        asbd.mChannelsPerFrame = 2;
        asbd.mBitsPerChannel = 16;
        AudioChannelLayout layout = { 0 };
        layout.mChannelLayoutTag = kAudioChannelLayoutTag_Stereo;
        if (CMAudioFormatDescriptionCreate(kCFAllocatorDefault, &asbd, sizeof layout, &layout, 0, NULL, NULL,
                                           &audio_fmt) != noErr)
            return fail("no sound format", nil);
        NSDictionary *as = @{
            AVFormatIDKey: @(kAudioFormatLinearPCM),
            AVSampleRateKey: @(RECORD_RATE),
            AVNumberOfChannelsKey: @2,
            AVChannelLayoutKey: [NSData dataWithBytes:&layout length:sizeof layout],
            AVLinearPCMBitDepthKey: @16,
            AVLinearPCMIsFloatKey: @NO,
            AVLinearPCMIsBigEndianKey: @NO,
            AVLinearPCMIsNonInterleaved: @NO,
        };
        audio_in = [[AVAssetWriterInput alloc] initWithMediaType:AVMediaTypeAudio outputSettings:as
                                                sourceFormatHint:audio_fmt];
        audio_in.expectsMediaDataInRealTime = YES;
        if (![writer canAddInput:video_in] || ![writer canAddInput:audio_in])
            return fail("cannot add the picture and the sound", nil);
        [writer addInput:video_in];
        [writer addInput:audio_in];
        if (![writer startWriting]) return fail("cannot start", writer.error);
        [writer startSessionAtSourceTime:kCMTimeZero];
        frames = samples = 0;
        vtime = 0;
        fprintf(stderr, "recording to %s\n", path);
    }
    return 0;
}

/* A millisecond's wait that keeps the main thread's run loop turning, in
 * case the writer hands anything back through it. */
static void pause_a_moment(void)
{
    if ([NSThread isMainThread]) CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.001, true);
    else usleep(1000);
}

static void lost(const char *what)
{
    static int said;
    if (!said++)
        fprintf(stderr, "recording: a %s was lost (%s)\n", what,
                writer.error ? [[writer.error localizedDescription] UTF8String] : "the writer stalled");
}

/* What is waiting to go to the writer. It takes the picture and the sound
 * in turns and may want more sound before the next frame; that sound is
 * only made by running the game on, so the game never waits for one input
 * while it holds the other. Only a long line of frames (the encoder really
 * behind) makes the game wait. */
struct item {
    struct item *next;
    long long at;                 /* the frame's start (1/90000 s), or the first sample's number */
    int n;                        /* sound: samples */
    unsigned w, h;                /* a frame: its size */
    unsigned fw, fh;              /* and the Saturn frame whose place it takes */
    uint32_t *px;                 /* a frame */
    int16_t *pcm;                 /* or sound */
};
static struct item *vq, *vq_end, *aq, *aq_end;
static int vq_len;

static void put(struct item **head, struct item **tail, struct item *it)
{
    it->next = NULL;
    if (*tail) (*tail)->next = it; else *head = it;
    *tail = it;
}

static struct item *take(struct item **head, struct item **tail)
{
    struct item *it = *head;
    if (it) { *head = it->next; if (!*head) *tail = NULL; }
    return it;
}

static void write_frame(struct item *it)
{
    CVPixelBufferRef pxb = NULL;
    if (!adaptor.pixelBufferPool ||
        CVPixelBufferPoolCreatePixelBuffer(NULL, adaptor.pixelBufferPool, &pxb) != kCVReturnSuccess) {
        lost("frame");
        return;
    }
    CVPixelBufferLockBaseAddress(pxb, 0);
    uint8_t *base = CVPixelBufferGetBaseAddress(pxb);
    size_t stride = CVPixelBufferGetBytesPerRow(pxb);
    int ox, oy, ow, oh;
    record_place(it->fw, it->fh, &ox, &oy, &ow, &oh);
    static unsigned xmap[RECORD_W];
    for (int x = 0; x < ow; x++) xmap[x] = (unsigned)((uint64_t)x * it->w / (unsigned)ow);
    for (int y = 0; y < RECORD_H; y++) {
        uint32_t *row = (uint32_t *)(base + (size_t)y * stride);
        if (y < oy || y >= oy + oh) {
            for (int x = 0; x < RECORD_W; x++) row[x] = 0xFF000000u;
            continue;
        }
        const uint32_t *src = it->px + (size_t)((uint64_t)(y - oy) * it->h / (unsigned)oh) * it->w;
        for (int x = 0; x < ox; x++) row[x] = 0xFF000000u;
        /* 0x00RRGGBB is B, G, R, 0 in memory: BGRA with alpha set */
        for (int x = 0; x < ow; x++) row[ox + x] = src[xmap[x]] | 0xFF000000u;
        for (int x = ox + ow; x < RECORD_W; x++) row[x] = 0xFF000000u;
    }
    CVPixelBufferUnlockBaseAddress(pxb, 0);
    if (![adaptor appendPixelBuffer:pxb withPresentationTime:CMTimeMake(it->at, VIDEO_TS)]) lost("frame");
    CVPixelBufferRelease(pxb);
}

static void write_sound(struct item *it)
{
    CMBlockBufferRef block = NULL;
    size_t bytes = (size_t)it->n * 4;
    if (CMBlockBufferCreateWithMemoryBlock(kCFAllocatorDefault, NULL, bytes, kCFAllocatorDefault, NULL, 0, bytes,
                                           kCMBlockBufferAssureMemoryNowFlag, &block) != noErr ||
        CMBlockBufferReplaceDataBytes(it->pcm, block, 0, bytes) != noErr) {
        if (block) CFRelease(block);
        lost("piece of sound");
        return;
    }
    CMSampleBufferRef sb = NULL;
    if (CMAudioSampleBufferCreateReadyWithPacketDescriptions(kCFAllocatorDefault, block, audio_fmt, it->n,
                                                             CMTimeMake(it->at, RECORD_RATE), NULL, &sb) != noErr) {
        CFRelease(block);
        lost("piece of sound");
        return;
    }
    if (![audio_in appendSampleBuffer:sb]) lost("piece of sound");
    CFRelease(sb);
    CFRelease(block);
}

/* Hand over whatever the writer will take now. Returns how much went. */
static int pump(void)
{
    int moved = 0;
    @autoreleasepool {
        for (;;) {
            int now = 0;
            if (writer.status == AVAssetWriterStatusFailed) break;
            if (vq && video_in.readyForMoreMediaData) {
                struct item *it = take(&vq, &vq_end);
                vq_len--;
                write_frame(it);
                free(it->px);
                free(it);
                now = 1;
            }
            if (aq && audio_in.readyForMoreMediaData) {
                struct item *it = take(&aq, &aq_end);
                write_sound(it);
                free(it->pcm);
                free(it);
                now = 1;
            }
            if (!now) break;
            moved++;
        }
    }
    return moved;
}

/* Is the writer waiting for sound the game has not made yet? */
static int wants_sound(void) { return !aq && audio_in.readyForMoreMediaData; }

/* px (w x h) made ow x oh: every new dot is the average of what it covers.
 * Across, a dot of px is ow parts wide and a new one w parts; down, oh and h. */
static uint32_t *averaged(const uint32_t *px, unsigned w, unsigned h, unsigned ow, unsigned oh)
{
    uint32_t *out = malloc((size_t)ow * oh * 4);
    uint32_t *line = malloc((size_t)ow * 3 * 4), *sum = calloc((size_t)ow * 3, 4);   /* below 2^32: 255 * w * h */
    uint64_t all = (uint64_t)w * h;
    unsigned y = 0, need = h;                      /* the new line, and the parts it still lacks */
    for (unsigned sy = 0; sy < h; sy++) {
        const uint32_t *s = px + (size_t)sy * w;
        unsigned sx = 0, left = ow;                /* the dot of px, and its parts not yet used */
        for (unsigned x = 0; x < ow; x++) {
            uint32_t r = 0, g = 0, b = 0;
            for (unsigned want = w; want;) {
                unsigned n = left < want ? left : want;
                r += (s[sx] >> 16 & 0xFFu) * n;
                g += (s[sx] >> 8 & 0xFFu) * n;
                b += (s[sx] & 0xFFu) * n;
                want -= n;
                if (!(left -= n)) { sx++; left = ow; }
            }
            line[3 * x] = r; line[3 * x + 1] = g; line[3 * x + 2] = b;
        }
        for (unsigned have = oh; have;) {
            unsigned n = have < need ? have : need;
            for (unsigned i = 0; i < 3 * ow; i++) sum[i] += line[i] * n;
            have -= n;
            if (need -= n) continue;
            for (unsigned x = 0; x < ow; x++) {
                uint32_t c = 0;
                for (unsigned i = 0; i < 3; i++) c = c << 8 | (uint32_t)((sum[3 * x + i] + all / 2) / all);
                out[(size_t)y * ow + x] = c;
            }
            memset(sum, 0, (size_t)ow * 3 * 4);
            y++;
            need = h;
        }
    }
    free(line);
    free(sum);
    return out;
}

void record_frame(const uint32_t *px, unsigned w, unsigned h, double seconds)
{
    record_frame_large(px, w, h, w, h, seconds);
}

void record_frame_large(const uint32_t *px, unsigned w, unsigned h, unsigned fw, unsigned fh, double seconds)
{
    if (!writer || !w || !h) return;
    struct item *it = calloc(1, sizeof *it);
    it->at = llroundl(vtime * VIDEO_TS);
    vtime += seconds;
    int ox, oy, ow, oh;
    record_place(fw, fh, &ox, &oy, &ow, &oh);
    it->fw = fw;
    it->fh = fh;
    if ((w != fw || h != fh) && ((unsigned)ow % w || (unsigned)oh % h)) {
        it->w = (unsigned)ow;
        it->h = (unsigned)oh;
        it->px = averaged(px, w, h, it->w, it->h);
    } else {
        it->w = w;
        it->h = h;
        it->px = malloc((size_t)w * h * 4);
        memcpy(it->px, px, (size_t)w * h * 4);
    }
    frames++;
    put(&vq, &vq_end, it);
    vq_len++;
    pump();
    /* the encoder far behind: wait for it (the game slows, the movie
     * loses nothing), unless it is waiting for sound */
    for (int waited = 0; vq_len > MAX_QUEUED && !wants_sound() && waited < 10000; waited++) {
        pause_a_moment();
        if (pump()) waited = 0;
    }
}

void record_audio(const int16_t *lr, int n)
{
    if (!writer || n <= 0) return;
    struct item *it = calloc(1, sizeof *it);
    it->at = samples;
    it->n = n;
    it->pcm = malloc((size_t)n * 4);
    memcpy(it->pcm, lr, (size_t)n * 4);
    samples += n;
    put(&aq, &aq_end, it);
    pump();
}

void record_fill_silence(void)
{
    if (!writer) return;
    long long want = llroundl(vtime * RECORD_RATE) - samples;
    static const int16_t zero[2 * 2048];
    while (want > 0) {
        int n = want > 2048 ? 2048 : (int)want;
        record_audio(zero, n);
        want -= n;
    }
}

void record_stop(void)
{
    if (!writer) return;
    @autoreleasepool {
        /* everything still waiting goes first (giving up after 10 s with
         * nothing taken, which only a broken writer would do) */
        for (int waited = 0; (vq || aq) && waited < 10000; waited++) {
            if (pump()) waited = 0;
            else pause_a_moment();
        }
        if (vq || aq) lost(vq ? "frame" : "piece of sound");
        while (vq) { struct item *it = take(&vq, &vq_end); free(it->px); free(it); }
        while (aq) { struct item *it = take(&aq, &aq_end); free(it->pcm); free(it); }
        vq_len = 0;
        /* the movie ends with the later of the picture and the sound */
        long long vend = llroundl(vtime * VIDEO_TS), aend = samples * VIDEO_TS / RECORD_RATE;
        [writer endSessionAtSourceTime:CMTimeMake(vend > aend ? vend : aend, VIDEO_TS)];
        [video_in markAsFinished];
        [audio_in markAsFinished];
        __block volatile int finished = 0;
        [writer finishWritingWithCompletionHandler:^{ finished = 1; }];
        while (!finished) pause_a_moment();
        if (writer.status == AVAssetWriterStatusCompleted)
            fprintf(stderr, "recorded %lld frame(s) and %lld sound sample(s) (%.3f s) to %s\n", frames, samples,
                    (double)vtime, movie_path);
        else
            fprintf(stderr, "the recording to %s failed: %s\n", movie_path,
                    writer.error ? [[writer.error localizedDescription] UTF8String] : "?");
        drop_writer();
    }
}
