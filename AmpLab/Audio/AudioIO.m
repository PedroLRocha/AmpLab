#import "AudioIO.h"
#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>
#include <mach/mach_time.h>
#include <stdatomic.h>

typedef struct {
    AudioUnit unit;
    AmpEngine *engine;
    float *inBuf;
    UInt32 maxFrames;
    double sampleRate;
    double ticksToSec;
    _Atomic float cpu;
} IOContext;

static OSStatus RenderCallback(void *inRefCon, AudioUnitRenderActionFlags *ioActionFlags,
                               const AudioTimeStamp *inTimeStamp, UInt32 inBusNumber,
                               UInt32 inNumberFrames, AudioBufferList *ioData) {
    IOContext *c = (IOContext *)inRefCon;
    if (inNumberFrames > c->maxFrames || ioData->mNumberBuffers == 0) {
        for (UInt32 b = 0; b < ioData->mNumberBuffers; ++b) memset(ioData->mBuffers[b].mData, 0, ioData->mBuffers[b].mDataByteSize);
        return noErr;
    }
    AudioBufferList in;
    in.mNumberBuffers = 1;
    in.mBuffers[0].mNumberChannels = 1;
    in.mBuffers[0].mDataByteSize = inNumberFrames * sizeof(float);
    in.mBuffers[0].mData = c->inBuf;
    OSStatus st = AudioUnitRender(c->unit, ioActionFlags, inTimeStamp, 1, inNumberFrames, &in);
    if (st != noErr) memset(c->inBuf, 0, inNumberFrames * sizeof(float));

    float *out = (float *)ioData->mBuffers[0].mData;
    uint64_t t0 = mach_absolute_time();
    amp_process(c->engine, c->inBuf, out, (int)inNumberFrames);
    uint64_t t1 = mach_absolute_time();
    for (UInt32 b = 1; b < ioData->mNumberBuffers; ++b) memcpy(ioData->mBuffers[b].mData, out, inNumberFrames * sizeof(float));

    double used = (double)(t1 - t0) * c->ticksToSec;
    double avail = inNumberFrames / c->sampleRate;
    float load = (float)(used / avail);
    float prev = atomic_load(&c->cpu);
    atomic_store(&c->cpu, prev * 0.95f + load * 0.05f);
    return noErr;
}

@implementation AudioIO {
    IOContext *_ctx;
    BOOL _running;
    BOOL _wasRunningBeforeInterruption;
    int _requestedFrames;
}

- (instancetype)initWithEngine:(AmpEngine *)engine {
    if ((self = [super init])) {
        _ctx = calloc(1, sizeof(IOContext));
        _ctx->engine = engine;
        _ctx->maxFrames = 4096;
        _ctx->inBuf = calloc(4096, sizeof(float));
        _ctx->sampleRate = 48000;
        mach_timebase_info_data_t tb;
        mach_timebase_info(&tb);
        _ctx->ticksToSec = (double)tb.numer / (double)tb.denom * 1e-9;
        _requestedFrames = 128;
        NSNotificationCenter *nc = [NSNotificationCenter defaultCenter];
        [nc addObserver:self selector:@selector(handleInterruption:) name:AVAudioSessionInterruptionNotification object:nil];
        [nc addObserver:self selector:@selector(handleMediaReset:) name:AVAudioSessionMediaServicesWereResetNotification object:nil];
    }
    return self;
}

- (void)dealloc {
    [[NSNotificationCenter defaultCenter] removeObserver:self];
    [self stop];
    free(_ctx->inBuf);
    free(_ctx);
}

static NSError *MakeError(NSString *msg, OSStatus code) {
    return [NSError errorWithDomain:@"AmpLab.Audio" code:code userInfo:@{NSLocalizedDescriptionKey: msg}];
}

