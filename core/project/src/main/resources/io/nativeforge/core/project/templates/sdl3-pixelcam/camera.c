/*
 * Android's camera, in C: the NDK's Camera2 API (libcamera2ndk) sends frames to an AImageReader
 * (libmediandk), which hands them over as YUV pixels.
 *
 *   ACameraManager -> ACameraDevice -> ACameraCaptureSession -> AImageReader -> camera_acquire()
 *
 * The API reports through callbacks on its own threads. They only set atomic values here; all
 * the work happens on the thread that calls these functions, so nothing needs a lock.
 * Everything used exists since Android 7.0 (API level 24).
 */
#include "pixelcam.h"

#include <SDL3/SDL.h>
#include <math.h>
#include <stdlib.h>

#ifdef __ANDROID__

#include <camera/NdkCameraManager.h>
#include <camera/NdkCameraMetadata.h>
#include <media/NdkImageReader.h>

static struct {
    ACameraManager *manager;
    ACameraDevice *device;
    AImageReader *reader;
    ACaptureSessionOutputContainer *outputs;
    ACaptureSessionOutput *output;
    ACameraOutputTarget *target;
    ACaptureRequest *request;
    ACameraCaptureSession *session;
    AImage *image;  /* between camera_acquire() and camera_release() */
    int rotation;
    bool front, has_light;
} cam;

static SDL_AtomicInt lost;        /* 1: the camera reported an error or was taken away */
static SDL_AtomicInt darkness;    /* 0 to 1000 */

/* ---- callbacks, on the camera's threads ---- */

static void on_disconnected(void *context, ACameraDevice *device)
{
    (void)context;
    (void)device;
    SDL_SetAtomicInt(&lost, 1);
}

static void on_error(void *context, ACameraDevice *device, int error)
{
    (void)context;
    (void)device;
    SDL_Log("The camera stopped: error %d", error);
    SDL_SetAtomicInt(&lost, 1);
}

static void on_session(void *context, ACameraCaptureSession *session)
{
    (void)context;
    (void)session;
}

/* Every frame comes with the settings the phone chose. A long exposure and a high sensitivity
 * mean there is little light: the old sensor would have struggled. */
static void on_completed(void *context, ACameraCaptureSession *session, ACaptureRequest *request, const ACameraMetadata *result)
{
    (void)context;
    (void)session;
    (void)request;
    ACameraMetadata_const_entry iso, exposure;
    if (ACameraMetadata_getConstEntry(result, ACAMERA_SENSOR_SENSITIVITY, &iso) != ACAMERA_OK || iso.count == 0) return;
    if (ACameraMetadata_getConstEntry(result, ACAMERA_SENSOR_EXPOSURE_TIME, &exposure) != ACAMERA_OK || exposure.count == 0) return;
    float milliseconds = (float)exposure.data.i64[0] / 1e6f;
    float effort = (float)iso.data.i32[0] / 100.0f * milliseconds;  /* about 1 in the sun, 60 in a room, 1000 at night */
    float dark = effort > 20 ? log2f(effort / 20) / 6 : 0;
    SDL_SetAtomicInt(&darkness, (int)(SDL_min(dark, 1.0f) * 1000));
}

/* ---- choosing ---- */

static bool has_value(const ACameraMetadata *info, uint32_t tag, uint8_t wanted)
{
    ACameraMetadata_const_entry entry;
    if (ACameraMetadata_getConstEntry(info, tag, &entry) != ACAMERA_OK) return false;
    for (uint32_t i = 0; i < entry.count; i++) {
        if (entry.data.u8[i] == wanted) return true;
    }
    return false;
}

