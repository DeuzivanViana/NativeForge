/*
 * The job thread and the output queue.
 *
 * LVGL is not thread-safe, so the tools never touch it: they run on one job thread and call
 * out_line()/out_rtt(), which append to a queue under a mutex. An LVGL timer on the UI thread
 * empties the queue every 50 ms into the log and the ping chart, and notices when the job ends.
 */
#include <SDL.h>            /* renames main() to SDL_main, which the SDL2 host activity calls */

#include "lvgl.h"
#include "lv_nativeforge.h"
#include "tracer.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const DNS_SERVERS[] = { "1.1.1.1", "8.8.8.8", "9.9.9.9", "208.67.222.222", NULL };
const char *const DNS_SERVER_NAMES[] = { "1.1.1.1 Cloudflare", "8.8.8.8 Google", "9.9.9.9 Quad9", "208.67.222.222 OpenDNS", NULL };

typedef struct {
    out_style style;
    bool is_rtt;
    double ms;
    char *text;
} out_item;

static pthread_mutex_t queue_lock = PTHREAD_MUTEX_INITIALIZER;
static out_item *queue;
static size_t queue_count, queue_capacity;
static atomic_bool cancel_requested, job_active, job_done;
static pthread_t job_thread;
static job_request job;

static void push(out_item item)
{
    pthread_mutex_lock(&queue_lock);
    if (queue_count == queue_capacity) {
        size_t capacity = queue_capacity ? queue_capacity * 2 : 256;
        out_item *grown = realloc(queue, capacity * sizeof *grown);
        if (grown == NULL) {
            pthread_mutex_unlock(&queue_lock);
            free(item.text);
            return;
        }
        queue = grown;
        queue_capacity = capacity;
    }
    queue[queue_count++] = item;
    pthread_mutex_unlock(&queue_lock);
}

void out_line(out_style style, const char *format, ...)
{
    char buffer[1024];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    out_item item = { style, false, 0, strdup(buffer) };
    if (item.text != NULL) push(item);
}

void out_rtt(double ms)
{
    out_item item = { OUT_TEXT, true, ms, NULL };
    push(item);
}

bool job_cancelled(void) { return atomic_load(&cancel_requested); }
bool job_running(void) { return atomic_load(&job_active); }
void job_cancel(void) { atomic_store(&cancel_requested, true); }

static void *job_main(void *unused)
{
    (void)unused;
    target t;
    if (!parse_target(job.target, &t)) {
        out_line(OUT_BAD, "Type a host name, an IP address or a URL");
    } else {
        switch (job.tool) {
        case TOOL_DNS: run_dns(t.host, job.dns_type, DNS_SERVERS[job.dns_server]); break;
        case TOOL_PING: run_ping(t.host, job.ping_count); break;
        case TOOL_TRACE: run_trace(t.host, job.trace_names, DNS_SERVERS[job.dns_server]); break;
        case TOOL_PORTS: {
            char only[8];
            snprintf(only, sizeof only, "%d", t.port);
            run_ports(t.host, t.port ? only : job.ports);  /* "host:port" checks just that port */
            break;
        }
        case TOOL_TLS: run_tls(t.host, t.port ? t.port : 443); break;
        case TOOL_HTTP: run_http(t.url); break;
        case TOOL_WHOIS:
            /* Registries know registered names: "www.example.com" is asked as "example.com". */
            run_whois(strncmp(t.host, "www.", 4) == 0 ? t.host + 4 : t.host);
            break;
        default: break;
        }
    }
    if (job_cancelled()) out_line(OUT_DIM, "Stopped.");
    atomic_store(&job_done, true);
    return NULL;
}

bool job_start(const job_request *request)
{
    if (atomic_load(&job_active)) return false;
    job = *request;
    atomic_store(&cancel_requested, false);
    atomic_store(&job_done, false);
    atomic_store(&job_active, true);
    if (pthread_create(&job_thread, NULL, job_main, NULL) != 0) {
        atomic_store(&job_active, false);
        return false;
    }
    return true;
}

/* UI thread: moves the queued output into the screen. */
static void drain(lv_timer_t *timer)
{
    (void)timer;
    pthread_mutex_lock(&queue_lock);
    out_item *items = queue;
    size_t count = queue_count;
    queue = NULL;
    queue_count = queue_capacity = 0;
    pthread_mutex_unlock(&queue_lock);
    for (size_t i = 0; i < count; i++) {
        if (items[i].is_rtt) ui_add_rtt(items[i].ms);
        else ui_append(items[i].style, items[i].text);
        free(items[i].text);
    }
    free(items);
    if (count > 0) ui_flush();
    if (atomic_load(&job_active) && atomic_load(&job_done)) {
        pthread_join(job_thread, NULL);
        atomic_store(&job_active, false);
        drain(NULL);  /* whatever the job printed last */
        ui_job_finished();
    }
}

int main(int argc, char *argv[])
{
    (void)argc;
    (void)argv;
    if (lv_nativeforge_init(LV_NATIVEFORGE_SCALE_PIXELS) == NULL) return 1;
    char *dir = lv_nativeforge_data_dir("@PROJECT_NAME@");
    ui_build(dir != NULL ? dir : "");
    SDL_free(dir);
    lv_timer_create(drain, 50, NULL);
    lv_nativeforge_run();
    if (job_running()) {
        job_cancel();  /* every wait in the tools ends within about a second */
        pthread_join(job_thread, NULL);
    }
    return 0;
}
