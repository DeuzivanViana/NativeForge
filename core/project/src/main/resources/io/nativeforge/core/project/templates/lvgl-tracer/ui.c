/*
 * The screen, built with LVGL widgets: the target field with the on-screen keyboard, a button
 * matrix for the tools, an options row that changes with the tool, the ping chart, the output
 * log in a monospace font, and Copy / Clear. The last tool, target and options are saved.
 */
#include <SDL.h>

#include "lvgl.h"
#include "lv_nativeforge.h"
#include "tracer.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAX_LOG_LINES 1500
#define CHART_POINTS 60

static const char *const TOOL_MAP[] = { "DNS", "Ping", "Trace", "Ports", "TLS", "HTTP", "Whois", "" };
static const char *const EXAMPLES[TOOL_COUNT] = {
    "example.com", "1.1.1.1", "example.com", "scanme.nmap.org", "example.com", "http://github.com", "example.com",
};
static const char *const HINTS[TOOL_COUNT] = {
    "An IP address with A or PTR asks for its name.",
    "ICMP echo, one a second.",
    "ICMP probes with rising TTL; * is a router that stays silent.",
    "TCP connect; add :port to the target for a single port.",
    "Certificate chain, expiry, names and the negotiated cipher. Add :port for another port.",
    "Status and headers of every redirect, then the security headers.",
    "Asks IANA, then follows the referral to the registry and the registrar.",
};
static const char *const DNS_TYPES = "A\nAAAA\nCNAME\nMX\nNS\nTXT\nSOA\nCAA\nSRV\nPTR\nDS\nHTTPS\nANY";
static const int DNS_TYPE_VALUES[] = { DNS_A, DNS_AAAA, DNS_CNAME, DNS_MX, DNS_NS, DNS_TXT, DNS_SOA, DNS_CAA, DNS_SRV, DNS_PTR, DNS_DS, DNS_HTTPS, DNS_ANY };
static const int PING_COUNTS[] = { 10, 30, 100, 0 };
static const char *const PORT_SETS[] = {
    "21,22,23,25,53,80,110,143,443,445,465,587,993,995,1433,3306,3389,5432,5900,6379,8080,8443,27017",
    "80,443,3000,5000,8000,8008,8080,8443,8888,9000",
    "25,110,143,465,587,993,995",
    "1433,1521,3306,5432,6379,9200,11211,27017",
    "1-1024",
};

static lv_color_t colors[7];

static struct {
    char path[512];
    int tool, dns_type, dns_server, ping_choice, port_set;
    bool trace_names;
    char target[256];
} settings = { "", TOOL_DNS, 0, 0, 0, 0, true, "" };

static bool follow_log = true;
static lv_obj_t *input, *run_button, *run_label, *tools, *options, *hint, *chart, *log_view, *status, *keyboard;
static lv_chart_series_t *rtt_series;
static const lv_font_t *mono_font, *ui_font, *small_font;
static int32_t chart_top = 50;
static int line_count;
static uint32_t started_ms;

/* ---------------------------------------------------------------- settings */

static void save_settings(void)
{
    if (settings.path[0] == '\0') return;
    FILE *f = fopen(settings.path, "w");
    if (f == NULL) return;
    fprintf(f, "%d %d %d %d %d %d\n%s\n", settings.tool, settings.dns_type, settings.dns_server, settings.ping_choice,
            settings.port_set, settings.trace_names, settings.target);
    fclose(f);
}

static void load_settings(const char *dir)
{
    snprintf(settings.path, sizeof settings.path, "%stracer.conf", dir);
    FILE *f = fopen(settings.path, "r");
    if (f == NULL) return;
    int names = 1;
    if (fscanf(f, "%d %d %d %d %d %d\n", &settings.tool, &settings.dns_type, &settings.dns_server, &settings.ping_choice,
               &settings.port_set, &names) == 6 && fgets(settings.target, sizeof settings.target, f) != NULL)
        settings.target[strcspn(settings.target, "\r\n")] = '\0';
    fclose(f);
    settings.trace_names = names != 0;
    /* Anything out of range (an older or damaged file) goes back to the default. */
    if (settings.tool < 0 || settings.tool >= TOOL_COUNT) settings.tool = TOOL_DNS;
    if (settings.dns_type < 0 || settings.dns_type >= (int)(sizeof DNS_TYPE_VALUES / sizeof DNS_TYPE_VALUES[0])) settings.dns_type = 0;
    if (settings.dns_server < 0 || settings.dns_server > 3) settings.dns_server = 0;
    if (settings.ping_choice < 0 || settings.ping_choice > 3) settings.ping_choice = 0;
    if (settings.port_set < 0 || settings.port_set > 4) settings.port_set = 0;
}