/* The camera on the wanted side, or any other. Returns its description; id is copied. */
static ACameraMetadata *choose_camera(bool front, char *id, size_t id_size)
{
    ACameraIdList *list = NULL;
    ACameraMetadata *chosen = NULL;
    if (ACameraManager_getCameraIdList(cam.manager, &list) != ACAMERA_OK) return NULL;
    for (int i = 0; i < list->numCameras; i++) {
        ACameraMetadata *info = NULL;
        if (ACameraManager_getCameraCharacteristics(cam.manager, list->cameraIds[i], &info) != ACAMERA_OK) continue;
        ACameraMetadata_const_entry facing;
        bool known = ACameraMetadata_getConstEntry(info, ACAMERA_LENS_FACING, &facing) == ACAMERA_OK && facing.count > 0;
        bool match = known && (facing.data.u8[0] == ACAMERA_LENS_FACING_FRONT) == front;
        if (chosen != NULL && !match) {
            ACameraMetadata_free(info);
            continue;
        }
        if (chosen != NULL) ACameraMetadata_free(chosen);
        chosen = info;
        cam.front = known && facing.data.u8[0] == ACAMERA_LENS_FACING_FRONT;
        SDL_strlcpy(id, list->cameraIds[i], id_size);
        if (match) break;  /* the first one on each side is the main camera */
    }
    ACameraManager_deleteCameraIdList(list);
    return chosen;
}

/* The smallest 4:3 size that has a pixel for each one of the best old phone (1280 x 960).
 * More would only cost time: the filter throws the rest away. */
static bool choose_size(const ACameraMetadata *info, int *width, int *height)
{
    ACameraMetadata_const_entry sizes;
    if (ACameraMetadata_getConstEntry(info, ACAMERA_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, &sizes) != ACAMERA_OK) return false;
    float best = 0;
    for (uint32_t i = 0; i + 3 < sizes.count; i += 4) {  /* format, width, height, is input */
        const int32_t *s = sizes.data.i32 + i;
        if (s[0] != AIMAGE_FORMAT_YUV_420_888 || s[3] != 0) continue;
        float area = (float)s[1] * (float)s[2];
        bool enough = s[1] >= 1280 && s[2] >= 960, four_thirds = SDL_abs(s[1] * 3 - s[2] * 4) <= 16;
        float score = enough ? 1e12f / area : area / 1e6f;
        if (four_thirds) score *= 4;
        if (score > best) {
            best = score;
            *width = s[1];
            *height = s[2];
        }
    }
    return best > 0;
}

static void set_byte(uint32_t tag, uint8_t value) { ACaptureRequest_setEntry_u8(cam.request, tag, 1, &value); }

/* Old phones had no autofocus, and today's processors clean up what the filter wants dirty. */
static void set_up_request(const ACameraMetadata *info)
{
    ACameraMetadata_const_entry nearest, hyperfocal;
    bool can_focus = ACameraMetadata_getConstEntry(info, ACAMERA_LENS_INFO_MINIMUM_FOCUS_DISTANCE, &nearest) == ACAMERA_OK &&
                     nearest.count > 0 && nearest.data.f[0] > 0;
    if (can_focus && has_value(info, ACAMERA_CONTROL_AF_AVAILABLE_MODES, ACAMERA_CONTROL_AF_MODE_OFF)) {
        /* Fixed focus: sharp from a meter or two to the horizon, blurred up close. */
        float distance = 0.5f;  /* 1 / meters */
        if (ACameraMetadata_getConstEntry(info, ACAMERA_LENS_INFO_HYPERFOCAL_DISTANCE, &hyperfocal) == ACAMERA_OK &&
            hyperfocal.count > 0 && hyperfocal.data.f[0] > 0) {
            distance = hyperfocal.data.f[0];
        }
        distance = SDL_min(distance, nearest.data.f[0]);
        set_byte(ACAMERA_CONTROL_AF_MODE, ACAMERA_CONTROL_AF_MODE_OFF);
        ACaptureRequest_setEntry_float(cam.request, ACAMERA_LENS_FOCUS_DISTANCE, 1, &distance);
    }
    if (has_value(info, ACAMERA_NOISE_REDUCTION_AVAILABLE_NOISE_REDUCTION_MODES, ACAMERA_NOISE_REDUCTION_MODE_OFF)) {
        set_byte(ACAMERA_NOISE_REDUCTION_MODE, ACAMERA_NOISE_REDUCTION_MODE_OFF);
    }
    if (has_value(info, ACAMERA_EDGE_AVAILABLE_EDGE_MODES, ACAMERA_EDGE_MODE_OFF)) set_byte(ACAMERA_EDGE_MODE, ACAMERA_EDGE_MODE_OFF);
}

