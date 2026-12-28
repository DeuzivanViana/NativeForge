#ifdef __ANDROID__

#include "platform/android_camera.h"

#include <SDL3/SDL.h>
#include <camera/NdkCameraMetadata.h>

#include <algorithm>
#include <cstdlib>
#include <optional>
#include <span>

namespace vigil::platform {
namespace {

constexpr media::Size kPictures{640, 480};
constexpr int kBuffers = 3;                            // one in use, one ready, one being filled
constexpr int32_t kSurfaceFormat = 0x22;               // ImageFormat.PRIVATE: what encoders take
constexpr int32_t kFramesPerSecond = 30;

struct MetadataDeleter {
    void operator()(ACameraMetadata* info) const { ACameraMetadata_free(info); }
};
using Metadata = std::unique_ptr<ACameraMetadata, MetadataDeleter>;

std::optional<ACameraMetadata_const_entry> find(const ACameraMetadata* info, uint32_t tag) {
    ACameraMetadata_const_entry entry;
    if (ACameraMetadata_getConstEntry(info, tag, &entry) != ACAMERA_OK || entry.count == 0) return std::nullopt;
    return entry;
}

bool offers(const ACameraMetadata* info, uint32_t tag, uint8_t wanted) {
    const auto entry = find(info, tag);
    return entry && std::count(entry->data.u8, entry->data.u8 + entry->count, wanted) > 0;
}

// The size this camera has that is closest to the wanted one, in pixels and in shape.
std::optional<media::Size> closestSize(const ACameraMetadata* info, int32_t format, media::Size wanted) {
    const auto sizes = find(info, ACAMERA_SCALER_AVAILABLE_STREAM_CONFIGURATIONS);
    if (!sizes) return std::nullopt;
    std::optional<media::Size> best;
    int64_t bestDistance = 0;
    for (uint32_t i = 0; i + 3 < sizes->count; i += 4) {  // format, width, height, is input
        const int32_t* each = sizes->data.i32 + i;
        if (each[0] != format || each[3] != 0) continue;
        const int64_t distance = std::abs(each[1] - wanted.width) + std::abs(each[2] - wanted.height);
        if (best && distance >= bestDistance) continue;
        best = media::Size{each[1], each[2]};
        bestDistance = distance;
    }
    return best;
}

bool succeeded(const char* what, int status) {
    if (status == 0) return true;  // ACAMERA_OK and AMEDIA_OK
    SDL_Log("Camera: %s failed (%d)", what, status);
    return false;
}

void ignoreSession(void*, ACameraCaptureSession*) {}

}  // namespace

// The camera that start() decided on.
struct AndroidCamera::Choice {
    std::string id;
    Metadata info;
    bool front = false;
    int orientation = 0;  // of the sensor, clockwise from upright
};

AndroidCamera::AndroidCamera() = default;
AndroidCamera::~AndroidCamera() { stop(); }

bool AndroidCamera::start(const watch::CameraRequest& request) {
    stop();
    lost_ = false;
    if (open(request)) return true;
    stop();
    return false;
}

bool AndroidCamera::open(const watch::CameraRequest& request) {
    manager_ = ACameraManager_create();
    ACameraIdList* list = nullptr;
    if (manager_ == nullptr || ACameraManager_getCameraIdList(manager_, &list) != ACAMERA_OK) return false;
    for (const char* id : std::span(list->cameraIds, static_cast<size_t>(list->numCameras))) {
        ACameraMetadata* raw = nullptr;
        if (ACameraManager_getCameraCharacteristics(manager_, id, &raw) != ACAMERA_OK) continue;
        Metadata info(raw);
        const auto facing = find(raw, ACAMERA_LENS_FACING), orientation = find(raw, ACAMERA_SENSOR_ORIENTATION);
        const bool front = facing && facing->data.u8[0] == ACAMERA_LENS_FACING_FRONT;
        if (choice_ && front != request.front) continue;
        choice_ = std::make_unique<Choice>(Choice{id, std::move(info), front, orientation ? orientation->data.i32[0] : 0});
        if (front == request.front) break;  // the first one on each side is the main camera
    }
    ACameraManager_deleteCameraIdList(list);
    if (!choice_) return false;

    // The front camera looks the other way, so the phone's turn counts the other way too.
    rotation_ = (choice_->orientation + (choice_->front ? request.deviceTurn : 360 - request.deviceTurn)) % 360;
    const auto pictures = closestSize(choice_->info.get(), AIMAGE_FORMAT_YUV_420_888, kPictures);
    if (!pictures) return false;
    if (!succeeded("AImageReader_new", AImageReader_new(pictures->width, pictures->height, AIMAGE_FORMAT_YUV_420_888, kBuffers, &reader_))) return false;

    ACameraDevice_StateCallbacks callbacks{};
    callbacks.context = this;
    callbacks.onDisconnected = [](void* self, ACameraDevice*) { static_cast<AndroidCamera*>(self)->lost_ = true; };
    callbacks.onError = [](void* self, ACameraDevice*, int error) {
        SDL_Log("Camera: stopped with error %d", error);
        static_cast<AndroidCamera*>(self)->lost_ = true;
    };
    if (!succeeded("opening", ACameraManager_openCamera(manager_, choice_->id.c_str(), &callbacks, &device_))) return false;

    if (const auto video = closestSize(choice_->info.get(), kSurfaceFormat, request.videoSize)) {
        encoder_ = VideoEncoder::create(*video, request.videoBitsPerSecond, rotation_);
    }
    // Some phones cannot give both at once. Then pictures without video are better than nothing.
    if (!encoder_ || !openSession(true)) {
        closeSession();
        encoder_.reset();
        if (!openSession(false)) return false;
    }
    description_ = std::string(choice_->front ? "front" : "back") + ", ";
    if (encoder_) description_ += std::to_string(encoder_->format().size.width) + " × " + std::to_string(encoder_->format().size.height) + " video";
    else description_ += "pictures only";
    return true;
}

bool AndroidCamera::openSession(bool withVideo) {
    ANativeWindow* window = nullptr;  // belongs to the reader
    if (!succeeded("AImageReader_getWindow", AImageReader_getWindow(reader_, &window))) return false;
    if (!succeeded("creating the outputs", ACaptureSessionOutputContainer_create(&outputs_))) return false;
    if (!succeeded("creating the request", ACameraDevice_createCaptureRequest(device_, withVideo ? TEMPLATE_RECORD : TEMPLATE_PREVIEW, &request_))) return false;
    if (!addOutput(window, pictures_) || (withVideo && !addOutput(encoder_->surface(), video_))) return false;
    setUpRequest();
    static const ACameraCaptureSession_stateCallbacks callbacks{nullptr, ignoreSession, ignoreSession, ignoreSession};
    if (!succeeded("creating the session", ACameraDevice_createCaptureSession(device_, outputs_, &callbacks, &session_))) return false;
    return succeeded("starting", ACameraCaptureSession_setRepeatingRequest(session_, nullptr, 1, &request_, nullptr));
}

bool AndroidCamera::addOutput(ANativeWindow* window, Output& output) {
    return succeeded("creating an output", ACaptureSessionOutput_create(window, &output.output)) &&
           succeeded("adding an output", ACaptureSessionOutputContainer_add(outputs_, output.output)) &&
           succeeded("creating a target", ACameraOutputTarget_create(window, &output.target)) &&
           succeeded("adding a target", ACaptureRequest_addTarget(request_, output.target));
}

void AndroidCamera::setUpRequest() {
    const ACameraMetadata* info = choice_->info.get();
    const auto setByte = [this](uint32_t tag, uint8_t value) { ACaptureRequest_setEntry_u8(request_, tag, 1, &value); };
    if (offers(info, ACAMERA_CONTROL_AF_AVAILABLE_MODES, ACAMERA_CONTROL_AF_MODE_CONTINUOUS_VIDEO)) {
        setByte(ACAMERA_CONTROL_AF_MODE, ACAMERA_CONTROL_AF_MODE_CONTINUOUS_VIDEO);
    }
    // A stabilized picture floats around, which looks like movement on a phone that stands still.
    setByte(ACAMERA_CONTROL_VIDEO_STABILIZATION_MODE, ACAMERA_CONTROL_VIDEO_STABILIZATION_MODE_OFF);
    // At night, fewer frames with more light in each one.
    const auto ranges = find(info, ACAMERA_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES);
    std::optional<std::pair<int32_t, int32_t>> best;
    for (uint32_t i = 0; ranges && i + 1 < ranges->count; i += 2) {
        const std::pair range{ranges->data.i32[i], ranges->data.i32[i + 1]};
        if (range.second == kFramesPerSecond && (!best || range.first < best->first)) best = range;
    }
    if (best) {
        const int32_t range[2] = {best->first, best->second};
        ACaptureRequest_setEntry_i32(request_, ACAMERA_CONTROL_AE_TARGET_FPS_RANGE, 2, range);
    }
}

void AndroidCamera::closeSession() {
    if (session_ != nullptr) ACameraCaptureSession_close(session_);
    if (request_ != nullptr) ACaptureRequest_free(request_);
    for (Output* output : {&pictures_, &video_}) {
        if (output->target != nullptr) ACameraOutputTarget_free(output->target);
        if (output->output != nullptr) ACaptureSessionOutput_free(output->output);
        *output = {};
    }
    if (outputs_ != nullptr) ACaptureSessionOutputContainer_free(outputs_);
    session_ = nullptr;
    request_ = nullptr;
    outputs_ = nullptr;
}

void AndroidCamera::stop() {
    lost_ = true;
    releaseImage();
    if (session_ != nullptr) ACameraCaptureSession_close(session_);
    session_ = nullptr;
    if (device_ != nullptr) ACameraDevice_close(device_);  // waits for the callbacks
    device_ = nullptr;
    closeSession();
    encoder_.reset();
    if (reader_ != nullptr) AImageReader_delete(reader_);
    reader_ = nullptr;
    choice_.reset();
    if (manager_ != nullptr) ACameraManager_delete(manager_);
    manager_ = nullptr;
}

void AndroidCamera::releaseImage() {
    if (image_ != nullptr) AImage_delete(image_);
    image_ = nullptr;
}

bool AndroidCamera::nextFrame(watch::CameraFrame& frame) {
    if (reader_ == nullptr) return false;
    releaseImage();
    if (AImageReader_acquireLatestImage(reader_, &image_) != AMEDIA_OK) {
        image_ = nullptr;  // nothing new yet
        return false;
    }
    media::YuvImage& out = frame.image;
    uint8_t *y = nullptr, *u = nullptr, *v = nullptr;
    int length = 0;
    const bool good = AImage_getWidth(image_, &out.width) == AMEDIA_OK && AImage_getHeight(image_, &out.height) == AMEDIA_OK &&
                      AImage_getPlaneRowStride(image_, 0, &out.lumaStride) == AMEDIA_OK && AImage_getPlaneRowStride(image_, 1, &out.chromaStride) == AMEDIA_OK &&
                      AImage_getPlanePixelStride(image_, 1, &out.chromaStep) == AMEDIA_OK && AImage_getPlaneData(image_, 0, &y, &length) == AMEDIA_OK &&
                      AImage_getPlaneData(image_, 1, &u, &length) == AMEDIA_OK && AImage_getPlaneData(image_, 2, &v, &length) == AMEDIA_OK;
    out.y = y;
    out.u = u;
    out.v = v;
    frame.rotation = rotation_;
    return good;
}

void AndroidCamera::drainVideo(const std::function<void(media::VideoSample)>& take) {
    if (encoder_) encoder_->drain(take);
}

const media::VideoFormat& AndroidCamera::videoFormat() const {
    static const media::VideoFormat none;
    return encoder_ ? encoder_->format() : none;
}

}  // namespace vigil::platform

#endif
