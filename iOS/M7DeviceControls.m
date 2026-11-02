#import "M7DeviceControls.h"
#import "M7RAWConfiguration.h"
#import "../Core/M7Math.h"
#import <math.h>
#import <limits.h>

static BOOL M7Fail(NSError **error, NSString *reason) {
    if (error) *error = [NSError errorWithDomain:@"Manual7" code:1
        userInfo:@{NSLocalizedDescriptionKey: reason}];
    return NO;
}

@implementation M7DeviceControls

- (instancetype)initWithDevice:(AVCaptureDevice *)device {
    if ((self = [super init])) _device = device;
    return self;
}

- (NSDictionary<NSString *, id> *)capabilities {
    AVCaptureDevice *d = self.device;
    AVCaptureDeviceFormat *f = d.activeFormat;
    int first = 0, last = 0;
    BOOL grid = m7_shutter_range(CMTimeGetSeconds(f.minExposureDuration),
                                CMTimeGetSeconds(f.maxExposureDuration), &first, &last);
    return @{@"deviceID": d.uniqueID, @"deviceType": d.deviceType,
             @"minISO": @(f.minISO), @"maxISO": @(f.maxISO),
             @"minSeconds": @(CMTimeGetSeconds(f.minExposureDuration)),
             @"maxSeconds": @(CMTimeGetSeconds(f.maxExposureDuration)),
             @"hasShutterGrid": @(grid), @"firstShutterIndex": @(first),
             @"lastShutterIndex": @(last),
             @"manualExposure": @([d isExposureModeSupported:AVCaptureExposureModeCustom]),
             @"manualFocus": @(d.isLockingFocusWithCustomLensPositionSupported),
             @"exposureLock": @([d isExposureModeSupported:AVCaptureExposureModeLocked]),
             @"focusLock": @([d isFocusModeSupported:AVCaptureFocusModeLocked]),
             @"minEV": @(d.minExposureTargetBias), @"maxEV": @(d.maxExposureTargetBias)};
}

- (BOOL)setISO:(float)iso shutterIndex:(int)index
    completion:(void (^)(CMTime))completion error:(NSError **)error {
    AVCaptureDevice *d = self.device;
    if (![d lockForConfiguration:error]) return NO;
    @try {
        if (![d isExposureModeSupported:AVCaptureExposureModeCustom])
            return M7Fail(error, @"Exposição manual indisponível nesta câmera.");
        AVCaptureDeviceFormat *f = d.activeFormat;
        double seconds = m7_shutter_seconds(index);
        if (!isfinite(iso) || iso < f.minISO || iso > f.maxISO ||
            !isfinite(seconds) || seconds < CMTimeGetSeconds(f.minExposureDuration) ||
            seconds > CMTimeGetSeconds(f.maxExposureDuration))
            return M7Fail(error, @"ISO ou obturador fora dos limites do formato ativo.");
        CMTime duration = CMTimeMakeWithSeconds(seconds, 1000000000);
        // CMTime quantization may cross a hardware endpoint by a nanosecond.
        if (CMTimeCompare(duration, f.minExposureDuration) < 0) duration = f.minExposureDuration;
        if (CMTimeCompare(duration, f.maxExposureDuration) > 0) duration = f.maxExposureDuration;
        [d setExposureModeCustomWithDuration:duration ISO:iso completionHandler:completion];
        return YES;
    } @finally { [d unlockForConfiguration]; }
}

- (BOOL)setManualFocus:(float)position
    completion:(void (^)(CMTime))completion error:(NSError **)error {
    AVCaptureDevice *d = self.device;
    if (![d lockForConfiguration:error]) return NO;
    @try {
        if (!d.isLockingFocusWithCustomLensPositionSupported)
            return M7Fail(error, @"Foco manual indisponível nesta câmera.");
        if (!isfinite(position) || position < 0 || position > 1)
            return M7Fail(error, @"A posição do foco deve estar entre 0 e 1.");
        [d setFocusModeLockedWithLensPosition:position completionHandler:completion];
        return YES;
    } @finally { [d unlockForConfiguration]; }
}