static bool start_repeating(void)
{
    ACameraCaptureSession_captureCallbacks callbacks = { .onCaptureCompleted = on_completed };
    return ACameraCaptureSession_setRepeatingRequest(cam.session, &callbacks, 1, &cam.request, NULL) == ACAMERA_OK;
}

/* ---- opening and closing ---- */

static bool step(const char *what, int status)
{
    if (status == 0) return true;  /* ACAMERA_OK and AMEDIA_OK */
    SDL_Log("Camera: %s failed (%d)", what, status);
    return false;
}

static bool open_device(const ACameraMetadata *info, const char *id)
{
    int width = 0, height = 0;
    if (!choose_size(info, &width, &height)) return step("finding a YUV size", -1);
    SDL_Log("Camera %s: %d x %d", id, width, height);

    /* Three buffers: one being filtered, one ready, one being filled. */
    ANativeWindow *window = NULL;  /* belongs to the reader */
    if (!step("AImageReader_new", AImageReader_new(width, height, AIMAGE_FORMAT_YUV_420_888, 3, &cam.reader))) return false;
    if (!step("AImageReader_getWindow", AImageReader_getWindow(cam.reader, &window))) return false;

    static ACameraDevice_StateCallbacks device_callbacks = { .onDisconnected = on_disconnected, .onError = on_error };
    if (!step("openCamera", ACameraManager_openCamera(cam.manager, id, &device_callbacks, &cam.device))) return false;

    if (!step("creating the outputs", ACaptureSessionOutputContainer_create(&cam.outputs))) return false;
    if (!step("creating the output", ACaptureSessionOutput_create(window, &cam.output))) return false;
    if (!step("adding the output", ACaptureSessionOutputContainer_add(cam.outputs, cam.output))) return false;
    if (!step("creating the request", ACameraDevice_createCaptureRequest(cam.device, TEMPLATE_PREVIEW, &cam.request))) return false;
    if (!step("creating the target", ACameraOutputTarget_create(window, &cam.target))) return false;
    if (!step("adding the target", ACaptureRequest_addTarget(cam.request, cam.target))) return false;
    set_up_request(info);

    static const ACameraCaptureSession_stateCallbacks session_callbacks = { .onClosed = on_session, .onReady = on_session, .onActive = on_session };
    if (!step("creating the session", ACameraDevice_createCaptureSession(cam.device, cam.outputs, &session_callbacks, &cam.session))) return false;
    return step("starting", start_repeating() ? 0 : -1);
}

bool camera_open(bool front)
{
    camera_close();
    SDL_SetAtomicInt(&lost, 0);
    SDL_SetAtomicInt(&darkness, 0);
    cam.manager = ACameraManager_create();
    char id[64] = "";
    ACameraMetadata *info = cam.manager != NULL ? choose_camera(front, id, sizeof id) : NULL;
    bool ok = false;
    if (info != NULL) {
        ACameraMetadata_const_entry orientation;
        if (ACameraMetadata_getConstEntry(info, ACAMERA_SENSOR_ORIENTATION, &orientation) == ACAMERA_OK && orientation.count > 0) {
            cam.rotation = orientation.data.i32[0];
        }
        cam.has_light = has_value(info, ACAMERA_FLASH_INFO_AVAILABLE, ACAMERA_FLASH_INFO_AVAILABLE_TRUE);
        ok = open_device(info, id);
        ACameraMetadata_free(info);
    }
    if (!ok) camera_close();
    return ok;
}

