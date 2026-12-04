/*
 * Android APIs from a terminal program.
 *
 * A console program on Android is a normal Linux process, so it can call the C APIs of the
 * Android NDK directly, without Java:
 *
 *   <sys/system_properties.h>  device model, Android version, API level (system properties)
 *   <android/api-level.h>      android_get_device_api_level()
 *   <android/sensor.h>         sensors: accelerometer, gyroscope, light... (libandroid)
 *   <android/looper.h>         the event loop sensors deliver their readings to (libandroid)
 *   <android/log.h>            the Android log, "logcat" (liblog)
 *
 * plus Linux calls (sysinfo, uname, sysconf). The project links -landroid and -llog
 * (Build settings > Linker flags). This file is written in the common part of C and C++, so
 * it builds as either.
 */
#include <android/api-level.h>
#include <android/log.h>
#include <android/looper.h>
#include <android/sensor.h>
#include <sys/system_properties.h>

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/sysinfo.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

#define LOG_TAG "@PROJECT_NAME@"

/* ---- Text helpers ---- */

static void heading(const char *title)
{
    printf("\n\033[1;36m%s\033[0m\n", title);
}

static void row(const char *label, const char *value)
{
    printf("  \033[2m%-16s\033[0m %s\n", label, value[0] ? value : "(not available)");
}

/* A system property such as "ro.product.model", or "" when it is not readable. */
static void property(const char *name, char value[PROP_VALUE_MAX])
{
    value[0] = '\0';
    __system_property_get(name, value);
}

static void property_row(const char *label, const char *name)
{
    char value[PROP_VALUE_MAX];
    property(name, value);
    row(label, value);
}

/* ---- 1. Device and system ---- */

static void show_device(void)
{
    char text[128];
    struct utsname kernel;

    heading("Device (system properties)");
    property_row("Manufacturer", "ro.product.manufacturer");
    property_row("Model", "ro.product.model");
    property_row("Device", "ro.product.device");
    property_row("Android", "ro.build.version.release");
    snprintf(text, sizeof text, "%d", android_get_device_api_level());
    row("API level", text);
    property_row("Security patch", "ro.build.version.security_patch");
    property_row("Build", "ro.build.display.id");

    heading("This process (Linux)");
    if (uname(&kernel) == 0) {
        snprintf(text, sizeof text, "%s %s (%s)", kernel.sysname, kernel.release, kernel.machine);
        row("Kernel", text);
    }
    snprintf(text, sizeof text, "%d (each Android app has its own user)", (int)getuid());
    row("User id", text);
    snprintf(text, sizeof text, "%d", (int)getpid());
    row("Process id", text);
}

/* ---- 2. CPU and memory ---- */

static void show_hardware(void)
{
    char text[128];
    char abis[PROP_VALUE_MAX];
    struct sysinfo info;
    struct timespec boot;
    FILE *file;

    heading("CPU");
    property("ro.product.cpu.abilist", abis);
    row("ABIs", abis);
#if defined(__aarch64__)
    row("This program", "arm64-v8a");
#elif defined(__arm__)
    row("This program", "armeabi-v7a");
#elif defined(__x86_64__)
    row("This program", "x86_64");
#else
    row("This program", "other");
#endif
    snprintf(text, sizeof text, "%ld online of %ld", sysconf(_SC_NPROCESSORS_ONLN), sysconf(_SC_NPROCESSORS_CONF));
    row("Cores", text);
    /* Some phones hide this file from apps. */
    file = fopen("/sys/devices/system/cpu/cpu0/cpufreq/cpuinfo_max_freq", "r");
    text[0] = '\0';
    if (file != NULL) {
        long khz = 0;
        if (fscanf(file, "%ld", &khz) == 1) snprintf(text, sizeof text, "%.2f GHz (core 0)", khz / 1e6);
        fclose(file);
    }
    row("Max clock", text);

    heading("Memory and uptime");
    if (sysinfo(&info) == 0) {
        double unit = (double)info.mem_unit / (1024.0 * 1024.0);
        snprintf(text, sizeof text, "%.0f MB free of %.0f MB", info.freeram * unit, info.totalram * unit);
        row("RAM", text);
    }
    if (clock_gettime(CLOCK_BOOTTIME, &boot) == 0) {
        long minutes = (long)(boot.tv_sec / 60);
        snprintf(text, sizeof text, "%ld h %02ld min since the phone started", minutes / 60, minutes % 60);
        row("Uptime", text);
    }
}

/* ---- 3. Sensors ---- */

/* The sensor service. ASensorManager_getInstanceForPackage() replaces this call from API 26;
 * the old one works everywhere and needs no package name. */
static ASensorManager *sensor_manager(void)
{
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    return ASensorManager_getInstance();
#pragma clang diagnostic pop
}