- (BOOL)changeExposureMode:(AVCaptureExposureMode)mode error:(NSError **)error {
    AVCaptureDevice *d = self.device;
    if (![d lockForConfiguration:error]) return NO;
    @try {
        if (![d isExposureModeSupported:mode])
            return M7Fail(error, @"Modo de exposição indisponível.");
        d.exposureMode = mode;
        return YES;
    } @finally { [d unlockForConfiguration]; }
}

- (BOOL)changeFocusMode:(AVCaptureFocusMode)mode error:(NSError **)error {
    AVCaptureDevice *d = self.device;
    if (![d lockForConfiguration:error]) return NO;
    @try {
        if (![d isFocusModeSupported:mode])
            return M7Fail(error, @"Modo de foco indisponível.");
        d.focusMode = mode;
        return YES;
    } @finally { [d unlockForConfiguration]; }
}

// Choosing AUTO/AF again also returns a tapped point of interest to center.
- (BOOL)enableAutoExposure:(NSError **)error {
    AVCaptureDevice *d = self.device;
    if (d.isExposurePointOfInterestSupported && [d lockForConfiguration:nil]) {
        d.exposurePointOfInterest = CGPointMake(.5, .5);
        [d unlockForConfiguration];
    }
    return [self changeExposureMode:AVCaptureExposureModeContinuousAutoExposure error:error];
}
- (BOOL)enableAutoFocus:(NSError **)error {
    AVCaptureDevice *d = self.device;
    if (d.isFocusPointOfInterestSupported && [d lockForConfiguration:nil]) {
        d.focusPointOfInterest = CGPointMake(.5, .5);
        [d unlockForConfiguration];
    }
    return [self changeFocusMode:AVCaptureFocusModeContinuousAutoFocus error:error];
}

- (NSDictionary<NSString *, NSNumber *> *)setPointOfInterest:(CGPoint)point error:(NSError **)error {
    if (!isfinite(point.x) || !isfinite(point.y) || point.x < 0 || point.x > 1 || point.y < 0 || point.y > 1) {
        M7Fail(error, @"O ponto de foco deve estar entre 0 e 1.");
        return nil;
    }
    AVCaptureDevice *d = self.device;
    if (![d lockForConfiguration:error]) return nil;
    @try {
        BOOL focus = d.focusMode == AVCaptureFocusModeContinuousAutoFocus && d.isFocusPointOfInterestSupported;
        BOOL exposure = d.exposureMode == AVCaptureExposureModeContinuousAutoExposure &&
            d.isExposurePointOfInterestSupported;
        if (!focus && !exposure) {
            M7Fail(error, @"Toque para focar requer foco AF ou exposição AUTO.");
            return nil;
        }
        // A new point takes effect only when the mode is assigned again.
        if (focus) { d.focusPointOfInterest = point; d.focusMode = AVCaptureFocusModeContinuousAutoFocus; }
        if (exposure) {
            d.exposurePointOfInterest = point;
            d.exposureMode = AVCaptureExposureModeContinuousAutoExposure;
        }
        return @{ @"focus":@(focus), @"exposure":@(exposure) };
    } @finally { [d unlockForConfiguration]; }
}
- (BOOL)lockExposure:(NSError **)error {
    return [self changeExposureMode:AVCaptureExposureModeLocked error:error];
}
- (BOOL)lockFocus:(NSError **)error {
    return [self changeFocusMode:AVCaptureFocusModeLocked error:error];
}

- (BOOL)setExposureBiasThirds:(NSInteger)thirds
    completion:(void (^)(CMTime))completion error:(NSError **)error {
    AVCaptureDevice *d = self.device;
    if (![d lockForConfiguration:error]) return NO;
    @try {
        if (d.exposureMode != AVCaptureExposureModeContinuousAutoExposure)
            return M7Fail(error, @"Compensação EV requer exposição automática desbloqueada.");
        double bias = (double)thirds / 3.0;
        if (bias < d.minExposureTargetBias || bias > d.maxExposureTargetBias)
            return M7Fail(error, @"Compensação EV fora dos limites da câmera.");
        [d setExposureTargetBias:(float)bias completionHandler:completion];
        return YES;
    } @finally { [d unlockForConfiguration]; }
}