void camera_close(void)
{
    camera_release();
    if (cam.session != NULL) ACameraCaptureSession_close(cam.session);
    if (cam.device != NULL) ACameraDevice_close(cam.device);  /* waits for the callbacks */
    if (cam.request != NULL) ACaptureRequest_free(cam.request);
    if (cam.target != NULL) ACameraOutputTarget_free(cam.target);
    if (cam.outputs != NULL) ACaptureSessionOutputContainer_free(cam.outputs);
    if (cam.output != NULL) ACaptureSessionOutput_free(cam.output);
    if (cam.reader != NULL) AImageReader_delete(cam.reader);
    if (cam.manager != NULL) ACameraManager_delete(cam.manager);
    SDL_zero(cam);
}

bool camera_failed(void) { return SDL_GetAtomicInt(&lost) != 0; }
bool camera_has_light(void) { return cam.has_light; }

void camera_set_light(bool on)
{
    if (cam.session == NULL || !cam.has_light) return;
    set_byte(ACAMERA_FLASH_MODE, on ? ACAMERA_FLASH_MODE_TORCH : ACAMERA_FLASH_MODE_OFF);
    if (!start_repeating()) SDL_SetAtomicInt(&lost, 1);
}

/* ---- frames ---- */

bool camera_acquire(camera_frame *out)
{
    if (cam.reader == NULL) return false;
    camera_release();
    if (AImageReader_acquireLatestImage(cam.reader, &cam.image) != AMEDIA_OK) {
        cam.image = NULL;  /* nothing new yet */
        return false;
    }
    int32_t width = 0, height = 0, y_stride = 0, uv_stride = 0, uv_pixel = 0;
    int length = 0;
    uint8_t *y = NULL, *u = NULL, *v = NULL;
    bool ok = AImage_getWidth(cam.image, &width) == AMEDIA_OK && AImage_getHeight(cam.image, &height) == AMEDIA_OK &&
              AImage_getPlaneRowStride(cam.image, 0, &y_stride) == AMEDIA_OK &&
              AImage_getPlaneRowStride(cam.image, 1, &uv_stride) == AMEDIA_OK &&
              AImage_getPlanePixelStride(cam.image, 1, &uv_pixel) == AMEDIA_OK &&
              AImage_getPlaneData(cam.image, 0, &y, &length) == AMEDIA_OK &&
              AImage_getPlaneData(cam.image, 1, &u, &length) == AMEDIA_OK &&
              AImage_getPlaneData(cam.image, 2, &v, &length) == AMEDIA_OK;
    if (!ok) {
        camera_release();
        return false;
    }
    *out = (camera_frame){
        .image = { y, u, v, width, height, y_stride, uv_stride, uv_pixel },
        .rotation = cam.rotation,
        .front = cam.front,
        .darkness = (float)SDL_GetAtomicInt(&darkness) / 1000.0f,
    };
    return true;
}

void camera_release(void)
{
    if (cam.image != NULL) AImage_delete(cam.image);
    cam.image = NULL;
}

#else  /* a computer: only the test scene */

bool camera_open(bool front) { (void)front; return false; }
void camera_close(void) {}
bool camera_failed(void) { return false; }
bool camera_has_light(void) { return false; }
void camera_set_light(bool on) { (void)on; }
bool camera_acquire(camera_frame *out) { (void)out; return false; }
void camera_release(void) {}

#endif

/* ---- test scene ---- */

enum { SCENE_W = 720, SCENE_H = 960 };
static uint8_t *scene;

static void paint(float rgb[3], float r, float g, float b)
{
    rgb[0] = r;
    rgb[1] = g;
    rgb[2] = b;
}