static void list_sensors(void)
{
    ASensorManager *manager = sensor_manager();
    ASensorList list;
    int count, i;

    heading("Sensors on this device");
    count = manager != NULL ? ASensorManager_getSensorList(manager, &list) : 0;
    if (count <= 0) {
        printf("  No sensors could be listed.\n");
        return;
    }
    for (i = 0; i < count; i++) {
        printf("  %2d  %-34.34s \033[2m%s\033[0m\n", i + 1, ASensor_getName(list[i]), ASensor_getVendor(list[i]));
    }
}

/* Shows live readings of the accelerometer, gyroscope and light sensor for a few seconds. */
static void live_sensors(void)
{
    const int types[] = {ASENSOR_TYPE_ACCELEROMETER, ASENSOR_TYPE_GYROSCOPE, ASENSOR_TYPE_LIGHT};
    const ASensor *sensors[3] = {NULL, NULL, NULL};
    float accel[3] = {0, 0, 0}, gyro[3] = {0, 0, 0}, lux = -1;
    ASensorManager *manager = sensor_manager();
    ALooper *looper;
    ASensorEventQueue *queue;
    struct timespec start, now;
    int found = 0, events = 0, i;

    heading("Live sensors (6 seconds; tilt and turn the phone)");
    if (manager == NULL) {
        printf("  The sensor service is not available.\n");
        return;
    }
    /* Readings arrive on a looper: an event loop for this thread. */
    looper = ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS);
    queue = ASensorManager_createEventQueue(manager, looper, 1, NULL, NULL);
    if (queue == NULL) {
        printf("  Could not open a sensor event queue.\n");
        return;
    }
    for (i = 0; i < 3; i++) {
        sensors[i] = ASensorManager_getDefaultSensor(manager, types[i]);
        if (sensors[i] == NULL) continue;
        ASensorEventQueue_enableSensor(queue, sensors[i]);
        ASensorEventQueue_setEventRate(queue, sensors[i], 50000); /* every 50 ms, in microseconds */
        found++;
    }
    if (found == 0) {
        printf("  This device has none of these sensors.\n");
        ASensorManager_destroyEventQueue(manager, queue);
        return;
    }

    clock_gettime(CLOCK_MONOTONIC, &start);
    for (;;) {
        ASensorEvent event;
        clock_gettime(CLOCK_MONOTONIC, &now);
        if (now.tv_sec - start.tv_sec >= 6) break;
        /* Waits up to 100 ms for the next reading, then redraws the line. */
        ALooper_pollOnce(100, NULL, NULL, NULL);
        while (ASensorEventQueue_getEvents(queue, &event, 1) > 0) {
            events++;
            if (event.type == ASENSOR_TYPE_ACCELEROMETER) memcpy(accel, event.acceleration.v, sizeof accel);
            else if (event.type == ASENSOR_TYPE_GYROSCOPE) memcpy(gyro, event.vector.v, sizeof gyro);
            else if (event.type == ASENSOR_TYPE_LIGHT) lux = event.light;
        }
        printf("\r  accel %6.2f %6.2f %6.2f m/s2 | gyro %5.2f %5.2f %5.2f rad/s | light ",
               accel[0], accel[1], accel[2], gyro[0], gyro[1], gyro[2]);
        if (lux >= 0) printf("%6.0f lx ", lux); else printf("   --    ");
        fflush(stdout);
    }
    printf("\n  %d readings received.\n", events);
    if (events == 0) printf("  No readings: the phone may be blocking sensors for this app (check the privacy settings).\n");

    for (i = 0; i < 3; i++) {
        if (sensors[i] != NULL) ASensorEventQueue_disableSensor(queue, sensors[i]);
    }
    ASensorManager_destroyEventQueue(manager, queue);
}

/* ---- 4. Android log ---- */

static void write_log(void)
{
    static int count = 0;
    count++;
    __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "Hello from the terminal! Message %d", count);
    __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "Warnings and errors are colored in log viewers");
    heading("Android log");
    printf("  Wrote 2 lines with the tag \"%s\" (message %d).\n", LOG_TAG, count);
    printf("  See them in the editor: menu > Program log, or with \"logcat -s %s\" in the terminal.\n", LOG_TAG);
}

/* ---- Menu ---- */

int main(void)
{
    char line[32];

    printf("\033[1mAndroid APIs from C, in the terminal\033[0m\n");
    printf("No Java: these are the NDK's C functions, called directly.\n");
    show_device();

    for (;;) {
        printf("\n\033[1m1\033[0m Device  \033[1m2\033[0m CPU and memory  \033[1m3\033[0m Live sensors  "
               "\033[1m4\033[0m Sensor list  \033[1m5\033[0m Write to log  \033[1mq\033[0m Quit\n> ");
        fflush(stdout);
        if (fgets(line, sizeof line, stdin) == NULL) break;
        switch (line[0]) {
        case '1': show_device(); break;
        case '2': show_hardware(); break;
        case '3': live_sensors(); break;
        case '4': list_sensors(); break;
        case '5': write_log(); break;
        case 'q': case 'Q': return 0;
        case '\n': break;
        default: printf("Type 1 to 5, or q.\n"); break;
        }
    }
    return 0;
}