- (NSDictionary *)rawCompatibilityForOutput:(AVCapturePhotoOutput *)output {
    NSArray<NSNumber *> *available = output.availableRawPhotoPixelFormatTypes ?: @[];
    NSArray<AVFileType> *rawFileTypes = output.availableRawPhotoFileTypes ?: @[];
    BOOL hasDNG = [rawFileTypes containsObject:AVFileTypeDNG];
    NSArray<NSNumber *> *dngFormats = hasDNG ?
        [output supportedRawPhotoPixelFormatTypesForFileType:AVFileTypeDNG] : @[];
    NSMutableSet<NSNumber *> *bayer = [NSMutableSet new];
    for (NSNumber *format in available)
        if ([AVCapturePhotoOutput isBayerRAWPixelFormat:format.unsignedIntValue]) [bayer addObject:format];
    NSNumber *selected = M7SelectCompatibleRAWFormat(available, dngFormats, bayer);
    NSArray<AVFileType> *photoFileTypes = output.availablePhotoFileTypes ?: @[];
    NSArray<AVVideoCodecType> *jpegCodecs = [photoFileTypes containsObject:AVFileTypeJPEG] ?
        [output supportedPhotoCodecTypesForFileType:AVFileTypeJPEG] : @[];
    return @{ @"availableRawFormats":M7DescribeRAWFormats(available, bayer),
        @"availableRawFileTypes":rawFileTypes, @"dngAvailable":@(hasDNG),
        @"dngRawFormats":M7DescribeRAWFormats(dngFormats, bayer),
        @"selectedRawFormat":selected ?: @0,
        @"selectedRawFourCC":selected ? M7RAWFourCC(selected.unsignedIntValue) : @"",
        @"availablePhotoFileTypes":photoFileTypes,
        @"jpegContainerAvailable":@([photoFileTypes containsObject:AVFileTypeJPEG]),
        @"jpegCodecForContainer":@([jpegCodecs containsObject:AVVideoCodecTypeJPEG]) };
}

- (AVCapturePhotoSettings *)rawSettingsForOutput:(AVCapturePhotoOutput *)output
    includeProcessedJPEG:(BOOL)includeJPEG diagnostic:(NSDictionary **)diagnostic
    error:(NSError **)error {
    NSDictionary *compatibility = [self rawCompatibilityForOutput:output];
    if (diagnostic) *diagnostic = compatibility;
    if (![compatibility[@"dngAvailable"] boolValue]) {
        M7Fail(error, @"O AVFoundation não ofereceu o contêiner DNG nesta sessão.");
        return nil;
    }
    NSNumber *bayer = compatibility[@"selectedRawFormat"];
    if (!bayer.unsignedIntValue) {
        M7Fail(error, @"Nenhum Bayer RAW disponível também é compatível com DNG nesta sessão.");
        return nil;
    }
    NSDictionary *processedFormat = nil;
    AVFileType processedFileType = nil;
    if (includeJPEG) {
        if (![compatibility[@"jpegContainerAvailable"] boolValue] ||
            ![compatibility[@"jpegCodecForContainer"] boolValue]) {
            M7Fail(error, @"O par codec JPEG/contêiner JPEG não está disponível nesta sessão.");
            return nil;
        }
        processedFormat = @{ AVVideoCodecKey:AVVideoCodecTypeJPEG };
        processedFileType = AVFileTypeJPEG;
    }
    AVCapturePhotoSettings *s = [AVCapturePhotoSettings
        photoSettingsWithRawPixelFormatType:bayer.unsignedIntValue rawFileType:AVFileTypeDNG
        processedFormat:processedFormat processedFileType:processedFileType];
    s.photoQualityPrioritization = AVCapturePhotoQualityPrioritizationSpeed;
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    s.autoStillImageStabilizationEnabled = NO;
#pragma clang diagnostic pop
    s.flashMode = AVCaptureFlashModeOff;
    s.highResolutionPhotoEnabled = NO;
    return s;
}