/* ---------------------------------------------------------------- small helpers */

static lv_obj_t *row(lv_obj_t *parent)
{
    lv_obj_t *r = lv_obj_create(parent);
    lv_obj_remove_style_all(r);
    lv_obj_set_size(r, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(r, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(r, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_gap(r, LV_DPX(8), 0);
    return r;
}

static lv_obj_t *dropdown(lv_obj_t *parent, const char *choices, int selected, lv_event_cb_t changed)
{
    lv_obj_t *d = lv_dropdown_create(parent);
    lv_dropdown_set_options(d, choices);
    lv_dropdown_set_selected(d, (uint32_t)selected);
    lv_obj_set_flex_grow(d, 1);
    lv_obj_set_style_text_font(d, small_font, 0);
    lv_obj_add_event_cb(d, changed, LV_EVENT_VALUE_CHANGED, NULL);
    return d;
}

static void set_status(const char *text, lv_color_t color)
{
    lv_label_set_text(status, text);
    lv_obj_set_style_text_color(status, color, 0);
}

/* ---------------------------------------------------------------- running */

static void show_keyboard(bool show)
{
    lv_obj_set_hidden(keyboard, !show);
    if (!show) lv_obj_set_focused(input, false);
}

static void start_job(void)
{
    if (job_running()) {
        job_cancel();
        set_status("Stopping...", colors[OUT_WARN]);
        return;
    }
    show_keyboard(false);
    snprintf(settings.target, sizeof settings.target, "%s", lv_textarea_get_text(input));
    if (settings.target[0] == '\0') snprintf(settings.target, sizeof settings.target, "%s", EXAMPLES[settings.tool]);
    lv_textarea_set_text(input, settings.target);
    save_settings();
    job_request r;
    memset(&r, 0, sizeof r);
    r.tool = (tool_id)settings.tool;
    snprintf(r.target, sizeof r.target, "%s", settings.target);
    r.dns_type = DNS_TYPE_VALUES[settings.dns_type];
    r.dns_server = settings.dns_server;
    r.ping_count = PING_COUNTS[settings.ping_choice];
    r.trace_names = settings.trace_names;
    snprintf(r.ports, sizeof r.ports, "%s", PORT_SETS[settings.port_set]);
    if (settings.tool == TOOL_PING) {
        lv_chart_set_all_values(chart, rtt_series, LV_CHART_POINT_NONE);
        chart_top = 50;
        lv_chart_set_axis_range(chart, LV_CHART_AXIS_PRIMARY_Y, 0, chart_top);
    }
    if (line_count > 0) ui_append(OUT_DIM, " ");
    follow_log = true;
    if (!job_start(&r)) {
        set_status("Could not start a thread", colors[OUT_BAD]);
        return;
    }
    started_ms = lv_tick_get();
    lv_label_set_text(run_label, "Stop");
    lv_obj_set_style_bg_color(run_button, colors[OUT_BAD], 0);
    set_status("Running... tap Stop to end", colors[OUT_DIM]);
}

void ui_job_finished(void)
{
    lv_label_set_text(run_label, "Run");
    lv_obj_set_style_bg_color(run_button, colors[OUT_ACCENT], 0);
    char text[64];
    snprintf(text, sizeof text, "Done in %.1f s", (double)lv_tick_elaps(started_ms) / 1000.0);
    set_status(text, colors[OUT_DIM]);
}

/* ---------------------------------------------------------------- output */

void ui_append(out_style style, const char *text)
{
    if (line_count >= MAX_LOG_LINES) {
        lv_obj_delete(lv_obj_get_child(log_view, 0));
        line_count--;
    }
    lv_obj_t *label = lv_label_create(log_view);
    lv_label_set_text(label, text);
    lv_label_set_long_mode(label, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_width(label, lv_pct(100));
    lv_obj_set_style_text_color(label, colors[style], 0);
    lv_obj_set_style_text_font(label, mono_font, 0);
    line_count++;
}

void ui_flush(void)
{
    if (!follow_log) return;
    lv_obj_update_layout(log_view);
    lv_obj_scroll_to_y(log_view, LV_COORD_MAX, LV_ANIM_OFF);
}

/* Follow the end of the log unless the person scrolled up to read. The
 * decision is taken when they scroll, not after new lines arrive: a burst of
 * output would otherwise push the end out of reach and stop the following. */
static void on_log_scroll(lv_event_t *e)
{
    (void)e;
    follow_log = lv_obj_get_scroll_bottom(log_view) < LV_DPX(48);
}

void ui_add_rtt(double ms)
{
    if (ms < 0) {
        lv_chart_set_next_value(chart, rtt_series, LV_CHART_POINT_NONE);
        return;
    }
    int32_t value = (int32_t)(ms + 0.5);
    while (value > chart_top * 9 / 10) chart_top *= 2;
    lv_chart_set_axis_range(chart, LV_CHART_AXIS_PRIMARY_Y, 0, chart_top);
    lv_chart_set_next_value(chart, rtt_series, value);
}

static void on_copy(lv_event_t *e)
{
    (void)e;
    size_t size = 1, used = 0;
    for (int i = 0; i < line_count; i++) size += strlen(lv_label_get_text(lv_obj_get_child(log_view, i))) + 1;
    char *all = malloc(size);
    if (all == NULL) return;
    for (int i = 0; i < line_count; i++) {
        const char *line = lv_label_get_text(lv_obj_get_child(log_view, i));
        size_t n = strlen(line);
        memcpy(all + used, line, n);
        used += n;
        all[used++] = '\n';
    }
    all[used] = '\0';
    SDL_SetClipboardText(all);
    free(all);
    char text[64];
    snprintf(text, sizeof text, "Copied %d lines", line_count);
    set_status(text, colors[OUT_GOOD]);
}

static void on_clear(lv_event_t *e)
{
    (void)e;
    lv_obj_clean(log_view);
    line_count = 0;
    follow_log = true;
    lv_chart_set_all_values(chart, rtt_series, LV_CHART_POINT_NONE);
}

/* ---------------------------------------------------------------- options per tool */

static void on_dns_type(lv_event_t *e) { settings.dns_type = (int)lv_dropdown_get_selected(lv_event_get_target_obj(e)); save_settings(); }
static void on_dns_server(lv_event_t *e) { settings.dns_server = (int)lv_dropdown_get_selected(lv_event_get_target_obj(e)); save_settings(); }
static void on_ping_count(lv_event_t *e) { settings.ping_choice = (int)lv_dropdown_get_selected(lv_event_get_target_obj(e)); save_settings(); }
static void on_port_set(lv_event_t *e) { settings.port_set = (int)lv_dropdown_get_selected(lv_event_get_target_obj(e)); save_settings(); }
static void on_names(lv_event_t *e)
{
    settings.trace_names = lv_obj_is_checked(lv_event_get_target_obj(e));
    save_settings();
}

static void build_options(void)
{
    lv_obj_clean(options);
    char servers[160] = "";
    for (int i = 0; DNS_SERVER_NAMES[i] != NULL; i++) {
        strcat(servers, DNS_SERVER_NAMES[i]);
        if (DNS_SERVER_NAMES[i + 1] != NULL) strcat(servers, "\n");
    }
    switch (settings.tool) {
    case TOOL_DNS:
        dropdown(options, DNS_TYPES, settings.dns_type, on_dns_type);
        dropdown(options, servers, settings.dns_server, on_dns_server);
        break;
    case TOOL_PING:
        dropdown(options, "10 pings\n30 pings\n100 pings\nUntil stopped", settings.ping_choice, on_ping_count);
        break;
    case TOOL_TRACE: {
        lv_obj_t *sw = lv_switch_create(options);
        lv_obj_set_checked(sw, settings.trace_names);
        lv_obj_add_event_cb(sw, on_names, LV_EVENT_VALUE_CHANGED, NULL);
        lv_obj_t *label = lv_label_create(options);
        lv_label_set_text(label, "Names via");
        lv_obj_set_style_text_font(label, small_font, 0);
        dropdown(options, servers, settings.dns_server, on_dns_server);
        break;
    }
    case TOOL_PORTS:
        dropdown(options, "Common services (23)\nWeb (10)\nMail (7)\nDatabases (8)\nPorts 1-1024", settings.port_set, on_port_set);
        break;
    default: break;
    }
    lv_label_set_text(hint, HINTS[settings.tool]);
    lv_obj_set_hidden(chart, settings.tool != TOOL_PING);
    lv_textarea_set_placeholder_text(input, EXAMPLES[settings.tool]);
}

static void on_tool(lv_event_t *e)
{
    uint32_t selected = lv_buttonmatrix_get_selected_button(lv_event_get_target_obj(e));
    if (selected >= TOOL_COUNT || (int)selected == settings.tool) return;
    settings.tool = (int)selected;
    build_options();
    save_settings();
}

/* ---------------------------------------------------------------- the screen */

static void on_input(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_FOCUSED) show_keyboard(true);
    else if (code == LV_EVENT_READY) start_job();
    else if (code == LV_EVENT_CANCEL || code == LV_EVENT_DEFOCUSED) show_keyboard(false);
}

static void on_run(lv_event_t *e)
{
    (void)e;
    start_job();
}

void ui_build(const char *data_dir)
{
    load_settings(data_dir);
    lv_display_t *display = lv_display_get_default();
    colors[OUT_TEXT] = lv_color_hex(0xdbe4ee);
    colors[OUT_TITLE] = lv_color_hex(0xffffff);
    colors[OUT_DIM] = lv_color_hex(0x7d8a9c);
    colors[OUT_GOOD] = lv_color_hex(0x4ade80);
    colors[OUT_WARN] = lv_color_hex(0xfbbf24);
    colors[OUT_BAD] = lv_color_hex(0xf87171);
    colors[OUT_ACCENT] = lv_color_hex(0x38d9c0);
    ui_font = lv_nativeforge_font(15);
    small_font = lv_nativeforge_font(13);
    /* A real monospace font lines up dig and traceroute columns; Montserrat if there is none. */
    mono_font = NULL;
    if (access("/system/fonts/DroidSansMono.ttf", R_OK) == 0) mono_font = lv_tiny_ttf_create_file("A:/system/fonts/DroidSansMono.ttf", LV_DPX(12));
    else if (access("/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", R_OK) == 0)
        mono_font = lv_tiny_ttf_create_file("A:/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", LV_DPX(12));
    if (mono_font == NULL) mono_font = lv_nativeforge_font(12);
    lv_theme_default_init(display, colors[OUT_ACCENT], lv_color_hex(0x64748b), true, ui_font);

    lv_obj_t *screen = lv_screen_active();
    lv_obj_set_style_bg_color(screen, lv_color_hex(0x0a0e14), 0);
    lv_obj_set_flex_flow(screen, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(screen, LV_DPX(10), 0);
    lv_obj_set_style_pad_gap(screen, LV_DPX(8), 0);

    lv_obj_t *title = row(screen);
    lv_obj_t *name = lv_label_create(title);
    lv_label_set_text(name, LV_SYMBOL_WIFI "  Tracer");
    lv_obj_set_style_text_color(name, colors[OUT_ACCENT], 0);
    lv_obj_set_style_text_font(name, lv_nativeforge_font(18), 0);

    lv_obj_t *top = row(screen);
    input = lv_textarea_create(top);
    lv_textarea_set_one_line(input, true);
    lv_obj_set_flex_grow(input, 1);
    lv_obj_set_style_text_font(input, ui_font, 0);
    lv_textarea_set_text(input, settings.target);
    lv_obj_add_event_cb(input, on_input, LV_EVENT_ALL, NULL);
    run_button = lv_button_create(top);
    lv_obj_set_size(run_button, LV_DPX(84), LV_SIZE_CONTENT);
    lv_obj_set_style_bg_color(run_button, colors[OUT_ACCENT], 0);
    run_label = lv_label_create(run_button);
    lv_label_set_text(run_label, "Run");
    lv_obj_set_style_text_color(run_label, lv_color_hex(0x05110e), 0);
    lv_obj_center(run_label);
    lv_obj_add_event_cb(run_button, on_run, LV_EVENT_CLICKED, NULL);

    tools = lv_buttonmatrix_create(screen);
    lv_buttonmatrix_set_map(tools, TOOL_MAP);
    lv_buttonmatrix_set_button_ctrl_all(tools, LV_BUTTONMATRIX_CTRL_CHECKABLE);
    lv_buttonmatrix_set_one_checked(tools, true);
    lv_buttonmatrix_set_button_ctrl(tools, (uint32_t)settings.tool, LV_BUTTONMATRIX_CTRL_CHECKED);
    lv_obj_set_size(tools, lv_pct(100), LV_DPX(44));
    lv_obj_set_style_pad_all(tools, LV_DPX(3), 0);
    lv_obj_set_style_pad_gap(tools, LV_DPX(3), 0);
    lv_obj_set_style_text_font(tools, small_font, LV_PART_ITEMS);
    lv_obj_add_event_cb(tools, on_tool, LV_EVENT_VALUE_CHANGED, NULL);

    options = row(screen);
    hint = lv_label_create(screen);
    lv_obj_set_width(hint, lv_pct(100));
    lv_label_set_long_mode(hint, LV_LABEL_LONG_MODE_WRAP);
    lv_obj_set_style_text_font(hint, small_font, 0);
    lv_obj_set_style_text_color(hint, colors[OUT_DIM], 0);

    chart = lv_chart_create(screen);
    lv_obj_set_size(chart, lv_pct(100), LV_DPX(110));
    lv_chart_set_type(chart, LV_CHART_TYPE_LINE);
    lv_chart_set_point_count(chart, CHART_POINTS);
    lv_chart_set_update_mode(chart, LV_CHART_UPDATE_MODE_SHIFT);
    lv_chart_set_div_line_count(chart, 4, 0);
    lv_chart_set_axis_range(chart, LV_CHART_AXIS_PRIMARY_Y, 0, chart_top);
    lv_obj_set_style_size(chart, LV_DPX(3), LV_DPX(3), LV_PART_INDICATOR);
    lv_obj_set_style_line_width(chart, LV_DPX(2), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(chart, lv_color_hex(0x111822), 0);
    rtt_series = lv_chart_add_series(chart, colors[OUT_ACCENT], LV_CHART_AXIS_PRIMARY_Y);
    lv_chart_set_all_values(chart, rtt_series, LV_CHART_POINT_NONE);

    log_view = lv_obj_create(screen);
    lv_obj_set_width(log_view, lv_pct(100));
    lv_obj_set_flex_grow(log_view, 1);
    lv_obj_set_flex_flow(log_view, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(log_view, LV_DPX(8), 0);
    lv_obj_set_style_pad_gap(log_view, LV_DPX(2), 0);
    lv_obj_set_style_bg_color(log_view, lv_color_hex(0x05080c), 0);
    lv_obj_set_style_border_color(log_view, lv_color_hex(0x1c2733), 0);
    lv_obj_add_event_cb(log_view, on_log_scroll, LV_EVENT_SCROLL, NULL);

    lv_obj_t *bottom = row(screen);
    status = lv_label_create(bottom);
    lv_obj_set_flex_grow(status, 1);
    lv_obj_set_style_text_font(status, small_font, 0);
    lv_label_set_long_mode(status, LV_LABEL_LONG_MODE_DOTS);
    set_status("Ready", colors[OUT_DIM]);
    lv_obj_t *copy = lv_button_create(bottom);
    lv_obj_t *label = lv_label_create(copy);
    lv_label_set_text(label, LV_SYMBOL_COPY " Copy");
    lv_obj_set_style_text_font(label, small_font, 0);
    lv_obj_add_event_cb(copy, on_copy, LV_EVENT_CLICKED, NULL);
    lv_obj_t *clear = lv_button_create(bottom);
    label = lv_label_create(clear);
    lv_label_set_text(label, LV_SYMBOL_TRASH " Clear");
    lv_obj_set_style_text_font(label, small_font, 0);
    lv_obj_add_event_cb(clear, on_clear, LV_EVENT_CLICKED, NULL);

    keyboard = lv_keyboard_create(lv_layer_top());
    lv_keyboard_set_textarea(keyboard, input);
    lv_obj_set_hidden(keyboard, true);

    build_options();
}
