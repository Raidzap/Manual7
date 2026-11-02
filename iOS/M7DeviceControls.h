#import <AVFoundation/AVFoundation.h>

NS_ASSUME_NONNULL_BEGIN

// Call on the capture session owner's serial queue after configuration.
// This adapter neither owns nor reconfigures the session. The owner must not
// change device, format or modes concurrently and must wait for asynchronous
// exposure/focus completion before enabling capture.
@interface M7DeviceControls : NSObject
@property (nonatomic, readonly) AVCaptureDevice *device;
- (instancetype)initWithDevice:(AVCaptureDevice *)device;
- (instancetype)init NS_UNAVAILABLE;
- (NSDictionary<NSString *, id> *)capabilities;
- (BOOL)setISO:(float)iso shutterIndex:(int)index
    completion:(nullable void (^)(CMTime))completion error:(NSError **)error;
- (BOOL)setManualFocus:(float)position
    completion:(nullable void (^)(CMTime))completion error:(NSError **)error;
- (BOOL)enableAutoExposure:(NSError **)error;
- (BOOL)enableAutoFocus:(NSError **)error;
- (BOOL)lockExposure:(NSError **)error;
- (BOOL)lockFocus:(NSError **)error;
// Point uses AVFoundation device space: (0,0) top-left and (1,1) bottom-right
// of the landscape sensor. Only continuous AF/AE adopt it; manual and locked
// modes are left untouched. Returns @{focus, exposure} with what was moved.
- (nullable NSDictionary<NSString *, NSNumber *> *)setPointOfInterest:(CGPoint)point
    error:(NSError **)error;
// Third-stop EV bias is accepted only in continuous autoexposure mode.
- (BOOL)setExposureBiasThirds:(NSInteger)thirds
    completion:(nullable void (^)(CMTime))completion error:(NSError **)error;
// Call only with output connected to the same device/session.
// Returned settings request a genuine Bayer RAW photo in an explicitly
// validated DNG container. The optional JPEG uses an explicitly validated
// JPEG codec/container pair and is intended for the diagnostic comparison.
- (nullable AVCapturePhotoSettings *)rawSettingsForOutput:(AVCapturePhotoOutput *)output
    includeProcessedJPEG:(BOOL)includeJPEG diagnostic:(NSDictionary * _Nullable * _Nullable)diagnostic
    error:(NSError **)error;
- (NSDictionary *)rawCompatibilityForOutput:(AVCapturePhotoOutput *)output;
// Selects the best real-time 4:3 format at the requested frame rate, or the
// closest one when no 4:3 format reaches it (60 fps is 16:9 1920x1080 on the
// A10). The capture session owner must wrap this call in begin/commitConfiguration.
- (nullable NSDictionary *)configureVideoFormatAtFPS:(NSInteger)fps error:(NSError **)error;
// Locks the active format to a new fixed rate without changing the format, so
// manual exposure and focus survive. NO when the format cannot run at fps.
- (BOOL)applyFrameRate:(NSInteger)fps error:(NSError **)error;
// Exposure and focus as they are now, for restoreExposureFocus: after a format
// change (setting activeFormat makes AVFoundation reset the manual values).
- (NSDictionary<NSString *, NSNumber *> *)exposureFocusSnapshot;
// Reapplies a snapshot to the active format, clamping ISO and exposure time
// to its limits (60 fps cannot expose longer than 1/60 s). Returns what was
// applied, with clampedISO/clampedShutter when a value had to move.
- (NSDictionary<NSString *, id> *)restoreExposureFocus:(NSDictionary<NSString *, NSNumber *> *)snapshot
    completion:(nullable void (^)(void))completion;
@end

NS_ASSUME_NONNULL_END
