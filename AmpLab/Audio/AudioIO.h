#import <Foundation/Foundation.h>
#include "../DSP/Engine.h"

NS_ASSUME_NONNULL_BEGIN

/// Low-latency RemoteIO wrapper: mic/line input -> AmpEngine -> output (both channels).
@interface AudioIO : NSObject

- (instancetype)initWithEngine:(AmpEngine *)engine;
- (BOOL)startWithBufferFrames:(int)frames error:(NSError **)error;
- (void)stop;

@property (nonatomic, readonly) BOOL running;
@property (nonatomic, readonly) double sampleRate;
@property (nonatomic, readonly) int bufferFrames;
@property (nonatomic, readonly) double latencyMs;
@property (nonatomic, readonly) float cpuLoad;            // 0..1 share of the audio deadline
@property (nonatomic, readonly) NSString *routeDescription;
@property (nonatomic, readonly) BOOL headsetConnected;

@end

NS_ASSUME_NONNULL_END