/* A house on a sunny day: flat colors, thin lines and a bright sun, to see what the filter does. */
static void scene_color(int x, int y, float rgb[3])
{
    float fx = (float)x / SCENE_W, fy = (float)y / SCENE_H;
    float sky[3] = { 90 + 130 * fy, 150 + 90 * fy, 235 };
    SDL_memcpy(rgb, sky, sizeof sky);
    float sun = SDL_sqrtf((fx - 0.78f) * (fx - 0.78f) + (fy - 0.13f) * (fy - 0.13f) * 1.78f);
    if (sun < 0.08f) paint(rgb, 255, 250, 215);
    else if (sun < 0.25f) for (int k = 0; k < 3; k++) rgb[k] += (255 - rgb[k]) * (0.25f - sun) * 4;
    if (fy > 0.50f + 0.05f * SDL_sinf(fx * 7)) paint(rgb, 70 + 60 * fx, 120 + 30 * fy, 50);  /* hills */
    if (fy > 0.72f) paint(rgb, 95, 95 + 12 * SDL_sinf(fx * 160), 60);  /* grass */
    float roof = SDL_fabsf(fx - 0.40f) * 0.62f + 0.33f;
    if (fy > roof && fy < 0.48f) paint(rgb, (y / 8) % 2 ? 170 : 135, 52, 38);  /* tiles */
    if (fx > 0.19f && fx < 0.61f && fy >= 0.48f && fy < 0.80f) paint(rgb, 228, 214, 186);  /* wall */
    if (fx > 0.24f && fx < 0.36f && fy > 0.53f && fy < 0.64f) {  /* window */
        if ((x / 6) % 3 == 0 || (y / 6) % 4 == 0) paint(rgb, 250, 250, 250);
        else paint(rgb, 40, 60, 90);
    }
    if (fx > 0.44f && fx < 0.55f && fy > 0.58f && fy < 0.80f) paint(rgb, 60, 45, 120);  /* door */
    if (fx > 0.70f && fx < 0.74f && fy > 0.55f && fy < 0.82f) paint(rgb, 80, 55, 35);  /* tree */
    if ((fx - 0.72f) * (fx - 0.72f) + (fy - 0.50f) * (fy - 0.50f) < 0.014f) paint(rgb, 30 + 25 * ((x ^ y) & 7) / 7.0f, 95, 35);
    if (fy > 0.90f) {  /* color bars */
        static const uint8_t bars[8][3] = { { 235, 235, 235 }, { 235, 235, 16 }, { 16, 235, 235 }, { 16, 235, 16 },
                                            { 235, 16, 235 }, { 235, 16, 16 }, { 16, 16, 235 }, { 16, 16, 16 } };
        const uint8_t *b = bars[SDL_min(x * 8 / SCENE_W, 7)];
        paint(rgb, b[0], b[1], b[2]);
    }
}

bool scene_acquire(camera_frame *out)
{
    const size_t luma = (size_t)SCENE_W * SCENE_H, chroma = luma / 4;
    if (scene == NULL) {
        scene = malloc(luma + 2 * chroma);
        if (scene == NULL) return false;
        for (int y = 0; y < SCENE_H; y++) {
            for (int x = 0; x < SCENE_W; x++) {
                float c[3];
                scene_color(x, y, c);
                scene[y * SCENE_W + x] = (uint8_t)(0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2]);
                if (x % 2 != 0 || y % 2 != 0) continue;
                int i = y / 2 * (SCENE_W / 2) + x / 2;
                scene[luma + (size_t)i] = (uint8_t)(128 - 0.168f * c[0] - 0.331f * c[1] + 0.499f * c[2]);
                scene[luma + chroma + (size_t)i] = (uint8_t)(128 + 0.499f * c[0] - 0.418f * c[1] - 0.081f * c[2]);
            }
        }
    }
    *out = (camera_frame){
        .image = { scene, scene + luma, scene + luma + chroma, SCENE_W, SCENE_H, SCENE_W, SCENE_W / 2, 1 },
        .darkness = 0.1f,
    };
    return true;
}

void scene_free(void)
{
    free(scene);
    scene = NULL;
}