- (BOOL)startWithBufferFrames:(int)frames error:(NSError **)error {
    [self stop];
    _requestedFrames = frames;
    AVAudioSession *s = [AVAudioSession sharedInstance];
    NSError *err = nil;
    if (![s setCategory:AVAudioSessionCategoryPlayAndRecord mode:AVAudioSessionModeMeasurement options:0 error:&err]) {
        if (error) *error = err ?: MakeError(@"Não foi possível configurar a sessão de áudio.", -1);
        return NO;
    }
    [s setPreferredSampleRate:48000 error:nil];
    [s setPreferredIOBufferDuration:(double)frames / 48000.0 error:nil];
    if (![s setActive:YES error:&err]) {
        if (error) *error = err ?: MakeError(@"Não foi possível ativar o áudio.", -2);
        return NO;
    }
    if (s.isInputAvailable == NO) {
        if (error) *error = MakeError(@"Nenhuma entrada de áudio disponível.", -3);
        return NO;
    }
    double sr = s.sampleRate > 0 ? s.sampleRate : 48000;
    _ctx->sampleRate = sr;
    amp_set_sample_rate(_ctx->engine, sr);

    AudioComponentDescription desc = {0};
    desc.componentType = kAudioUnitType_Output;
    desc.componentSubType = kAudioUnitSubType_RemoteIO;
    desc.componentManufacturer = kAudioUnitManufacturer_Apple;
    AudioComponent comp = AudioComponentFindNext(NULL, &desc);
    AudioUnit unit = NULL;
    OSStatus st = AudioComponentInstanceNew(comp, &unit);
    if (st != noErr || !unit) { if (error) *error = MakeError(@"Falha ao criar a unidade de áudio.", st); return NO; }

    UInt32 one = 1;
    AudioUnitSetProperty(unit, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Input, 1, &one, sizeof(one));
    AudioUnitSetProperty(unit, kAudioOutputUnitProperty_EnableIO, kAudioUnitScope_Output, 0, &one, sizeof(one));

    AudioStreamBasicDescription fmt = {0};
    fmt.mSampleRate = sr;
    fmt.mFormatID = kAudioFormatLinearPCM;
    fmt.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked | kAudioFormatFlagIsNonInterleaved;
    fmt.mBytesPerPacket = sizeof(float);
    fmt.mFramesPerPacket = 1;
    fmt.mBytesPerFrame = sizeof(float);
    fmt.mChannelsPerFrame = 1;
    fmt.mBitsPerChannel = 32;
    st = AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Output, 1, &fmt, sizeof(fmt));
    AudioStreamBasicDescription outFmt = fmt;
    outFmt.mChannelsPerFrame = 2;
    if (st == noErr) st = AudioUnitSetProperty(unit, kAudioUnitProperty_StreamFormat, kAudioUnitScope_Input, 0, &outFmt, sizeof(outFmt));
    UInt32 maxFrames = _ctx->maxFrames;
    AudioUnitSetProperty(unit, kAudioUnitProperty_MaximumFramesPerSlice, kAudioUnitScope_Global, 0, &maxFrames, sizeof(maxFrames));

    _ctx->unit = unit;
    AURenderCallbackStruct cb = {RenderCallback, _ctx};
    if (st == noErr) st = AudioUnitSetProperty(unit, kAudioUnitProperty_SetRenderCallback, kAudioUnitScope_Input, 0, &cb, sizeof(cb));
    if (st == noErr) st = AudioUnitInitialize(unit);
    if (st == noErr) st = AudioOutputUnitStart(unit);
    if (st != noErr) {
        AudioComponentInstanceDispose(unit);
        _ctx->unit = NULL;
        if (error) *error = MakeError([NSString stringWithFormat:@"Falha ao iniciar o áudio (código %d).", (int)st], st);
        return NO;
    }
    _running = YES;
    return YES;
}

- (void)stop {
    if (_ctx && _ctx->unit) {
        AudioOutputUnitStop(_ctx->unit);
        AudioUnitUninitialize(_ctx->unit);
        AudioComponentInstanceDispose(_ctx->unit);
        _ctx->unit = NULL;
    }
    _running = NO;
}

- (void)handleInterruption:(NSNotification *)n {
    NSUInteger type = [n.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue];
    if (type == AVAudioSessionInterruptionTypeBegan) {
        _wasRunningBeforeInterruption = _running;
        if (_ctx->unit) AudioOutputUnitStop(_ctx->unit);
        _running = NO;
    } else if (_wasRunningBeforeInterruption) {
        dispatch_async(dispatch_get_main_queue(), ^{ [self startWithBufferFrames:self->_requestedFrames error:nil]; });
    }
}

- (void)handleMediaReset:(NSNotification *)n {
    dispatch_async(dispatch_get_main_queue(), ^{
        self->_ctx->unit = NULL;   // old unit is invalid after a media services reset
        [self startWithBufferFrames:self->_requestedFrames error:nil];
    });
}

- (BOOL)running { return _running; }
- (double)sampleRate { return _ctx->sampleRate; }
- (int)bufferFrames {
    AVAudioSession *s = [AVAudioSession sharedInstance];
    return (int)lround(s.IOBufferDuration * s.sampleRate);
}
- (double)latencyMs {
    AVAudioSession *s = [AVAudioSession sharedInstance];
    return (s.inputLatency + s.outputLatency + 2.0 * s.IOBufferDuration) * 1000.0;
}
- (float)cpuLoad { return atomic_load(&_ctx->cpu); }

- (NSString *)routeDescription {
    AVAudioSessionRouteDescription *r = [AVAudioSession sharedInstance].currentRoute;
    NSString *in = r.inputs.firstObject.portName ?: @"—";
    NSString *out = r.outputs.firstObject.portName ?: @"—";
    return [NSString stringWithFormat:@"Entrada: %@  •  Saída: %@", in, out];
}

- (BOOL)headsetConnected {
    for (AVAudioSessionPortDescription *p in [AVAudioSession sharedInstance].currentRoute.outputs) {
        NSString *t = p.portType;
        if ([t isEqualToString:AVAudioSessionPortHeadphones] || [t isEqualToString:AVAudioSessionPortUSBAudio] ||
            [t isEqualToString:AVAudioSessionPortLineOut]) return YES;
    }
    return NO;
}

@end
