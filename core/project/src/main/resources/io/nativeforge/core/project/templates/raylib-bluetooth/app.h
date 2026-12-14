// The program's state and its screens (main.cpp, screens.cpp, detail.cpp).
#pragma once

#include "halo.h"
#include "ui.h"

enum Tab { kDevices, kRadar, kAdapter, kTabCount };
enum Filter { kAll, kLeOnly, kClassicOnly, kNamed, kBeacons, kTrackers, kFilterCount };
enum Sort { kBySignal, kByRecent, kByName, kSortCount };

struct App {
    halo::Registry registry;
    std::vector<halo::Device> devices;  // snapshot taken by the render thread
    halo::ScanStats stats;
    uint64_t version = 0;
    double lastSnapshot = 0;
    std::vector<int> view;  // indexes into devices, filtered and sorted

    Tab tab = kDevices;
    Filter filter = kAll;
    Sort sort = kBySignal;
    bool scanning = true, le = true, classic = true, lowLatency = true;
    int forget = 1;  // index into kForgetSeconds

    bool detailOpen = false;
    std::string selected;  // address
    Scroll listScroll, detailScroll, adapterScroll;
    std::string radarFocus;

    bool gattReadAll = false;
    std::string gattAddress, gattText;
    halo::GattReport gatt;

    std::string toast;
    double toastUntil = 0;
    halo::AdapterInfo adapter;
    double adapterAt = 0;
};

constexpr double kForgetSeconds[] = {0, 60, 300};
constexpr const char* kForgetNames[] = {"Never", "After 1 min", "After 5 min"};

// Shared formatting (main.cpp).
std::string agoText(double seconds);
std::string distanceText(float metres);
std::string phyName(int phy);
const halo::Device* findDevice(const App& app, const std::string& address);
void showToast(App& app, const std::string& text);
std::string deviceReport(const halo::Device& d);
std::string devicesCsv(const App& app);

// Screens.
void drawDevices(App& app, Rectangle area);
void drawRadar(App& app, Rectangle area);
void drawAdapter(App& app, Rectangle area);
void drawDetail(App& app, Rectangle area);