- (NSDictionary *)configureVideoFormatAtFPS:(NSInteger)fps error:(NSError **)error {
    AVCaptureDevice *device = self.device;
    AVCaptureDeviceFormat *bestFourThirds = nil;
    AVCaptureDeviceFormat *bestFallback = nil;
    int64_t bestFourScore = LLONG_MIN, bestFallbackScore = LLONG_MIN;
    double bestFourMaxRate = 0, bestFallbackMaxRate = 0;
    NSUInteger compatible = 0;
    for (AVCaptureDeviceFormat *format in device.formats) {
        BOOL supportsFPS = NO;
        double maxRate = 0;
        for (AVFrameRateRange *range in format.videoSupportedFrameRateRanges) {
            maxRate = MAX(maxRate, range.maxFrameRate);
            if (range.minFrameRate <= fps && range.maxFrameRate >= fps) supportsFPS = YES;
        }
        if (!supportsFPS) continue;
        CMVideoDimensions size = CMVideoFormatDescriptionGetDimensions(format.formatDescription);
        NSInteger width = MAX(size.width, size.height), height = MIN(size.width, size.height);
        if (width < 640 || height < 480) continue;
        ++compatible;
        int64_t pixels = (int64_t)width * height;
        double ratio = (double)width / height;
        BOOL fourThirds = fabs(ratio - 4.0/3.0) < .035;
        // Prefer the largest format up to 1920x1440. If only larger formats
        // exist, prefer the closest one to keep A10 encoding sustainable.
        int64_t budget = 1920LL * 1440LL;
        int64_t resolutionScore = pixels <= budget ? pixels : budget - (pixels - budget);
        int64_t score = resolutionScore - (int64_t)(fabs(ratio - 4.0/3.0) * 1000000.0);
        // On a tie, the format with the lowest top rate wins: the 120/240 fps
        // ones bin the sensor for slow motion and look softer at 60.
        if (fourThirds && (score > bestFourScore || (score == bestFourScore && maxRate < bestFourMaxRate))) {
            bestFourScore = score; bestFourThirds = format; bestFourMaxRate = maxRate;
        }
        if (score > bestFallbackScore || (score == bestFallbackScore && maxRate < bestFallbackMaxRate)) {
            bestFallbackScore = score; bestFallback = format; bestFallbackMaxRate = maxRate;
        }
    }
    AVCaptureDeviceFormat *selected = bestFourThirds ?: bestFallback;
    if (!selected) {
        M7Fail(error, [NSString stringWithFormat:@"Nenhum formato de vídeo compatível com %ld fps foi encontrado.", (long)fps]);
        return nil;
    }
    if (![device lockForConfiguration:error]) return nil;
    @try {
        device.activeFormat = selected;
        CMTime frameDuration = CMTimeMake(1, (int32_t)fps);
        device.activeVideoMinFrameDuration = frameDuration;
        device.activeVideoMaxFrameDuration = frameDuration;
    } @finally { [device unlockForConfiguration]; }
    CMVideoDimensions size = CMVideoFormatDescriptionGetDimensions(selected.formatDescription);
    NSInteger width = MAX(size.width, size.height), height = MIN(size.width, size.height);
    return @{ @"width":@(width), @"height":@(height), @"fps":@(fps), @"aspect":selected == bestFourThirds ? @"4:3" :
        fabs((double)width / height - 16.0/9.0) < .035 ? @"16:9" : @"other",
        @"fourThirds":@(selected == bestFourThirds), @"compatibleFormats":@(compatible),
        @"pixelFormat":@(CMFormatDescriptionGetMediaSubType(selected.formatDescription)),
        @"minISO":@(selected.minISO), @"maxISO":@(selected.maxISO),
        @"minExposure":@(CMTimeGetSeconds(selected.minExposureDuration)),
        @"maxExposure":@(CMTimeGetSeconds(selected.maxExposureDuration)) };
}

- (BOOL)applyFrameRate:(NSInteger)fps error:(NSError **)error {
    AVCaptureDevice *device = self.device;
    BOOL supported = NO;
    for (AVFrameRateRange *range in device.activeFormat.videoSupportedFrameRateRanges)
        if (range.minFrameRate <= fps && range.maxFrameRate >= fps) { supported = YES; break; }
    if (!supported) {
        M7Fail(error, [NSString stringWithFormat:@"O formato atual não suporta %ld fps.", (long)fps]);
        return NO;
    }
    if (![device lockForConfiguration:error]) return NO;
    CMTime frameDuration = CMTimeMake(1, (int32_t)fps);
    device.activeVideoMinFrameDuration = frameDuration;
    device.activeVideoMaxFrameDuration = frameDuration;
    [device unlockForConfiguration];
    return YES;
}

