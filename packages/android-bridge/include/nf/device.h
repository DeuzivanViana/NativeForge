/* Part of NativeForge (android-bridge). zlib license: see LICENSE.runtime in the NativeForge sources. */
#ifndef NF_DEVICE_H
#define NF_DEVICE_H

/* Battery, network, torch, screen, theme and names. No permission is needed unless noted. */

#include "types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nf_battery {
    int percent;
    bool charging;      /* plugged in */
    float temperature;  /* degrees Celsius */
} nf_battery;

NF_API nf_result nf_battery_read(nf_battery *battery);

typedef enum nf_network {
    NF_NETWORK_NONE = 0,
    NF_NETWORK_WIFI = 1,
    NF_NETWORK_MOBILE = 2,
    NF_NETWORK_ETHERNET = 3,
    NF_NETWORK_OTHER = 4
} nf_network;

/* The network in use, and whether its data costs money. `metered` may be NULL. Needs the Internet switch. */
NF_API nf_result nf_network_read(nf_network *network, bool *metered);

/* The light of the camera. NF_UNAVAILABLE on phones without one. */
NF_API nf_result nf_torch(bool on);

/* Brightness of this program's window, 0 to 1; a negative number goes back to the user's setting. */
NF_API nf_result nf_brightness(float level);

NF_API nf_result nf_keep_screen_on(bool on);

/*
 * How many pixels at the bottom of the window the on-screen keyboard covers now, 0 while it is hidden (since 1.2).
 * It may be asked for with every frame.
 */
NF_API int nf_keyboard_height(void);

/*
 * The status bar with clock and notifications and the bar with the navigation buttons (since 1.4). `color` is 0xRRGGBB, what
 * the program has behind them: Android's icons get dark on a light one, and phones where the program does not draw there
 * itself show it. Keep out of their way: SDL_GetWindowSafeArea() tells what is left. SDL hides the bars of a window with
 * SDL_WINDOW_FULLSCREEN, so leave that flag out.
 */
NF_API nf_result nf_system_bars(bool shown, uint32_t color);

/* True when the phone uses its dark theme. */
NF_API bool nf_dark_theme(void);

typedef enum nf_info {
    NF_INFO_MANUFACTURER = 0,
    NF_INFO_MODEL = 1,
    NF_INFO_ANDROID_VERSION = 2,  /* "14" */
    NF_INFO_LANGUAGE = 3,         /* "pt-BR" */
    NF_INFO_APP_NAME = 4
} nf_info;

/* Writes a text about the phone to `out` (always ends in zero). */
NF_API nf_result nf_device_info(nf_info what, char *out, size_t size);

#ifdef __cplusplus
}
#endif

#endif