- (NSDictionary<NSString *, NSNumber *> *)exposureFocusSnapshot {
    AVCaptureDevice *d = self.device;
    return @{ @"exposureMode":@(d.exposureMode), @"ISO":@(d.ISO),
        @"seconds":@(CMTimeGetSeconds(d.exposureDuration)), @"bias":@(d.exposureTargetBias),
        @"focusMode":@(d.focusMode), @"lensPosition":@(d.lensPosition) };
}

- (NSDictionary<NSString *, id> *)restoreExposureFocus:(NSDictionary<NSString *, NSNumber *> *)snapshot
    completion:(void (^)(void))completion {
    AVCaptureDevice *d = self.device;
    AVCaptureDeviceFormat *f = d.activeFormat;
    NSMutableDictionary *applied = [NSMutableDictionary new];
    AVCaptureExposureMode exposure = (AVCaptureExposureMode)snapshot[@"exposureMode"].integerValue;
    AVCaptureFocusMode focus = (AVCaptureFocusMode)snapshot[@"focusMode"].integerValue;
    // Both completion handlers must fire before the caller is told the sensor settled.
    dispatch_group_t group = dispatch_group_create();
    if (![d lockForConfiguration:nil]) {
        // The caller waits on completion to clear its pending flags.
        if (completion) dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), completion);
        return @{ @"restored":@NO };
    }
    @try {
        if (exposure == AVCaptureExposureModeCustom && [d isExposureModeSupported:AVCaptureExposureModeCustom]) {
            float iso = snapshot[@"ISO"].floatValue;
            float clampedISO = MIN(f.maxISO, MAX(f.minISO, iso));
            CMTime duration = CMTimeMakeWithSeconds(snapshot[@"seconds"].doubleValue, 1000000000);
            BOOL clampedShutter = NO;
            if (CMTimeCompare(duration, f.minExposureDuration) < 0) { duration = f.minExposureDuration; clampedShutter = YES; }
            if (CMTimeCompare(duration, f.maxExposureDuration) > 0) { duration = f.maxExposureDuration; clampedShutter = YES; }
            dispatch_group_enter(group);
            [d setExposureModeCustomWithDuration:duration ISO:clampedISO completionHandler:^(__unused CMTime t) {
                dispatch_group_leave(group);
            }];
            applied[@"ISO"] = @(clampedISO); applied[@"seconds"] = @(CMTimeGetSeconds(duration));
            applied[@"clampedISO"] = @(clampedISO != iso); applied[@"clampedShutter"] = @(clampedShutter);
        } else if (exposure == AVCaptureExposureModeLocked && [d isExposureModeSupported:exposure]) {
            d.exposureMode = exposure;
        } else if ([d isExposureModeSupported:AVCaptureExposureModeContinuousAutoExposure]) {
            d.exposureMode = AVCaptureExposureModeContinuousAutoExposure;
            float bias = MIN(d.maxExposureTargetBias, MAX(d.minExposureTargetBias, snapshot[@"bias"].floatValue));
            if (bias != 0) {
                dispatch_group_enter(group);
                [d setExposureTargetBias:bias completionHandler:^(__unused CMTime t) { dispatch_group_leave(group); }];
            }
            applied[@"bias"] = @(bias);
        }
        if (focus == AVCaptureFocusModeLocked && d.isLockingFocusWithCustomLensPositionSupported) {
            // Manual focus and AF-L are both a locked lens; keep its position.
            float position = MIN(1.f, MAX(0.f, snapshot[@"lensPosition"].floatValue));
            dispatch_group_enter(group);
            [d setFocusModeLockedWithLensPosition:position completionHandler:^(__unused CMTime t) {
                dispatch_group_leave(group);
            }];
            applied[@"lensPosition"] = @(position);
        } else if ([d isFocusModeSupported:AVCaptureFocusModeContinuousAutoFocus]) {
            d.focusMode = AVCaptureFocusModeContinuousAutoFocus;
        }
    } @finally { [d unlockForConfiguration]; }
    if (completion) dispatch_group_notify(group, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), completion);
    applied[@"restored"] = @YES;
    applied[@"exposureMode"] = @(exposure); applied[@"focusMode"] = @(focus);
    return applied;
}
@end
