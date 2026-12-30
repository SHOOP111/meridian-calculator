/*
 * Meridian Studio. A Unicode Win32 front end with one sequential session.
 * The main thread owns every HWND and GDI object. The worker owns the
 * session while running. See the event handoff in "Work scheduling".
 */
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <windowsx.h>
#include <process.h>

#include <float.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>

#include "meridian.h"

#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define INPUT_CAP (MD_LINE_MAX + 1)
#define TAPE_LIMIT 128
#define TAPE_BYTES (4u * 1024u * 1024u)
#define SEARCH_CAP 160
#define WORKER_STACK (8u * 1024u * 1024u)
#define KEY_ROWS 6
#define KEY_COLS 7
#define KEY_COUNT (KEY_ROWS * KEY_COLS)
#define LINE_MAX_POINTS 16385
#define MERIDIAN_TITLE L"Meridian"
#define WINDOW_CLASS L"Meridian.Window"
#define LIST_CLASS L"Meridian.List"
#define PLOT_CLASS L"Meridian.Plot"

enum View { CALCULATOR, PLOT, TAPE };
enum Panel { MAIN_PANEL, LIBRARY, DETAILS };
enum ButtonId {
    BTN_CALC = 1, BTN_PLOT, BTN_TAPE, BTN_ANGLE, BTN_SETTINGS, BTN_LIBRARY,
    BTN_CLEAR, BTN_RUN, BTN_COPY_LAST, BTN_REUSE, BTN_COPY, BTN_DETAILS, BTN_MORE,
    BTN_FIT, BTN_HOME, BTN_ZOOM_OUT, BTN_ZOOM_IN,
    BTN_BACK, BTN_INSERT, BTN_NEWER, BTN_OLDER, BTN_EXAMPLES, BTN_FIRST_KEY,
    BTN_COUNT = BTN_FIRST_KEY + KEY_COUNT
};
enum ControlId { CTL_INPUT = 100, CTL_SEARCH, CTL_OUTPUT, CTL_LIST, CTL_CANVAS };
enum TimerId { NOTICE_TIMER = 1, PLOT_TIMER, BUSY_TIMER };
enum ButtonStyle { TAB, TOOL, GHOST, PRIMARY, NUMBER, FUNCTION, OPERATOR, MODIFIER };
enum Typeface {
    UI, SMALL, LABEL, MEDIUM, TITLE, LOGO, DIGIT, MATH, EDIT_FONT,
    RESULT, SHORT_RESULT, MONO, CODE, FONT_COUNT
};

typedef struct {
    COLORREF base, surface, inset, edge, selected, hover;
    COLORREF text, muted, faint, accent, on_accent, blue, bad, warn;
    COLORREF number, key, op, grid, axis;
} Colors;

static const Colors night = {
    RGB(14,20,30), RGB(23,32,46), RGB(17,25,37), RGB(47,61,80),
    RGB(27,63,66), RGB(42,57,75),
    RGB(239,245,251), RGB(177,193,211), RGB(136,157,181),
    RGB(96,226,194), RGB(5,40,37), RGB(153,201,255),
    RGB(255,150,142), RGB(255,204,125),
    RGB(45,58,78), RGB(29,41,58), RGB(34,56,80), RGB(34,47,65), RGB(84,107,134)
};
static const Colors daylight = {
    RGB(237,242,247), RGB(255,255,255), RGB(245,248,251), RGB(208,217,229),
    RGB(213,244,237), RGB(222,230,241),
    RGB(21,39,60), RGB(60,82,108), RGB(82,103,128),
    RGB(0,112,100), RGB(255,255,255), RGB(14,86,163),
    RGB(171,46,46), RGB(139,76,0),
    RGB(255,255,255), RGB(224,232,242), RGB(211,229,249), RGB(228,234,241), RGB(142,160,182)
};

typedef struct {
    HWND window;
    WNDPROC original;
    const wchar_t *caption;
    RECT bounds;
    enum ButtonStyle style;
    bool shown, hover;
} Button;

typedef struct {
    wchar_t *input, *text;
    MdKind kind;
    size_t column, bytes, length;
    int preview_lines, preview_length[4];
    size_t preview_offset[4];
    bool clipped;
} Record;

typedef struct {
    int current, hover, scroll, drag_y, drag_scroll;
    bool dragging;
} ListState;

enum EntryType { EXAMPLE, GRAPH_EXAMPLE, FILE_EXAMPLE, FUNCTION_NAME };
typedef struct {
    const wchar_t *group, *title, *code, *description;
    enum EntryType type;
} CatalogEntry;

typedef struct {
    CatalogEntry *items;
    wchar_t **search;
    size_t count;
    int *matches, shown;
} Catalog;

/* A transferred job holds both its request and the storage for its reply.
 * A finished plot job doubles as the UI's immutable sample cache. */
typedef struct {
    bool plot, from_editor, ok, workspace_changed;
    unsigned revision;
    DWORD selection_start, selection_end;
    char line[INPUT_CAP];
    Record result;
    char angle[12], format[12];
    int precision;
    double center, span, units_per_pixel;
    int width;
    size_t count;
    double *x, *y; /* x owns both arrays in a single allocation. */
    char error[512];
} Work;

typedef struct {
    MdSession *session;
    HANDLE thread, stop, start, done;
    Work *job;
    volatile LONG abandon_plot;
} Worker;

typedef struct {
    wchar_t formula[INPUT_CAP], problem[512];
    char expression[INPUT_CAP];
    double cx, cy, span_x, span_y;
    bool equal_units, pending, delayed, fit_pending, dirty, inside, dragging, tracing;
    POINT mouse, origin;
    double drag_cx, drag_cy;
    int w, h;
    unsigned revision;
    Work *curve;
    HBITMAP image;
    uint32_t *pixels;
} Plot;

typedef struct {
    wchar_t line[INPUT_CAP];
    DWORD start, end;
    bool fresh;
} Draft;

typedef struct {
    HINSTANCE instance;
    HWND window, input, search, output, list, canvas;
    WNDPROC input_proc;
    Button buttons[BTN_COUNT];
    HWND tab_order[BTN_COUNT + 8];
    int tab_count, key_focus;
    HFONT fonts[FONT_COUNT];
    int line_height[FONT_COUNT];
    Colors colors;
    bool light, high_contrast, keyboard_focus, short_window, low_height, compact;
    int monitor_dpi, dpi, w, h, header, margin, footer, answer_divider;
    RECT display, history, chart, panel, input_frame, output_frame;
    enum View view;
    enum Panel panel_type;
    bool second, fresh, setting_text, deleting_row;
    Draft calc_draft, graph_draft, before_recall;
    int recall;
    unsigned revision;
    Record records[TAPE_LIMIT];
    int record_count, rows[TAPE_LIMIT + 1];
    size_t record_bytes;
    ListState tape_list, catalog_list;
    Catalog catalog;
    Plot graph;
    Worker worker;
    Work *waiting;
    int precision, busy_frame;
    wchar_t angle[12], digits[32], notice[240];
    char format[12];
    bool notice_error;
} Studio;

static Studio ui;

static void layout(void);
static bool change_view(enum View next);
static void show_panel(enum Panel next);
static void run_input(void);
static void schedule(void);
static void request_plot(unsigned delay);
static void fit_y(void);
static void draw_formula(void);
static void handle_button(int id);
static void tape_menu(POINT where);
static void plot_menu(POINT where);
static void select_record(int index);
static void reveal_row(void);
static void apply_catalog_entry(void);
static void update_output(void);

static int lower(int a, int b) { return a < b ? a : b; }
static int higher(int a, int b) { return a > b ? a : b; }
static int clamp_int(int v, int lo, int hi) { return lower(higher(v,lo),hi); }
static double clamp_real(double v, double lo, double hi) { return fmin(fmax(v,lo),hi); }
static int dp(int value) { return MulDiv(value, ui.dpi, 96); }
static int width(RECT r) { return (int)(r.right - r.left); }
static int height(RECT r) { return (int)(r.bottom - r.top); }
static RECT box(int x, int y, int w, int h)
{
    RECT r = {x, y, x + w, y + h};
    return r;
}

static RECT client(HWND window)
{
    RECT r = {0};
    GetClientRect(window, &r);
    return r;
}

static void redraw(HWND window)
{
    if (window) InvalidateRect(window, NULL, FALSE);
}

static bool showing(HWND window)
{
    return window && (GetWindowLongPtrW(window, GWL_STYLE) & WS_VISIBLE) != 0;
}

static void redraw_status(void)
{
    RECT strip = box(0, ui.h - ui.footer, ui.w, ui.footer);
    InvalidateRect(ui.window, &strip, FALSE);
}

static bool surrogate_pair(wchar_t first, wchar_t second)
{
    return first >= 0xd800 && first <= 0xdbff && second >= 0xdc00 && second <= 0xdfff;
}

static size_t prefix_length(const wchar_t *text, size_t limit)
{
    size_t n = 0;
    while (n < limit && text[n]) ++n;
    if (n && surrogate_pair(text[n-1], text[n])) --n;
    return n;
}

static void notice(const wchar_t *message, bool error)
{
    size_t n = prefix_length(message, COUNT(ui.notice) - 1);
    wmemcpy(ui.notice, message, n);
    ui.notice[n] = 0;
    ui.notice_error = error;
    SetTimer(ui.window, NOTICE_TIMER, error ? 4300 : 2300, NULL);
    redraw_status();
}

/* Normalize engine replies once on the worker. Native EDIT controls and
 * CF_UNICODETEXT both expect CRLF. Expand backwards in a single allocation. */
static wchar_t *wide_text(const char *utf8, bool crlf, size_t *length)
{
    if (!utf8) utf8 = "";
    int n = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
    if (n <= 0) return NULL;
    size_t extra = 0;
    if (crlf) {
        for (const char *p = utf8; *p; ++p) {
            if (*p == '\r' && p[1] == '\n') ++p;
            else if (*p == '\r' || *p == '\n') ++extra;
        }
    }
    if (extra > SIZE_MAX / sizeof(wchar_t) - (size_t)n) return NULL;
    wchar_t *s = malloc(((size_t)n + extra) * sizeof(*s));
    if (!s) return NULL;
    if (!MultiByteToWideChar(CP_UTF8, 0, utf8, -1, s, n)) {
        free(s);
        return NULL;
    }
    size_t src = (size_t)n - 1, dst = src + extra;
    if (length) *length = dst;
    if (extra) {
        s[dst] = 0;
        while (src) {
            wchar_t ch = s[--src];
            if (ch == L'\n' || ch == L'\r') {
                if (ch == L'\n' && src && s[src-1] == L'\r') --src;
                s[--dst] = L'\n';
                s[--dst] = L'\r';
            } else {
                s[--dst] = ch;
            }
        }
    }
    return s;
}

static wchar_t *wide_string(const char *utf8)
{
    return wide_text(utf8, false, NULL);
}

static bool read_line(const wchar_t *text, char *line)
{
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, -1,
                             line, INPUT_CAP, NULL, NULL)) {
        notice(L"Use valid Unicode and at most 16,384 UTF-8 bytes per expression.", true);
        return false;
    }
    return true;
}

/* All other clipboard sources are single lines. Ownership of a successful
 * SetClipboardData transfer belongs to Windows. */
static void copy_chars(const wchar_t *text, size_t length)
{
    size_t bytes = (length + 1) * sizeof(*text);
    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, bytes);
    void *dest = data ? GlobalLock(data) : NULL;
    bool copied = false;
    if (dest) {
        memcpy(dest, text, bytes);
        GlobalUnlock(data);
        if (OpenClipboard(ui.window)) {
            copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, data) != NULL;
            CloseClipboard();
        }
    }
    if (!copied && data) GlobalFree(data);
    notice(copied ? L"Copied to the clipboard." : L"Clipboard unavailable.", !copied);
}

static void copy_text(const wchar_t *text)
{
    copy_chars(text, wcslen(text));
}

/* Work scheduling ------------------------------------------------------ */

static void release_record(Record *record)
{
    free(record->input);
    free(record->text);
    memset(record, 0, sizeof(*record));
}

static void free_work(Work *work)
{
    if (!work) return;
    release_record(&work->result);
    free(work->x);
    free(work);
}

static void session_settings(Worker *w, Work *work)
{
    const char *angle = md_angle(w->session);
    const char *format = md_format(w->session);
    snprintf(work->angle, sizeof(work->angle), "%s", angle ? angle : "rad");
    snprintf(work->format, sizeof(work->format), "%s", format ? format : "auto");
    work->precision = md_precision(w->session);
}

static void apply_settings(const Work *work)
{
    MultiByteToWideChar(CP_UTF8, 0, work->angle, -1, ui.angle, (int)COUNT(ui.angle));
    CharUpperBuffW(ui.angle, (DWORD)wcslen(ui.angle));
    memcpy(ui.format, work->format, sizeof(ui.format));
    ui.precision = work->precision;
    swprintf(ui.digits, COUNT(ui.digits), L"%d %ls", ui.precision,
             ui.precision == 1 ? L"digit" : L"digits");
}

static void calculate(Worker *worker, Work *job)
{
    size_t previous = md_revision(worker->session);
    MdReply reply = md_run(worker->session, job->line);
    job->workspace_changed = previous != md_revision(worker->session);
    Record *r = &job->result;
    r->kind = reply.kind;
    r->column = reply.column;
    if (r->kind == MD_RESULT || r->kind == MD_INFO || r->kind == MD_ERROR) {
        r->input = wide_string(job->line);
        const char *text = reply.text;
        if (!text && r->kind == MD_ERROR) text = "The calculation failed.";
        r->text = wide_text(text, true, &r->length);
    }
    md_reply_free(&reply);
    session_settings(worker, job);
    if (!r->input || !r->text) return;
    r->bytes = (wcslen(r->input) + r->length + 2) * sizeof(wchar_t);
    const wchar_t *p = r->text;
    do {
        if ((size_t)r->preview_lines == COUNT(r->preview_length)) {
            r->clipped = true;
            break;
        }
        size_t n = wcscspn(p, L"\r\n");
        size_t shown = n > 2048 ? prefix_length(p, 2048) : n;
        if (shown < n) r->clipped = true;
        r->preview_offset[r->preview_lines] = (size_t)(p - r->text);
        r->preview_length[r->preview_lines++] = (int)shown;
        p += n;
        if (*p == L'\r') ++p;
        if (*p == L'\n') ++p;
    } while (*p);
}

/* Refine in batches. A finite/nonfinite boundary, a steep segment or an
 * appreciable change of slope gets more samples. Midpoints need to remain
 * distinct even after zooming far away from the origin. */
static bool subdivide(const Work *job, size_t i)
{
    const double *x = job->x, *y = job->y;
    if (!isfinite(y[i])) return isfinite(y[i+1]);
    if (!isfinite(y[i+1])) return true;
    double rise = y[i+1] - y[i], dx = x[i+1] - x[i];
    if (fabs(rise) > 12.0 * job->units_per_pixel) return true;
    double threshold = 0.65 * job->units_per_pixel;
    if (i && isfinite(y[i-1])) {
        double extrapolated = (y[i] - y[i-1]) * (dx / (x[i] - x[i-1]));
        if (fabs(extrapolated - rise) > threshold) return true;
    }
    if (i + 2 < job->count && isfinite(y[i+2])) {
        double extrapolated = (y[i+2] - y[i+1]) * (dx / (x[i+2] - x[i+1]));
        if (fabs(extrapolated - rise) > threshold) return true;
    }
    return false;
}

static bool sample_plot(Worker *worker, Work *job)
{
    size_t capacity = (size_t)clamp_int(job->width * 6 + 1, 2049, LINE_MAX_POINTS);
    size_t intervals = (size_t)((clamp_int(job->width, 320, 4090) + 9) / 10 * 10);
    job->count = intervals + 1;
    job->x = malloc(2 * capacity * sizeof(*job->x));
    double *mid_x = NULL;
    bool *split = malloc(capacity * sizeof(*split));
    bool ok = false;
    if (!job->x || !split) goto no_memory;
    job->y = job->x + capacity;
    /* A symmetric stagger reduces aliasing of periodic functions. Keep
     * the center, viewport edges and outer overscan endpoints exact. */
    for (size_t i = 0; i < job->count; ++i) {
        size_t j = i <= intervals / 2 ? i : intervals - i;
        double position = (double)i;
        if (j && j != intervals / 2 && j != intervals / 10) {
            double shift = 0.4 * (fmod((double)j * 0.61803398874989485, 1.0) - 0.5);
            position += i == j ? shift : -shift;
        }
        double t = (position / (double)intervals - 0.5) * 1.25;
        job->x[i] = fma(t, job->span, job->center);
    }
    if (InterlockedCompareExchange(&worker->abandon_plot, 0, 0)) goto finished;
    if (!md_sample(worker->session, job->line, "x", job->x, job->y, job->count,
                   job->error, sizeof(job->error))) goto finished;

    for (int pass = 0; pass < 4 && job->count < capacity; ++pass) {
        if (WaitForSingleObject(worker->stop, 0) == WAIT_OBJECT_0 ||
            InterlockedCompareExchange(&worker->abandon_plot, 0, 0)) goto finished;
        size_t candidates = 0;
        for (size_t i = 0; i + 1 < job->count; ++i) {
            split[i] = false;
            if (!subdivide(job, i)) continue;
            double mid = 0.5 * (job->x[i] + job->x[i+1]);
            if (mid <= job->x[i] || mid >= job->x[i+1]) continue;
            split[i] = true;
            ++candidates;
        }
        if (!candidates) break;
        /* A pass can add at most min(count-1, capacity-count) points.
         * Distribute a limited last pass across the entire curve. */
        if (!mid_x) mid_x = malloc(capacity * sizeof(*mid_x));
        if (!mid_x) goto no_memory;
        double *mid_y = mid_x + capacity / 2;
        size_t quota = capacity - job->count;
        if (quota > candidates) quota = candidates;
        size_t added = 0, balance = candidates / 2;
        for (size_t i = 0; i + 1 < job->count; ++i) {
            if (!split[i]) continue;
            balance += quota;
            if (balance < candidates) {
                split[i] = false;
                continue;
            }
            balance -= candidates;
            mid_x[added++] = 0.5 * (job->x[i] + job->x[i+1]);
        }
        if (InterlockedCompareExchange(&worker->abandon_plot, 0, 0)) goto finished;
        /* All new midpoints can be outside the domain even when the
         * original curve contains valid values. Keep those as gaps. */
        if (!md_sample_range(worker->session, job->line, "x", mid_x, mid_y, added,
                             job->error, sizeof(job->error))) goto finished;
        size_t merged = job->count + added, dst = merged;
        for (size_t j = job->count; j > 0; --j) {
            job->x[--dst] = job->x[j-1];
            job->y[dst] = job->y[j-1];
            if (j > 1 && split[j-2]) {
                job->x[--dst] = mid_x[--added];
                job->y[dst] = mid_y[added];
            }
        }
        job->count = merged;
    }
    ok = true;
    goto finished;
no_memory:
    snprintf(job->error, sizeof(job->error), "Insufficient memory for the plot.");
finished:
    free(mid_x);
    free(split);
    return ok;
}

/* There is exactly one in-flight job. start publishes the request to the
 * worker, done publishes the completed reply to the message loop. The
 * abandon flag lets a superseded plot skip subsequent refinement passes. */
static unsigned __stdcall worker_main(void *argument)
{
    Worker *worker = argument;
    HANDLE events[2] = {worker->stop, worker->start};
    while (WaitForMultipleObjects(2, events, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
        Work *job = worker->job;
        if (job->plot) {
            job->ok = sample_plot(worker, job);
        } else {
            calculate(worker, job);
        }
        if (!SetEvent(worker->done)) return 1;
    }
    return 0;
}

static bool start_worker(void)
{
    Worker *worker = &ui.worker;
    worker->session = md_create();
    worker->stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    worker->start = CreateEventW(NULL, FALSE, FALSE, NULL);
    worker->done = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!worker->session || !worker->stop || !worker->start || !worker->done) return false;
    Work initial = {0};
    session_settings(worker, &initial);
    apply_settings(&initial);
    /* Deep evaluator recursion should not depend on the executable's default stack. */
    worker->thread = (HANDLE)_beginthreadex(NULL, WORKER_STACK, worker_main, worker,
                                            STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    return worker->thread != NULL;
}

static void stop_worker(void)
{
    Worker *worker = &ui.worker;
    if (worker->thread) {
        InterlockedExchange(&worker->abandon_plot, 1);
        SetEvent(worker->stop);
        WaitForSingleObject(worker->thread, INFINITE);
        CloseHandle(worker->thread);
    }
    if (worker->start) CloseHandle(worker->start);
    if (worker->done) CloseHandle(worker->done);
    if (worker->stop) CloseHandle(worker->stop);
    free_work(worker->job);
    free_work(ui.waiting);
    free_work(ui.graph.curve);
    if (worker->session) md_destroy(worker->session);
}

static bool calculating(void)
{
    return ui.waiting || (ui.worker.job && !ui.worker.job->plot);
}

static double plot_span_y(void)
{
    Plot *p = &ui.graph;
    return p->equal_units ? p->span_x * higher(1, p->h) / higher(1, p->w) : p->span_y;
}

static double plot_units_per_pixel(void)
{
    const Plot *p = &ui.graph;
    return p->equal_units ? p->span_x / higher(1, p->w) : p->span_y / higher(1, p->h);
}

/* Sampling depends on the horizontal domain and vertical scale, never on
 * the vertical offset. Keep a small margin inside the 12.5% overscan. */
static bool covers_viewport(const Work *curve)
{
    const Plot *p = &ui.graph;
    return curve && curve->width == p->w && curve->span == p->span_x &&
           curve->units_per_pixel == plot_units_per_pixel() &&
           fabs(curve->center - p->cx) <= 0.1 * p->span_x;
}

static bool plot_current(void)
{
    return covers_viewport(ui.graph.curve);
}

static bool plotting(void)
{
    const Work *job = ui.worker.job;
    return ui.graph.pending || ui.graph.delayed ||
           (job && job->plot && job->revision == ui.graph.revision);
}

static void schedule(void)
{
    Worker *worker = &ui.worker;
    Plot *p = &ui.graph;
    if (worker->job) return;
    KillTimer(ui.window, BUSY_TIMER);
    redraw_status();
    if (ui.waiting) {
        worker->job = ui.waiting;
        ui.waiting = NULL;
    } else if (p->pending && ui.view == PLOT && ui.panel_type == MAIN_PANEL) {
        p->pending = false;
        if (!p->formula[0] || p->w <= 1 || p->h <= 1) return;
        Work *job = calloc(1, sizeof(*job));
        if (!job) {
            notice(L"Insufficient memory for a plot.", true);
            return;
        }
        strcpy(job->line, p->expression);
        job->plot = true;
        job->revision = p->revision;
        job->width = p->w;
        job->center = p->cx;
        job->span = p->span_x;
        job->units_per_pixel = plot_units_per_pixel();
        InterlockedExchange(&worker->abandon_plot, 0);
        worker->job = job;
    }
    if (worker->job) {
        if (!SetEvent(worker->start)) {
            PostQuitMessage(1);
            return;
        }
        SetTimer(ui.window, BUSY_TIMER, 125, NULL);
    }
}

static void request_plot(unsigned delay)
{
    Plot *p = &ui.graph;
    const Work *job = ui.worker.job;
    bool visible = ui.view == PLOT && ui.panel_type == MAIN_PANEL &&
                   p->formula[0] && p->w > 1 && p->h > 1;
    p->dirty = true;
    redraw(ui.canvas);
    /* Only read immutable request fields while the worker is sampling.
     * A vertical pan can keep even an unfinished batch. */
    if (visible && job && job->plot && job->revision == p->revision &&
        covers_viewport(job) && !strcmp(job->line, p->expression)) return;
    ++p->revision;
    if (job && job->plot) InterlockedExchange(&ui.worker.abandon_plot, 1);
    p->pending = p->delayed = p->fit_pending = false;
    KillTimer(ui.window, PLOT_TIMER);
    if (!visible || plot_current()) return;
    p->problem[0] = 0;
    if (delay && SetTimer(ui.window, PLOT_TIMER, delay, NULL)) {
        p->delayed = true;
        return;
    }
    p->pending = true;
    schedule();
}

static void submit(const wchar_t *input, bool from_editor)
{
    if (calculating()) {
        notice(L"A calculation is already running. You can keep editing.", false);
        return;
    }
    Work *job = calloc(1, sizeof(*job));
    if (!job) {
        notice(L"Insufficient memory for a calculation.", true);
        return;
    }
    if (!read_line(input, job->line)) {
        free(job);
        return;
    }
    job->revision = ui.revision;
    job->from_editor = from_editor;
    if (from_editor)
        SendMessageW(ui.input, EM_GETSEL, (WPARAM)&job->selection_start,
                     (LPARAM)&job->selection_end);
    ui.waiting = job;
    if (ui.worker.job && ui.worker.job->plot) {
        ++ui.graph.revision;
        InterlockedExchange(&ui.worker.abandon_plot, 1);
    }
    ui.notice[0] = 0;
    schedule();
    redraw(ui.window);
}

/* The calculator, tape and catalog share the native expression editor. */

static void edit_selection(HWND editor, const wchar_t *line, DWORD len,
                           DWORD *start, DWORD *end)
{
    *start = *end = 0;
    SendMessageW(editor, EM_GETSEL, (WPARAM)start, (LPARAM)end);
    if (*end > len) *end = len;
    if (*start > *end) *start = *end;
    /* Keep replacement boundaries outside a UTF-16 surrogate pair. */
    if (*start && *start < len && surrogate_pair(line[*start - 1], line[*start])) {
        if (*start == *end) ++(*start);
        else --(*start);
    }
    if (*end && *end < len && surrogate_pair(line[*end - 1], line[*end])) ++(*end);
}

static void remember(Draft *draft)
{
    draft->line[0] = 0;
    DWORD len = (DWORD)GetWindowTextW(ui.input, draft->line, INPUT_CAP);
    edit_selection(ui.input, draft->line, len, &draft->start, &draft->end);
    draft->fresh = ui.fresh;
}

static bool put_text(const wchar_t *line, DWORD start, DWORD end)
{
    ui.setting_text = true;
    BOOL set = SetWindowTextW(ui.input, line);
    ui.setting_text = false;
    if (!set) {
        notice(L"Could not replace the expression.", true);
        return false;
    }
    ++ui.revision;
    ui.fresh = false;
    SendMessageW(ui.input, EM_SETSEL, start, end);
    SendMessageW(ui.input, EM_SCROLLCARET, 0, 0);
    redraw(ui.window);
    return true;
}

static bool restore(const Draft *draft)
{
    if (!put_text(draft->line, draft->start, draft->end)) return false;
    ui.fresh = draft->fresh;
    return true;
}

static bool load_line(const wchar_t *line)
{
    DWORD n = (DWORD)wcslen(line);
    if (!put_text(line, n, n)) return false;
    ui.recall = -1;
    SetFocus(ui.input);
    return true;
}

static void recall(int direction)
{
    if (ui.view == PLOT || !ui.record_count) return;
    if (ui.recall == -1) {
        if (direction < 0) return;
        remember(&ui.before_recall);
    }
    int next = clamp_int(ui.recall + direction, -1, ui.record_count - 1);
    if (next == -1) {
        if (!restore(&ui.before_recall)) return;
    } else {
        Record *r = &ui.records[next];
        DWORD end = (DWORD)wcslen(r->input);
        if (!put_text(r->input, end, end)) return;
        select_record(next);
    }
    ui.recall = next;
}

static int utf8_bytes(const wchar_t *text, size_t n)
{
    if (!n) return 0;
    int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text, (int)n,
                                    NULL, 0, NULL, NULL);
    return bytes ? bytes : INPUT_CAP;
}

/* Check the whole replacement before modifying the native edit control.
 * Its own length limit counts UTF-16 units, while the engine counts bytes. */
static void replace_input(const Draft *draft, const wchar_t *text, size_t caret)
{
    size_t len = wcslen(draft->line), n = wcslen(text);
    if (utf8_bytes(draft->line, draft->start) + utf8_bytes(text, n) +
        utf8_bytes(draft->line + draft->end, len - draft->end) > MD_LINE_MAX) {
        notice(L"Use valid Unicode and at most 16,384 UTF-8 bytes per expression.", true);
        return;
    }
    SendMessageW(ui.input, EM_SETSEL, draft->start, draft->end);
    SendMessageW(ui.input, EM_REPLACESEL, TRUE, (LPARAM)text);
    caret += draft->start;
    SendMessageW(ui.input, EM_SETSEL, (WPARAM)caret, (LPARAM)caret);
    SendMessageW(ui.input, EM_SCROLLCARET, 0, 0);
}

static void paste_line(void)
{
    /* Accept a single trailing line ending from a text editor. Do not
     * silently submit a truncated command or just the first of many lines. */
    wchar_t text[INPUT_CAP + 2];
    bool valid = false, available = false;
    if (OpenClipboard(ui.window)) {
        HGLOBAL data = GetClipboardData(CF_UNICODETEXT);
        const wchar_t *source = data ? GlobalLock(data) : NULL;
        if (source) {
            available = true;
            size_t units = GlobalSize(data) / sizeof(*source);
            if (units > COUNT(text)) units = COUNT(text);
            const wchar_t *end = wmemchr(source, 0, units);
            if (end) {
                wmemcpy(text, source, (size_t)(end - source) + 1);
                valid = true;
            }
            GlobalUnlock(data);
        }
        CloseClipboard();
    }
    if (!valid) {
        notice(available ? L"The clipboard text is too long or incomplete."
                         : L"No text available on the clipboard.", true);
        return;
    }
    size_t n = wcslen(text);
    if (n && text[n-1] == L'\n') text[--n] = 0;
    if (n && text[n-1] == L'\r') text[--n] = 0;
    if (!n) return;
    if (wcspbrk(text, L"\r\n")) {
        notice(L"Paste one expression at a time.", true);
        return;
    }
    Draft d;
    remember(&d);
    /* Treat a quoted path from Explorer as complete. Do not leave a
     * template extension outside the closing quote or duplicate a suffix. */
    if (d.line[0] == L':' && d.end - d.start == 4 &&
        !wcsncmp(d.line + d.start, L"FILE.", 5)) {
        const wchar_t *extension = d.line + d.end;
        size_t length = wcscspn(extension, L" ;\t");
        bool quoted = n >= 2 && text[0] == L'"' && text[n-1] == L'"';
        bool matching = n >= length &&
            CompareStringOrdinal(text + n - length, (int)length,
                                 extension, (int)length, TRUE) == CSTR_EQUAL;
        if (length == 4 && (quoted || matching) &&
            (!wcsncmp(extension, L".csv", 4) || !wcsncmp(extension, L".png", 4) ||
             !wcsncmp(extension, L".svg", 4)))
            d.end += (DWORD)length;
    }
    replace_input(&d, text, n);
}

typedef struct {
    const wchar_t *caption, *insert;
    enum ButtonStyle style;
} Key;

/* A vertical bar marks a caret or an insertion point for selected text. */
static const Key keypad[KEY_COUNT] = {
    {L"2nd", NULL, MODIFIER},   {L"sin", L"sin(|)", FUNCTION},
    {L"cos", L"cos(|)", FUNCTION}, {L"tan", L"tan(|)", FUNCTION},
    {L"ln", L"ln(|)", FUNCTION}, {L"log\u2081\u2080", L"log10(|)", FUNCTION},
    {L"\u232b", NULL, OPERATOR},

    {L"x\u00b2", L"^2", FUNCTION}, {L"x\u02b8", L"^", FUNCTION},
    {L"\u221ax", L"sqrt(|)", FUNCTION}, {L"(", L"(", FUNCTION},
    {L")", L")", FUNCTION}, {L",", L",", FUNCTION},
    {L"\u00f7", L"/", OPERATOR},

    {L"\u03c0", L"pi", FUNCTION}, {L"e", L"e", FUNCTION},
    {L"n!", L"!", FUNCTION}, {L"7", L"7", NUMBER},
    {L"8", L"8", NUMBER}, {L"9", L"9", NUMBER},
    {L"\u00d7", L"*", OPERATOR},

    {L"i", L"i", FUNCTION}, {L"|x|", L"abs(|)", FUNCTION},
    {L"1/x", L"1/(|)", FUNCTION}, {L"4", L"4", NUMBER},
    {L"5", L"5", NUMBER}, {L"6", L"6", NUMBER},
    {L"\u2212", L"-", OPERATOR},

    {L"[", L"[", FUNCTION}, {L"]", L"]", FUNCTION},
    {L";", L";", FUNCTION}, {L"1", L"1", NUMBER},
    {L"2", L"2", NUMBER}, {L"3", L"3", NUMBER},
    {L"+", L"+", OPERATOR},

    {L"Ans", L"ans", FUNCTION}, {L"x", L"x", FUNCTION},
    {L"x =", L"=", FUNCTION}, {L"0", L"0", NUMBER},
    {L".", L".", NUMBER}, {L"EE", L"e", FUNCTION},
    {L"=", NULL, PRIMARY}
};

static const Key second_keys[] = {
    {L"1st", NULL, MODIFIER}, {L"asin", L"asin(|)", FUNCTION},
    {L"acos", L"acos(|)", FUNCTION}, {L"atan", L"atan(|)", FUNCTION},
    {L"exp", L"exp(|)", FUNCTION}, {L"10\u02e3", L"10^(|)", FUNCTION},
    {L"\u232b", NULL, OPERATOR},
    {L"x\u00b3", L"^3", FUNCTION}, {L"x\u02b8", L"^", FUNCTION},
    {L"det", L"det(|)", FUNCTION}, {L"inv", L"inv(|)", FUNCTION},
    {L"mean", L"mean(|)", FUNCTION}, {L",", L",", FUNCTION}
};

static const Key *key_at(int index)
{
    return ui.second && (size_t)index < COUNT(second_keys) ?
           &second_keys[index] : &keypad[index];
}

static void insert_code(const wchar_t *code)
{
    Draft d;
    remember(&d);
    SetFocus(ui.input);
    const wchar_t *slot = wcschr(code, L'|');
    size_t n = wcslen(code), selected = d.end - d.start;
    size_t len = wcslen(d.line);
    bool fresh = ui.fresh && d.start == 0 && d.end == len;
    bool suffix = !slot && wcschr(L"^!*/+-", *code) != NULL;
    if (!slot && !selected && n == 1 && (*code == L')' || *code == L']') &&
        d.line[d.start] == *code) {
        SendMessageW(ui.input, EM_SETSEL, d.start + 1, d.start + 1);
        return;
    }
    wchar_t inserted[INPUT_CAP];
    size_t caret = 0;
    if (slot) {
        size_t prefix = (size_t)(slot - code);
        if (fresh) selected = 0;
        if (n - 1 + selected > MD_LINE_MAX) goto too_long;
        wmemcpy(inserted, code, prefix);
        wmemcpy(inserted + prefix, d.line + d.start, selected);
        wcscpy(inserted + prefix + selected, slot + 1);
        caret = selected ? n - 1 + selected : prefix;
    } else if (suffix && fresh) {
        swprintf(inserted, COUNT(inserted), L"ans%ls", code);
        caret = wcslen(inserted);
    } else if (selected && (*code == L'^' || *code == L'!')) {
        if (selected + n + 2 > MD_LINE_MAX) goto too_long;
        inserted[0] = L'(';
        wmemcpy(inserted + 1, d.line + d.start, selected);
        inserted[selected + 1] = L')';
        wcscpy(inserted + selected + 2, code);
        caret = selected + 2 + n;
    } else {
        if (n > MD_LINE_MAX) goto too_long;
        wcscpy(inserted, code);
        caret = n;
    }
    replace_input(&d, inserted, caret);
    return;
too_long:
    notice(L"The expression is too long to insert that text.", true);
}

static void press_key(int index)
{
    HWND target = ui.buttons[BTN_FIRST_KEY+index].window;
    bool navigating = ui.keyboard_focus && GetFocus() == target;
    ui.key_focus = index;
    const Key *key = key_at(index);
    if (key->insert) {
        insert_code(key->insert);
    } else if (index == 0) {
        ui.second = !ui.second;
        layout();
    } else if (index == KEY_COLS - 1) {
        SetFocus(ui.input);
        SendMessageW(ui.input, WM_CHAR, VK_BACK, 0);
    } else {
        SetFocus(ui.input);
        run_input();
        return;
    }
    if (navigating) SetFocus(target);
}

/* Tape ---------------------------------------------------------------- */

static int record_height(const Record *record)
{
    return dp(41) + (record->preview_lines == 1 ? dp(28) :
                     record->preview_lines * ui.line_height[MONO]);
}

static void remove_record(int index)
{
    if (index < 0 || index >= ui.record_count) return;
    ui.record_bytes -= ui.records[index].bytes;
    release_record(&ui.records[index]);
    --ui.record_count;
    memmove(&ui.records[index], &ui.records[index + 1],
            (size_t)(ui.record_count - index) * sizeof(Record));
    memset(&ui.records[ui.record_count], 0, sizeof(Record));
    if (ui.recall == index) ui.recall = -1;
    else if (ui.recall > index) --ui.recall;
    if (ui.tape_list.current > index) --ui.tape_list.current;
    ui.tape_list.current = lower(ui.tape_list.current, higher(ui.record_count - 1, 0));
    ui.tape_list.hover = -1;
}

static void clear_tape(void)
{
    while (ui.record_count) release_record(&ui.records[--ui.record_count]);
    ui.record_bytes = 0;
    ui.recall = -1;
    if (ui.tape_list.dragging && GetCapture() == ui.list) ReleaseCapture();
    ui.tape_list = (ListState){.hover = -1};
    ui.fresh = false;
    if (ui.panel_type == DETAILS) show_panel(MAIN_PANEL);
}

static Record *selected_record(void)
{
    return ui.record_count ? &ui.records[ui.tape_list.current] : NULL;
}

static void use_record(void)
{
    Record *r = selected_record();
    if (!r) return;
    if (ui.panel_type == DETAILS) show_panel(MAIN_PANEL);
    load_line(r->input);
}

static void copy_record(void)
{
    Record *r = selected_record();
    if (r) copy_chars(r->text, r->length);
}

static void copy_latest(void)
{
    if (ui.record_count) copy_chars(ui.records[0].text, ui.records[0].length);
}

static void update_output(void)
{
    Record *r = selected_record();
    if (!r) return;
    if (!SetWindowTextW(ui.output, r->text)) {
        SetWindowTextW(ui.output, L"");
        notice(L"Could not display this reply. Copy result is still available.", true);
    }
    SendMessageW(ui.output, EM_SETSEL, 0, 0);
    SendMessageW(ui.output, EM_SCROLLCARET, 0, 0);
    redraw(ui.window);
}

static void select_record(int index)
{
    if (!ui.record_count) return;
    ui.tape_list.current = clamp_int(index, 0, ui.record_count - 1);
    if (ui.panel_type == DETAILS) update_output();
    else if (ui.panel_type == MAIN_PANEL && showing(ui.list)) reveal_row();
    redraw(ui.list);
}

static bool add_record(Work *work, bool follow)
{
    Record *r = &work->result;
    if (!r->input || !r->text) {
        notice(L"Insufficient memory to show this result.", true);
        return false;
    }
    ListState *list = &ui.tape_list;
    int selected = list->current;
    bool reading = ui.panel_type == DETAILS || ui.recall >= 0 ||
        (ui.panel_type == MAIN_PANEL && showing(ui.list) &&
         (GetFocus() != ui.input || list->scroll || selected));
    /* A single large reply remains copyable in full. */
    while (ui.record_count && (ui.record_count == TAPE_LIMIT ||
           ui.record_bytes + r->bytes > TAPE_BYTES)) remove_record(ui.record_count - 1);
    bool preserve = !follow && reading && selected < ui.record_count;
    memmove(&ui.records[1], &ui.records[0], (size_t)ui.record_count * sizeof(Record));
    ui.records[0] = *r;
    r->input = r->text = NULL; /* The tape now owns both strings. */
    ui.record_bytes += r->bytes;
    ++ui.record_count;
    if (follow) ui.recall = -1;
    else if (ui.recall >= 0) ++ui.recall;
    list->hover = -1;
    if (preserve) {
        /* An open reply stays in the edit control, preserving selection and scroll. */
        list->current = selected + 1;
        list->scroll += record_height(&ui.records[0]);
        if (list->dragging) list->drag_scroll += record_height(&ui.records[0]);
    } else {
        list->current = list->scroll = 0;
        if (ui.panel_type == DETAILS) update_output();
    }
    return true;
}

static void highlight_error(const Work *work)
{
    if (!work->result.column) return;
    size_t offset = work->result.column - 1;
    if (offset > strlen(work->line)) return;
    while (offset && ((unsigned char)work->line[offset] & 0xc0) == 0x80) --offset;
    int pos = offset ? MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                           work->line, (int)offset, NULL, 0) : 0;
    if (offset && !pos) return;
    wchar_t line[INPUT_CAP];
    int len = GetWindowTextW(ui.input, line, INPUT_CAP);
    if (pos > len) return;
    int end = pos;
    if (pos < len) end += surrogate_pair(line[pos], line[pos+1]) ? 2 : 1;
    SendMessageW(ui.input, EM_SETSEL, pos, end);
    SendMessageW(ui.input, EM_SCROLLCARET, 0, 0);
}

static void finish_calculation(Work *work)
{
    apply_settings(work);
    MdKind kind = work->result.kind;
    bool unchanged = work->from_editor && ui.revision == work->revision &&
                     ui.panel_type == MAIN_PANEL && ui.view != PLOT && GetFocus() == ui.input;
    if (unchanged) {
        DWORD start = 0, end = 0;
        SendMessageW(ui.input, EM_GETSEL, (WPARAM)&start, (LPARAM)&end);
        unchanged = start == work->selection_start && end == work->selection_end;
    }
    if (kind == MD_QUIT) {
        ui.graph.pending = ui.graph.delayed = false;
        PostMessageW(ui.window, WM_CLOSE, 0, 0);
        return;
    }
    if (work->workspace_changed) {
        /* A change to ans, functions, variables or angle mode can affect the
         * formula even while its canvas is hidden. Never probe stale values. */
        free_work(ui.graph.curve);
        ui.graph.curve = NULL;
        ui.graph.problem[0] = 0;
        ui.graph.dirty = true;
    }
    if (kind == MD_CLEAR) {
        clear_tape();
        if (unchanged) load_line(L"");
        notice(L"Tape cleared.", false);
    } else if (kind != MD_EMPTY && add_record(work, unchanged)) {
        if (unchanged) {
            ui.fresh = kind == MD_RESULT;
            if (kind == MD_ERROR) {
                highlight_error(work);
            } else {
                SendMessageW(ui.input, EM_SETSEL, 0, -1);
            }
        }
        if (kind == MD_INFO && unchanged && ui.records[0].bytes <= TAPE_BYTES &&
            (ui.records[0].preview_lines > 1 || ui.records[0].clipped)) {
            show_panel(DETAILS);
        } else if (kind == MD_ERROR && !unchanged) {
            notice(ui.records[0].text, true);
        }
    }
    if (ui.view == PLOT) {
        bool fit = ui.graph.fit_pending;
        request_plot(0);
        if (fit && ui.panel_type == MAIN_PANEL) fit_y();
    }
    layout();
}

static void finish_job(void)
{
    Work *job = ui.worker.job;
    ui.worker.job = NULL;
    if (job->plot) {
        Plot *p = &ui.graph;
        if (job->revision == p->revision) {
            free_work(p->curve);
            p->curve = NULL;
            p->problem[0] = 0;
            if (job->ok) {
                p->curve = job;
                job = NULL;
            } else {
                if (!MultiByteToWideChar(CP_UTF8, 0, job->error, -1, p->problem,
                                         (int)COUNT(p->problem)) || !p->problem[0])
                    wcscpy(p->problem, L"Could not sample this expression.");
            }
            p->dirty = true;
            redraw(ui.canvas);
            if (p->fit_pending && p->curve) fit_y();
            p->fit_pending = false;
        }
    } else {
        finish_calculation(job);
    }
    free_work(job);
    schedule();
}

/* Library ------------------------------------------------------------- */

static const CatalogEntry examples[] = {
    {L"Numbers", L"Compute an exact fraction", L":exact 1/3 + 1/6",
     L"rational arithmetic", EXAMPLE},
    {L"Units", L"Convert a distance", L"10[km] -> m",
     L"length metres", EXAMPLE},
    {L"Plot", L"Draw a damped wave", L"exp(-x^2/20)*sin(3*x)",
     L"graph waves", GRAPH_EXAMPLE},
    {L"Algebra", L"Differentiate a formula", L":diff x^3 + sin(x)",
     L"symbolic derivative calculus", EXAMPLE},
    {L"Matrices", L"Solve a linear system", L"linsolve([2,1;1,3],[5,6])",
     L"matrix equations", EXAMPLE},
    {L"Calculus", L"Integrate over an interval", L"integrate(sin(x),x,0,pi)",
     L"area quadrature", EXAMPLE},
    {L"Numbers", L"Show 50 decimal places", L":exact -p 50 1/7",
     L"precision decimal", EXAMPLE},
    {L"Numbers", L"Find a repeating decimal", L":exact -r 1/7",
     L"fraction period recurring digits", EXAMPLE},
    {L"Programmer", L"Inspect the stored bits of 0.1", L":bits 0.1",
     L"IEEE 754 binary64 floating point rounding", EXAMPLE},
    {L"Measurements", L"Propagate radius uncertainty to area",
     L":uncertainty pi*r^2 ; r=2[cm],0.01", L"measurement error standard deviation", EXAMPLE},
    {L"Numbers", L"Use complex numbers", L"sqrt(-1) + 2i",
     L"imaginary", EXAMPLE},
    {L"Numbers", L"Read a hexadecimal number", L"0xff + 1",
     L"base hex", EXAMPLE},
    {L"Session", L"Save a variable", L"x = 2",
     L"assign define", EXAMPLE},
    {L"Session", L"Define a function", L"f(t) = t^2 + 1",
     L"user defined formula", EXAMPLE},
    {L"Session", L"Reuse the last answer", L"ans * 2",
     L"previous", EXAMPLE},
    {L"Algebra", L"Expand a polynomial", L":expand (x+1)^5",
     L"symbolic", EXAMPLE},
    {L"Algebra", L"Simplify an expression", L":simplify x*1 + 0",
     L"symbolic", EXAMPLE},
    {L"Calculus", L"Find a root", L"solve(x^2-2,x,0,2)",
     L"zero equation", EXAMPLE},
    {L"Calculus", L"Find the derivative at a point", L"deriv(sin(x),x,1)",
     L"slope", EXAMPLE},
    {L"Calculus", L"Compute a series sum", L"sigma(1/k^2,k,1,100)",
     L"summation", EXAMPLE},
    {L"Calculus", L"Find a gradient", L":grad x*y^2, x, y",
     L"symbolic partial derivative", EXAMPLE},
    {L"Calculus", L"Expand a Taylor series", L":taylor exp(x), x, 0, 5",
     L"symbolic expansion", EXAMPLE},
    {L"Matrices", L"Invert a matrix", L"inv([1,2;3,4])",
     L"linear algebra inverse", EXAMPLE},
    {L"Matrices", L"Find eigenvalues", L"eigvals([2,1;1,2])",
     L"matrix linear algebra", EXAMPLE},
    {L"Statistics", L"Fit a regression line", L"linfit([1,2,3],[2,5,7])",
     L"least squares", EXAMPLE},
    {L"Statistics", L"Normal cumulative probability", L"normcdf(1.96)",
     L"statistics distribution", EXAMPLE},
    {L"Plot", L"Explore a vertical asymptote", L"1/(x-2)",
     L"graph reciprocal", GRAPH_EXAMPLE},
    {L"Plot", L"Plot a parabola", L"x^2 - 4",
     L"graph polynomial", GRAPH_EXAMPLE},
    {L"Plot", L"Trace a semicircle", L"sqrt(16-x^2)",
     L"graph", GRAPH_EXAMPLE},
    {L"Text graph", L"Compare sine and cosine on the tape", L":plot sin(x),cos(x)",
     L"graph curves comparison", EXAMPLE},
    {L"Write file", L"Save a graph as an SVG", L":svg FILE.svg ; sin(x),cos(x)",
     L"vector graph curves comparison", FILE_EXAMPLE},
    {L"Write file", L"Render a complex function as a PNG",
     L":domain FILE.png ; (z^3-1)/(z^3+1)", L"domain coloring graph image", FILE_EXAMPLE},
    {L"Write file", L"Export a matrix to CSV", L":export FILE.csv ; [1,2;3,4]",
     L"table spreadsheet data", FILE_EXAMPLE},
    {L"Read file", L"Import a CSV table into D", L":import D ; FILE.csv",
     L"matrix spreadsheet data", FILE_EXAMPLE},
    {L"Write file", L"Save a workspace", L":save FILE", L"session variables", FILE_EXAMPLE},
    {L"Read file", L"Load a workspace", L":load FILE", L"session variables", FILE_EXAMPLE},
    {L"Units", L"Convert a temperature", L"32[degF] -> degC",
     L"temperature fahrenheit celsius", EXAMPLE},
    {L"Reference", L"Browse available units", L":units",
     L"conversion", EXAMPLE},
    {L"Reference", L"List named constants", L":constants",
     L"reference", EXAMPLE},
    {L"Reference", L"Open the engine guide", L":help",
     L"commands documentation", EXAMPLE},
    {L"Reference", L"More worked examples", L":examples", L"reference", EXAMPLE},
    {L"Session", L"Show your variables", L":vars", L"values memory", EXAMPLE},
    {L"Session", L"Show session history", L":history", L"commands", EXAMPLE},
    {L"Session", L"Undo a session change", L":undo", L"revert", EXAMPLE},
    {L"Session", L"Redo a session change", L":redo", L"restore", EXAMPLE}
};

/* Fold the static catalog once. Spaces between fields keep a search term
 * from matching the tail of one field plus the start of the next. */
static wchar_t *catalog_text(const CatalogEntry *entry)
{
    const wchar_t *fields[] = {entry->group, entry->title, entry->code, entry->description};
    size_t size = 0;
    for (size_t i = 0; i < COUNT(fields); ++i) size += wcslen(fields[i]) + 1;
    wchar_t *s = malloc(size * sizeof(*s));
    if (!s) return NULL;
    wchar_t *next = s;
    for (size_t i = 0; i < COUNT(fields); ++i) {
        for (const wchar_t *p = fields[i]; *p; ++p) *next++ = (wchar_t)towlower(*p);
        *next++ = L' ';
    }
    next[-1] = 0;
    return s;
}

static bool load_catalog(void)
{
    Catalog *catalog = &ui.catalog;
    size_t capacity = COUNT(examples) + 128;
    catalog->items = malloc(capacity * sizeof(*catalog->items));
    if (!catalog->items) return false;
    memcpy(catalog->items, examples, sizeof(examples));
    catalog->count = COUNT(examples);
    for (size_t i = 0; ; ++i) {
        const char *usage = NULL, *description = NULL, *group = NULL;
        const char *name = md_function(i, &usage, &description, &group);
        if (!name) break;
        if (catalog->count == capacity) {
            capacity *= 2;
            CatalogEntry *items = realloc(catalog->items, capacity * sizeof(*items));
            if (!items) return false;
            catalog->items = items;
        }
        CatalogEntry *entry = &catalog->items[catalog->count++];
        entry->group = wide_string(group);
        entry->title = wide_string(usage ? usage : name);
        entry->code = wide_string(name);
        entry->description = wide_string(description);
        entry->type = FUNCTION_NAME;
        if (!entry->group || !entry->title || !entry->code || !entry->description)
            return false;
    }
    catalog->matches = malloc(catalog->count * sizeof(*catalog->matches));
    catalog->search = calloc(catalog->count, sizeof(*catalog->search));
    if (!catalog->matches || !catalog->search) return false;
    for (size_t i = 0; i < catalog->count; ++i) {
        catalog->search[i] = catalog_text(&catalog->items[i]);
        if (!catalog->search[i]) return false;
    }
    return true;
}

static void unload_catalog(void)
{
    Catalog *catalog = &ui.catalog;
    if (catalog->items) {
        for (size_t i = COUNT(examples); i < catalog->count; ++i) {
            CatalogEntry *entry = &catalog->items[i];
            free((void *)entry->title);
            free((void *)entry->code);
            free((void *)entry->description);
            free((void *)entry->group);
        }
    }
    if (catalog->search) {
        for (size_t i = 0; i < catalog->count; ++i) free(catalog->search[i]);
        free(catalog->search);
    }
    free(catalog->items);
    free(catalog->matches);
}

static void filter_catalog(void)
{
    wchar_t query[SEARCH_CAP] = {0};
    const wchar_t *terms[SEARCH_CAP / 2 + 1];
    size_t count = 0;
    GetWindowTextW(ui.search, query, (int)COUNT(query));
    for (wchar_t *p = query; *p; ++p) {
        if (iswspace(*p)) {
            *p = 0;
        } else {
            if (p == query || !p[-1]) terms[count++] = p;
            *p = (wchar_t)towlower(*p);
        }
    }
    Catalog *catalog = &ui.catalog;
    bool had_results = catalog->shown > 0;
    catalog->shown = 0;
    for (size_t i = 0; i < catalog->count; ++i) {
        size_t term = 0;
        while (term < count && wcsstr(catalog->search[i], terms[term])) ++term;
        if (term == count) catalog->matches[catalog->shown++] = (int)i;
    }
    if (GetCapture() == ui.list) ReleaseCapture();
    ui.catalog_list = (ListState){.hover = -1};
    if (had_results != (catalog->shown > 0) && showing(ui.search)) layout();
    redraw(ui.list);
    redraw(ui.window);
}

static const CatalogEntry *current_entry(void)
{
    if (!ui.catalog.shown) return NULL;
    return &ui.catalog.items[ui.catalog.matches[ui.catalog_list.current]];
}

static void apply_catalog_entry(void)
{
    const CatalogEntry *entry = current_entry();
    if (!entry) return;
    if (entry->type == FUNCTION_NAME) {
        wchar_t code[256];
        const wchar_t *args = wcsstr(entry->title, L"()") ? L"()" : L"(|)";
        int n = swprintf(code, COUNT(code), L"%ls%ls", entry->code, args);
        if (n < 0 || (size_t)n >= COUNT(code)) {
            notice(L"The function name is too long to insert.", true);
            return;
        }
        show_panel(MAIN_PANEL);
        insert_code(code);
    } else if (entry->type == GRAPH_EXAMPLE) {
        if (change_view(PLOT) && load_line(entry->code)) draw_formula();
    } else {
        /* Commands only populate the editor. File templates also select the
         * placeholder so the next keystroke starts the user's own path. */
        if (!change_view(CALCULATOR) || !load_line(entry->code)) return;
        if (entry->type == FILE_EXAMPLE) {
            const wchar_t *file = wcsstr(entry->code, L"FILE");
            if (file) {
                DWORD begin = (DWORD)(file - entry->code);
                SendMessageW(ui.input, EM_SETSEL, begin, begin + 4);
                SendMessageW(ui.input, EM_SCROLLCARET, 0, 0);
            }
            notice(L"Replace FILE with your path. Press Enter to run the command.", false);
        } else {
            notice(L"Edit the example or press Enter to calculate.", false);
        }
    }
}

/* Drawing primitives -------------------------------------------------- */

static COLORREF blend(COLORREF a, COLORREF b, int fraction)
{
    int other = 100 - fraction;
    return RGB((GetRValue(a) * other + GetRValue(b) * fraction) / 100,
               (GetGValue(a) * other + GetGValue(b) * fraction) / 100,
               (GetBValue(a) * other + GetBValue(b) * fraction) / 100);
}

static void choose_colors(void)
{
    HIGHCONTRASTW hc = {0};
    hc.cbSize = sizeof(hc);
    ui.high_contrast = SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0) &&
                       (hc.dwFlags & HCF_HIGHCONTRASTON) != 0;
    ui.colors = ui.light ? daylight : night;
    if (ui.high_contrast) {
        Colors *c = &ui.colors;
        c->base = c->surface = c->inset = c->number = c->key = c->op =
            c->hover = c->selected = GetSysColor(COLOR_WINDOW);
        c->text = c->muted = c->faint = c->edge = c->axis = c->blue =
            c->bad = c->warn = c->accent = GetSysColor(COLOR_WINDOWTEXT);
        c->on_accent = c->base;
        c->grid = GetSysColor(COLOR_GRAYTEXT);
    }
    ui.graph.dirty = true;
}

static void delete_fonts(HFONT *fonts)
{
    HFONT fallback = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    for (int i = 0; i < FONT_COUNT; ++i)
        if (fonts[i] && fonts[i] != fallback) DeleteObject(fonts[i]);
}

static void create_fonts(void)
{
    static const struct {
        int pixels, weight;
        bool mono;
    } spec[FONT_COUNT] = {
        {15,400,false}, {13,400,false}, {12,600,false}, {15,600,false},
        {19,600,false}, {22,600,false}, {23,500,false}, {19,500,false},
        {25,400,true}, {30,600,false}, {21,600,false}, {15,400,true}, {18,400,true}
    };
    HFONT previous[FONT_COUNT];
    memcpy(previous, ui.fonts, sizeof(previous));
    HDC dc = GetDC(ui.window);
    for (int i = 0; i < FONT_COUNT; ++i) {
        ui.fonts[i] = CreateFontW(-dp(spec[i].pixels), 0, 0, 0, spec[i].weight,
            FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH, spec[i].mono ? L"Consolas" : L"Segoe UI");
        if (!ui.fonts[i]) {
            ui.fonts[i] = previous[i] ? previous[i] : (HFONT)GetStockObject(DEFAULT_GUI_FONT);
            previous[i] = NULL;
        }
        HGDIOBJ old = dc ? SelectObject(dc, ui.fonts[i]) : NULL;
        TEXTMETRICW tm;
        ui.line_height[i] = old && GetTextMetricsW(dc, &tm) ? tm.tmHeight : dp(spec[i].pixels + 5);
        if (old) SelectObject(dc, old);
    }
    if (dc) ReleaseDC(ui.window, dc);
    if (ui.input) {
        SendMessageW(ui.input, WM_SETFONT, (WPARAM)ui.fonts[EDIT_FONT], TRUE);
        SendMessageW(ui.search, WM_SETFONT, (WPARAM)ui.fonts[CODE], TRUE);
        SendMessageW(ui.output, WM_SETFONT, (WPARAM)ui.fonts[MONO], TRUE);
    }
    delete_fonts(previous);
    ui.graph.dirty = true;
}

static void fill(HDC dc, RECT r, COLORREF color)
{
    SetDCBrushColor(dc, color);
    FillRect(dc, &r, (HBRUSH)GetStockObject(DC_BRUSH));
}

static void rounded(HDC dc, RECT r, int radius, COLORREF color, COLORREF edge)
{
    HGDIOBJ old_brush = SelectObject(dc, GetStockObject(DC_BRUSH));
    HGDIOBJ old_pen = SelectObject(dc, GetStockObject(DC_PEN));
    SetDCBrushColor(dc, color);
    SetDCPenColor(dc, edge);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, radius * 2, radius * 2);
    SelectObject(dc, old_brush);
    SelectObject(dc, old_pen);
}

static void stroke(HDC dc, int x, int y, int x2, int y2, COLORREF color, int weight)
{
    HPEN pen = weight > 1 ? CreatePen(PS_SOLID, weight, color) : NULL;
    HGDIOBJ old = SelectObject(dc, pen ? (HGDIOBJ)pen : GetStockObject(DC_PEN));
    if (!pen) SetDCPenColor(dc, color);
    MoveToEx(dc, x, y, NULL);
    LineTo(dc, x2, y2);
    if (old) SelectObject(dc, old);
    if (pen) DeleteObject(pen);
}

static void circle(HDC dc, int x, int y, int radius, COLORREF color, COLORREF edge)
{
    HGDIOBJ old_brush = SelectObject(dc, GetStockObject(DC_BRUSH));
    HGDIOBJ old_pen = SelectObject(dc, GetStockObject(DC_PEN));
    SetDCBrushColor(dc, color);
    SetDCPenColor(dc, edge);
    Ellipse(dc, x - radius, y - radius, x + radius + 1, y + radius + 1);
    SelectObject(dc, old_pen);
    SelectObject(dc, old_brush);
}

static int text_width(HDC dc, const wchar_t *text, int n, enum Typeface font)
{
    SIZE size = {0};
    HGDIOBJ old = SelectObject(dc, ui.fonts[font]);
    GetTextExtentPoint32W(dc, text, n, &size);
    SelectObject(dc, old);
    return size.cx;
}

static void text_part(HDC dc, RECT r, const wchar_t *text, int n,
                      enum Typeface font, COLORREF color, UINT align)
{
    if (width(r) <= 0 || height(r) <= 0 || !text || !*text) return;
    HGDIOBJ old = SelectObject(dc, ui.fonts[font]);
    SetTextColor(dc, color);
    SetBkMode(dc, TRANSPARENT);
    DrawTextW(dc, text, n, &r, align | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX |
              DT_END_ELLIPSIS);
    SelectObject(dc, old);
}

static void label(HDC dc, RECT r, const wchar_t *text, enum Typeface font,
                  COLORREF color, UINT align)
{
    text_part(dc, r, text, -1, font, color, align);
}

static void draw_buffered(HWND window, void (*paint)(HDC, RECT))
{
    PAINTSTRUCT ps = {0};
    HDC target = BeginPaint(window, &ps);
    RECT clip = ps.rcPaint;
    if (target && !IsRectEmpty(&clip)) {
        /* Busy ticks invalidate only the footer. Keep drawing in client
         * coordinates but allocate and copy only the damaged rectangle. */
        RECT r = client(window);
        HDC buffer = CreateCompatibleDC(target);
        HBITMAP bitmap = buffer ? CreateCompatibleBitmap(target, width(clip), height(clip)) : NULL;
        HGDIOBJ old = bitmap ? SelectObject(buffer, bitmap) : NULL;
        BOOL copied = FALSE;
        if (old && SetViewportOrgEx(buffer, -clip.left, -clip.top, NULL)) {
            paint(buffer, r);
            copied = BitBlt(target, clip.left, clip.top, width(clip), height(clip),
                            buffer, clip.left, clip.top, SRCCOPY);
        }
        if (old) SelectObject(buffer, old);
        if (bitmap) DeleteObject(bitmap);
        if (buffer) DeleteDC(buffer);
        if (!copied) paint(target, r);
    }
    EndPaint(window, &ps);
}

static void track_leave(HWND window)
{
    TRACKMOUSEEVENT event = {sizeof(event), TME_LEAVE, window, 0};
    TrackMouseEvent(&event);
}

/* Plot coordinates and input ----------------------------------------- */

static double world_x(double x)
{
    const Plot *p = &ui.graph;
    return p->cx + (x / higher(1, p->w) - 0.5) * p->span_x;
}

static double world_y(double y)
{
    const Plot *p = &ui.graph;
    return p->cy + (0.5 - y / higher(1, p->h)) * plot_span_y();
}

static double screen_x(double x)
{
    const Plot *p = &ui.graph;
    return p->w * (0.5 + (x - p->cx) / p->span_x);
}

static double screen_y(double y)
{
    const Plot *p = &ui.graph;
    return p->h * (0.5 - (y - p->cy) / plot_span_y());
}

/* Keep adjacent coordinates representable in double precision. */
static void constrain_plot(void)
{
    Plot *p = &ui.graph;
    p->cx = clamp_real(p->cx, -1e12, 1e12);
    p->cy = clamp_real(p->cy, -1e12, 1e12);
    double min_x = fmax(1e-10, fabs(p->cx) * 1e-9);
    double min_y = fmax(1e-10, fabs(p->cy) * 1e-9);
    if (p->equal_units)
        min_x = fmax(min_x, min_y * higher(1,p->w) / higher(1,p->h));
    p->span_x = clamp_real(p->span_x, min_x, 1e12);
    p->span_y = clamp_real(p->span_y, min_y, 1e12);
}

static void reset_plot(void)
{
    Plot *p = &ui.graph;
    p->cx = p->cy = 0;
    p->span_x = p->span_y = 20;
    p->equal_units = true;
    request_plot(0);
}

static void move_plot(double dx, double dy)
{
    Plot *p = &ui.graph;
    p->cx += dx * p->span_x;
    p->cy += dy * plot_span_y();
    constrain_plot();
    request_plot(70);
}

static void zoom_plot(double factor, int x, int y)
{
    Plot *p = &ui.graph;
    double anchor_x = world_x(x), anchor_y = world_y(y);
    p->span_x *= factor;
    p->span_y *= factor;
    constrain_plot();
    p->cx += anchor_x - world_x(x);
    p->cy += anchor_y - world_y(y);
    constrain_plot();
    request_plot(75);
}

static void fit_y(void)
{
    Plot *p = &ui.graph;
    Work *curve = p->curve;
    double low = DBL_MAX, high = -DBL_MAX;
    if (!plot_current() && plotting()) {
        p->fit_pending = true;
        return;
    }
    if (plot_current()) {
        for (size_t i = 0; i < curve->count; ++i) {
            double x = curve->x[i], y = curve->y[i];
            if (!isfinite(y) || fabs(x - p->cx) > p->span_x * 0.5) continue;
            low = fmin(low, y);
            high = fmax(high, y);
        }
    }
    if (low > high) {
        notice(L"No finite samples in this interval.", true);
        return;
    }
    if (fabs(low) > 1e12 || fabs(high) > 1e12 || high - low > 1e12) {
        notice(L"Sample range is too large to fit. Zoom into a smaller interval.", true);
        return;
    }
    p->cy = 0.5 * (low + high);
    p->span_y = high == low ? fmax(2.0, fabs(high) * 0.1) : (high - low) * 1.18;
    p->equal_units = false;
    constrain_plot();
    request_plot(0);
}

static void draw_formula(void)
{
    Plot *p = &ui.graph;
    wchar_t formula[INPUT_CAP] = {0};
    char utf8[INPUT_CAP];
    GetWindowTextW(ui.input, formula, INPUT_CAP);
    if (!read_line(formula, utf8)) return;
    if (wcscmp(formula, p->formula) != 0) {
        free_work(p->curve);
        p->curve = NULL;
        wcscpy(p->formula, formula);
        strcpy(p->expression, utf8);
    }
    p->problem[0] = 0;
    ui.notice[0] = 0;
    request_plot(0);
    redraw(ui.window);
}

static void run_input(void)
{
    if (ui.view == PLOT) {
        draw_formula();
    } else {
        wchar_t line[INPUT_CAP];
        if (GetWindowTextW(ui.input, line, INPUT_CAP) > 0) submit(line, true);
    }
}

static bool probe(double *x, double *y)
{
    Plot *p = &ui.graph;
    Work *curve = p->curve;
    *x = world_x(p->mouse.x);
    if (!curve || !curve->count || *x < curve->x[0] || *x > curve->x[curve->count-1])
        return false;
    size_t lo = 0, hi = curve->count - 1;
    while (hi > lo + 1) {
        size_t mid = lo + (hi - lo) / 2;
        if (curve->x[mid] <= *x) lo = mid;
        else hi = mid;
    }
    size_t i = (*x - curve->x[lo] <= curve->x[hi] - *x) ? lo : hi;
    if (fabs(screen_x(curve->x[i]) - p->mouse.x) > dp(10)) return false;
    *x = curve->x[i];
    *y = curve->y[i];
    return isfinite(*y);
}

static void copy_probe(void)
{
    if (!plot_current() && plotting()) {
        notice(L"Wait for the current plot samples.", false);
        return;
    }
    double x, y;
    if (!plot_current() || !probe(&x, &y)) {
        notice(L"No finite value at this position.", true);
        return;
    }
    wchar_t pair[96];
    swprintf(pair, COUNT(pair), L"%.17g\t%.17g", x, y);
    copy_text(pair);
}

/* Plot rendering ------------------------------------------------------ */

static double tick_interval(double span, int pixels, int target)
{
    double desired = span * target / higher(1, pixels);
    double scale = pow(10.0, floor(log10(desired)));
    double fraction = desired / scale;
    return scale * (fraction <= 1 ? 1 : fraction <= 2 ? 2 : fraction <= 5 ? 5 : 10);
}

static void tick_label(wchar_t *text, size_t cap, double n, double step)
{
    if (fabs(n) < step * 1e-7) n = 0;
    int precision = clamp_int((int)log10(1.0 + fabs(n) / step) + 3, 5, 14);
    swprintf(text, cap, L"%.*g", precision, n);
}

static void draw_grid(HDC dc)
{
    Colors *c = &ui.colors;
    Plot *p = &ui.graph;
    int w = p->w, h = p->h;
    int x0 = (int)round(clamp_real(screen_x(0), -1, w));
    int y0 = (int)round(clamp_real(screen_y(0), -1, h));
    int label_h = ui.line_height[SMALL];
    int label_y = clamp_int(y0 + dp(4), dp(3), higher(0,h - label_h - dp(3)));
    double step_x = tick_interval(p->span_x, w, dp(88));
    double step_y = tick_interval(plot_span_y(), h, dp(48));
    double first_x = ceil(world_x(0) / step_x);
    double first_y = ceil(world_y(h) / step_y);
    int label_end = 0;
    for (int i = 0; i < w / dp(35) + 3; ++i) {
        double v = (first_x + i) * step_x;
        int x = (int)round(screen_x(v));
        if (x > w) break;
        if (x < 0) continue;
        fill(dc, box(x, 0, 1, h), x == x0 ? c->axis : c->grid);
        if (fabs(v) < 0.1 * step_x) continue;
        wchar_t text[40];
        tick_label(text, COUNT(text), v, step_x);
        int tw = text_width(dc, text, (int)wcslen(text), SMALL);
        if (x - tw/2 >= label_end && x + tw/2 < w) {
            label(dc, box(x - tw/2 - 1, label_y, tw + 3, label_h),
                  text, SMALL, c->faint, DT_CENTER);
            label_end = x + tw/2 + dp(10);
        }
    }
    for (int i = 0; i < h / dp(18) + 3; ++i) {
        double v = (first_y + i) * step_y;
        int y = (int)round(screen_y(v));
        if (y < 0) break;
        if (y > h) continue;
        fill(dc, box(0, y, w, 1), y == y0 ? c->axis : c->grid);
        if (fabs(v) < 0.1 * step_y || y < label_h / 2 || y >= h - label_h / 2 ||
            abs(y - label_y - label_h / 2) < label_h) continue;
        wchar_t text[40];
        tick_label(text, COUNT(text), v, step_y);
        int tw = text_width(dc, text, (int)wcslen(text), SMALL);
        int x = clamp_int(x0 - tw - dp(8), dp(5), higher(dp(5),w - tw - dp(6)));
        RECT location = box(x, y - label_h/2, tw + 2, label_h);
        fill(dc, location, c->inset);
        label(dc, location, text, SMALL, c->faint, DT_LEFT);
    }
    if (x0 >= 0 && x0 < w) fill(dc, box(x0,0,1,h), c->axis);
    if (y0 >= 0 && y0 < h) fill(dc, box(0,y0,w,1), c->axis);
}

static void blend_pixel(uint32_t *dest, COLORREF color, double coverage)
{
    if (coverage <= 0) return;
    uint32_t alpha = coverage >= 1 ? 256u : (uint32_t)(coverage * 256.0);
    uint32_t old = *dest, inverse = 256u - alpha;
    uint32_t r = (((old >> 16) & 255u) * inverse + GetRValue(color) * alpha) >> 8;
    uint32_t g = (((old >> 8) & 255u) * inverse + GetGValue(color) * alpha) >> 8;
    uint32_t b = ((old & 255u) * inverse + GetBValue(color) * alpha) >> 8;
    *dest = (r << 16) | (g << 8) | b;
}

/* The curve is drawn into a top-down 32-bit DIB. Scan along the longer
 * axis of each segment and antialias a band of constant normal width.
 * All floating coordinates are clipped before conversion to integers. */
static void curve_segment(double x1, double y1, double x2, double y2)
{
    Plot *p = &ui.graph;
    if (!isfinite(x1) || !isfinite(x2) || !isfinite(y1) || !isfinite(y2)) return;
    bool vertical = fabs(y2-y1) > fabs(x2-x1);
    int size = vertical ? p->h : p->w;
    int cross = vertical ? p->w : p->h;
    double a = vertical ? y1 : x1, b = vertical ? y2 : x2;
    double u = vertical ? x1 : y1, v = vertical ? x2 : y2;
    if (a > b) {
        double temp = a; a = b; b = temp;
        temp = u; u = v; v = temp;
    }
    double slope = a == b ? 0 : (v-u) / (b-a);
    double radius = 1.05 * ui.dpi / 96.0 * sqrt(1.0 + slope*slope);
    int start = (int)clamp_real(floor(a + 0.5), 0, size-1);
    int stop = (int)clamp_real(floor(b + 0.5), 0, size-1);
    for (int i = start; i <= stop; ++i) {
        double center = u + (clamp_real(i, a, b) - a) * slope;
        if (center < -radius - 1 || center > cross + radius) continue;
        int first = higher(0, (int)floor(center - radius));
        int last = lower(cross-1, (int)ceil(center + radius));
        for (int j = first; j <= last; ++j) {
            double coverage = radius + 0.5 - fabs(center - j);
            size_t pixel = vertical ? (size_t)i * p->w + j : (size_t)j * p->w + i;
            blend_pixel(&p->pixels[pixel], ui.colors.accent, coverage);
        }
    }
}

/* After refinement a large isolated jump is more likely to be a pole or
 * a step than a steep straight line. Nonfinite samples always form gaps. */
static bool jump(const Work *curve, size_t i, double threshold)
{
    const double *x = curve->x, *y = curve->y;
    double dy = y[i+1] - y[i];
    if (!isfinite(dy)) return true;
    if (fabs(dy) < threshold) return false;
    if (!i || i + 2 >= curve->count) return true;
    double dx = x[i+1] - x[i];
    double before = (y[i] - y[i-1]) * (dx / (x[i] - x[i-1]));
    double after = (y[i+2] - y[i+1]) * (dx / (x[i+2] - x[i+1]));
    return !isfinite(before) || !isfinite(after) ||
           (dy > 0 && (before < 0 || after < 0)) ||
           (dy < 0 && (before > 0 || after > 0)) ||
           fabs(dy) > 12 * fmax(fabs(before), fabs(after));
}

static void render_plot(HDC dc)
{
    Plot *p = &ui.graph;
    fill(dc, box(0, 0, p->w, p->h), ui.colors.inset);
    draw_grid(dc);
    Work *curve = p->curve;
    bool any = false, visible = false;
    if (curve) {
        double unit = plot_units_per_pixel(), threshold = dp(7) * unit;
        double bottom = world_y(p->h + dp(3)), top = world_y(-dp(3));
        double right = screen_x(curve->x[0]);
        GdiFlush();
        for (size_t i = 0; i + 1 < curve->count; ++i) {
            double left = right;
            if (left > p->w) break;
            right = screen_x(curve->x[i+1]);
            if (right < 0 || jump(curve, i, threshold)) continue;
            any = true;
            double y1 = curve->y[i], y2 = curve->y[i+1];
            if ((y1 < bottom && y2 < bottom) || (y1 > top && y2 > top)) continue;
            /* Clip in world space before scaling a very large finite y.
             * Clamping the projected endpoints independently moves the
             * crossing of a steep line. jump() ruled out a nonfinite dy. */
            double x1 = left, x2 = right, dy = y2 - y1;
            if (y1 < bottom || y1 > top) {
                double edge = y1 < bottom ? bottom : top;
                x1 += (right - left) * ((edge - y1) / dy);
                y1 = edge;
            }
            if (y2 < bottom || y2 > top) {
                double edge = y2 < bottom ? bottom : top;
                x2 += (right - left) * ((edge - y2) / dy);
                y2 = edge;
            }
            if (x2 < 0 || x1 > p->w) continue;
            visible = true;
            curve_segment(x1, 0.5 * p->h + (p->cy - y1) / unit,
                          x2, 0.5 * p->h + (p->cy - y2) / unit);
        }
    }
    const wchar_t *message = NULL;
    if (p->problem[0]) message = p->problem;
    else if (!p->formula[0]) message = L"Enter an expression in x to draw a curve.";
    else if (!visible && plot_current())
        message = any ? L"Curve outside the vertical range. Try Fit Y."
                      : L"No continuous real samples here. Try another interval.";
    if (message) {
        int h = lower(dp(84), p->h - dp(12));
        RECT note = box(dp(18), (p->h - h)/2, p->w - dp(36), h);
        rounded(dc, note, dp(9), ui.colors.surface, ui.colors.edge);
        InflateRect(&note, -dp(14), -dp(8));
        HGDIOBJ old = SelectObject(dc, ui.fonts[MEDIUM]);
        SetTextColor(dc, p->problem[0] ? ui.colors.bad : ui.colors.muted);
        SetBkMode(dc, TRANSPARENT);
        RECT measured = note;
        DrawTextW(dc, message, -1, &measured, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        note.top += higher(0, (height(note) - height(measured))/2);
        DrawTextW(dc, message, -1, &note,
                  DT_CENTER | DT_WORDBREAK | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, old);
    }
    p->dirty = false;
}

static int probe_digits(double value, double unit)
{
    if (!value) return 10;
    return clamp_int((int)ceil(log10(fabs(value)) - log10(unit)) + 2, 10, 17);
}

static void draw_probe(HDC dc)
{
    Plot *p = &ui.graph;
    if ((!p->inside && !p->tracing) || p->dragging || !plot_current()) return;
    double x, y;
    bool has_point = probe(&x, &y);
    int px = (int)round(clamp_real(screen_x(x), 0, p->w - 1));
    for (int i = 0; i < p->h; i += dp(8))
        fill(dc, box(px, i, 1, dp(4)), ui.colors.muted);
    wchar_t value[120];
    int dx = probe_digits(x, p->span_x / p->w);
    if (has_point) {
        int dy = probe_digits(y, plot_units_per_pixel());
        swprintf(value, COUNT(value), L"x %.*g     y %.*g", dx, x, dy, y);
        double py = screen_y(y);
        if (py >= 0 && py < p->h)
            circle(dc, px, (int)round(py), dp(5), ui.colors.accent, ui.colors.on_accent);
    } else {
        swprintf(value, COUNT(value), L"x %.*g     undefined", dx, x);
    }
    int w = lower(p->w - dp(16), text_width(dc, value, (int)wcslen(value), MONO) + dp(24));
    int left = px < p->w/2 ? p->w - dp(8) - w : dp(8);
    RECT area = box(left, dp(8), w, dp(34));
    rounded(dc, area, dp(7), ui.colors.surface, ui.colors.edge);
    label(dc, area, value, MONO, ui.colors.text, DT_CENTER);
}

static void forget_plot_image(void)
{
    if (ui.graph.image) DeleteObject(ui.graph.image);
    ui.graph.image = NULL;
    ui.graph.pixels = NULL;
    ui.graph.dirty = true;
}

/* The cursor can snap up to 10 dp to a sample. Only its two strips
 * and the readout along the top change between mouse positions. */
static void move_probe(int x, int y, bool tracing)
{
    Plot *p = &ui.graph;
    int old = p->mouse.x;
    bool changed = old != x || p->tracing != tracing || !p->inside;
    p->mouse = (POINT){x, y};
    p->tracing = tracing;
    if (!changed || !plot_current()) return;
    int pad = dp(17) + 1;
    RECT previous = box(old - pad, 0, 2 * pad + 1, p->h);
    RECT next = box(x - pad, 0, 2 * pad + 1, p->h);
    RECT top = box(0, 0, p->w, dp(44));
    InvalidateRect(ui.canvas, &previous, FALSE);
    InvalidateRect(ui.canvas, &next, FALSE);
    InvalidateRect(ui.canvas, &top, FALSE);
}

static void paint_plot(HWND window)
{
    PAINTSTRUCT paint = {0};
    HDC dc = BeginPaint(window, &paint);
    if (!dc || IsRectEmpty(&paint.rcPaint)) {
        EndPaint(window, &paint);
        return;
    }
    Plot *p = &ui.graph;
    HDC cache = CreateCompatibleDC(dc);
    if (!p->image && p->w > 0 && p->h > 0 &&
        (size_t)p->w <= UINT32_MAX / sizeof(uint32_t) / (size_t)p->h) {
        BITMAPINFO image = {0};
        image.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        image.bmiHeader.biWidth = p->w;
        image.bmiHeader.biHeight = -p->h;
        image.bmiHeader.biPlanes = 1;
        image.bmiHeader.biBitCount = 32;
        image.bmiHeader.biCompression = BI_RGB;
        void *pixels = NULL;
        p->image = CreateDIBSection(dc, &image, DIB_RGB_COLORS, &pixels, NULL, 0);
        p->pixels = pixels;
    }
    BOOL copied = FALSE;
    if (p->image && p->pixels && cache) {
        HGDIOBJ old = SelectObject(cache, p->image);
        if (old) {
            RECT clip = paint.rcPaint;
            if (p->dirty) render_plot(cache);
            copied = BitBlt(dc, clip.left, clip.top, width(clip), height(clip),
                            cache, clip.left, clip.top, SRCCOPY);
            SelectObject(cache, old);
        }
    }
    if (copied) {
        draw_probe(dc);
    } else {
        RECT area = client(window);
        fill(dc, area, ui.colors.inset);
        label(dc, area, L"Insufficient memory for this plot size.", UI, ui.colors.bad, DT_CENTER);
    }
    if (cache) DeleteDC(cache);
    EndPaint(window, &paint);
}

static void context_origin(HWND window, POINT *point)
{
    if (point->x != -1 || point->y != -1) return;
    RECT r = client(window);
    point->x = width(r)/2;
    point->y = height(r)/2;
    ClientToScreen(window, point);
}

static LRESULT CALLBACK plot_proc(HWND window, UINT message, WPARAM key, LPARAM data)
{
    Plot *p = &ui.graph;
    int x = GET_X_LPARAM(data), y = GET_Y_LPARAM(data);
    switch (message) {
    case WM_PAINT:
        paint_plot(window);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        if (p->w == LOWORD(data) && p->h == HIWORD(data)) return 0;
        p->w = LOWORD(data);
        p->h = HIWORD(data);
        forget_plot_image();
        if (p->w && p->h) {
            p->mouse.x = p->w / 2;
            p->mouse.y = p->h / 2;
            constrain_plot();
            request_plot(80);
        }
        return 0;
    case WM_SETCURSOR:
        SetCursor(LoadCursorW(NULL, p->dragging ? IDC_SIZEALL : IDC_CROSS));
        return TRUE;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        if (message == WM_KILLFOCUS) p->tracing = false;
        redraw(ui.window);
        redraw(window);
        return 0;
    case WM_LBUTTONDOWN:
        SetFocus(window);
        SetCapture(window);
        p->dragging = GetCapture() == window;
        p->mouse = (POINT){x,y};
        p->tracing = false;
        p->origin = (POINT){x,y};
        p->drag_cx = p->cx;
        p->drag_cy = p->cy;
        SetCursor(LoadCursorW(NULL, IDC_SIZEALL));
        redraw(window);
        return 0;
    case WM_LBUTTONDBLCLK:
        zoom_plot(0.5, x, y);
        return 0;
    case WM_LBUTTONUP:
        if (GetCapture() == window) ReleaseCapture();
        SetCursor(LoadCursorW(NULL, IDC_CROSS));
        return 0;
    case WM_CAPTURECHANGED:
        p->dragging = false;
        redraw(window);
        return 0;
    case WM_MOUSEMOVE:
        if (!p->inside && x >= 0 && x < p->w && y >= 0 && y < p->h)
            track_leave(window);
        if (p->dragging) {
            p->mouse = (POINT){x, y};
            p->cx = p->drag_cx - (x - p->origin.x) * p->span_x / higher(1,p->w);
            p->cy = p->drag_cy + (y - p->origin.y) * plot_span_y() / higher(1,p->h);
            constrain_plot();
            request_plot(90);
        } else {
            move_probe(x, y, false);
        }
        p->inside = x >= 0 && x < p->w && y >= 0 && y < p->h;
        return 0;
    case WM_MOUSELEAVE:
        p->inside = false;
        redraw(window);
        return 0;
    case WM_MOUSEWHEEL: {
        if (p->w <= 1 || p->h <= 1 || !GET_WHEEL_DELTA_WPARAM(key)) return 0;
        POINT pt = {x,y};
        ScreenToClient(window, &pt);
        pt.x = clamp_int(pt.x,0,p->w-1);
        pt.y = clamp_int(pt.y,0,p->h-1);
        p->mouse = pt;
        zoom_plot(pow(1.22, -(double)GET_WHEEL_DELTA_WPARAM(key)/WHEEL_DELTA), pt.x, pt.y);
        return 0;
    }
    case WM_CONTEXTMENU: {
        POINT at = {x,y};
        if (x != -1 || y != -1) {
            POINT cursor = at;
            ScreenToClient(window, &cursor);
            move_probe(clamp_int(cursor.x, 0, p->w - 1), cursor.y, false);
        }
        context_origin(window, &at);
        plot_menu(at);
        return 0;
    }
    case WM_KEYDOWN:
        if (GetKeyState(VK_CONTROL) < 0 && key == 'C') {
            copy_probe();
            return 0;
        }
        if (GetKeyState(VK_SHIFT) < 0 && (key == VK_LEFT || key == VK_RIGHT)) {
            int next = clamp_int(p->mouse.x + (key == VK_LEFT ? -dp(3) : dp(3)),
                                 0, p->w - 1);
            move_probe(next, p->mouse.y, true);
            return 0;
        }
        switch (key) {
        case VK_LEFT:  move_plot(-0.1,0); return 0;
        case VK_RIGHT: move_plot(0.1,0); return 0;
        case VK_UP:    move_plot(0,0.1); return 0;
        case VK_DOWN:  move_plot(0,-0.1); return 0;
        case VK_ADD: case VK_OEM_PLUS: zoom_plot(0.8,p->w/2,p->h/2); return 0;
        case VK_SUBTRACT: case VK_OEM_MINUS: zoom_plot(1.25,p->w/2,p->h/2); return 0;
        case VK_HOME: reset_plot(); return 0;
        case 'F': fit_y(); return 0;
        case VK_RETURN: SetFocus(ui.input); return 0;
        }
        break;
    case WM_CHAR:
        return 0;
    }
    return DefWindowProcW(window, message, key, data);
}

/* Tape and library lists --------------------------------------------- */

static ListState *active_list(void)
{
    return ui.panel_type == LIBRARY ? &ui.catalog_list : &ui.tape_list;
}

static int list_count(void)
{
    return ui.panel_type == LIBRARY ? ui.catalog.shown : ui.record_count;
}

static int row_top(int index)
{
    return ui.panel_type == LIBRARY ?
           index * dp(ui.short_window ? 56 : 65) : ui.rows[index];
}

static void measure_tape(void)
{
    ui.rows[0] = 0;
    for (int i = 0; i < ui.record_count; ++i)
        ui.rows[i+1] = ui.rows[i] + record_height(&ui.records[i]);
}

static int scroll_max(void)
{
    return higher(0, row_top(list_count()) - height(client(ui.list)));
}

static void scroll_to(int offset)
{
    ListState *list = active_list();
    list->scroll = clamp_int(offset, 0, scroll_max());
    list->hover = -1;
    redraw(ui.list);
}

static void reveal_row(void)
{
    ListState *list = active_list();
    if (!list_count()) return;
    int top = row_top(list->current), end = row_top(list->current+1);
    int h = height(client(ui.list));
    if (top < list->scroll || end - top >= h) scroll_to(top);
    else if (end > list->scroll + h) scroll_to(end - h);
}

static int hit_row(int y)
{
    int n = list_count(), v = y + active_list()->scroll;
    if (!n || v < 0 || v >= row_top(n)) return -1;
    int lo = 0, hi = n;
    while (hi - lo > 1) {
        int mid = (lo + hi)/2;
        if (row_top(mid) <= v) lo = mid;
        else hi = mid;
    }
    return lo;
}

static int pointer_row(int x, int y)
{
    RECT r = client(ui.list);
    if (x < 0 || y < 0 || y >= r.bottom || x >= r.right - dp(11)) return -1;
    int index = hit_row(y);
    if (index >= 0 && y + active_list()->scroll < row_top(index + 1) - dp(4))
        return index;
    return -1;
}

static void redraw_row(int index)
{
    if (index < 0 || index >= list_count()) return;
    RECT row = client(ui.list);
    int scroll = active_list()->scroll;
    row.top = higher(0, row_top(index) - scroll);
    row.bottom = lower(row.bottom, row_top(index + 1) - scroll);
    if (row.top < row.bottom) InvalidateRect(ui.list, &row, FALSE);
}

static void move_selection(int index)
{
    if (!list_count()) return;
    ListState *list = active_list();
    int previous = list->current;
    list->current = clamp_int(index, 0, list_count() - 1);
    reveal_row();
    if (list->current != previous) {
        redraw_row(previous);
        redraw_row(list->current);
    }
}

static RECT scrollbar(void)
{
    RECT r = client(ui.list);
    int h = height(r);
    int total = row_top(list_count());
    int bar = total > h ? lower(h,higher(dp(30), MulDiv(h,h,total))) : h;
    int y = total > h ? MulDiv(active_list()->scroll,h - bar,total - h) : 0;
    return box(r.right - dp(7), y, dp(5), bar);
}

static void draw_tape_row(HDC dc, RECT area, Record *record)
{
    Colors *c = &ui.colors;
    int start = area.left + dp(13);
    int available = width(area) - dp(26);
    int top = area.top + dp(7);
    const wchar_t *tag = NULL;
    COLORREF color = c->text;
    if (record->kind == MD_ERROR) {
        tag = L"ERROR";
        color = c->bad;
    } else if (record->kind == MD_INFO) {
        tag = L"INFO";
        color = c->blue;
    } else if (record->clipped) {
        tag = L"MORE";
        color = c->accent;
    }
    if (tag)
        label(dc, box(start,top,available,dp(20)), tag, LABEL, color, DT_RIGHT);
    label(dc, box(start, top, available - (tag ? dp(56) : 0), dp(20)),
          record->input, MONO, c->muted, DT_LEFT);
    top += dp(23);
    int lines = record->preview_lines;
    for (int j = 0; j < lines; ++j) {
        int h = lines == 1 ? dp(28) : ui.line_height[MONO];
        enum Typeface font = lines > 1 ? MONO : record->kind == MD_RESULT ? TITLE : UI;
        text_part(dc, box(start,top,available,h), record->text + record->preview_offset[j],
                  record->preview_length[j], font, color, DT_LEFT);
        top += h;
    }
}

static void draw_catalog_row(HDC dc, RECT r, const CatalogEntry *entry)
{
    Colors *c = &ui.colors;
    int start = r.left + dp(14), available = width(r) - dp(28);
    int top = r.top + (height(r) - dp(43))/2;
    int category = lower(available/3, dp(142));
    label(dc, box(start,top,available-category-dp(10),dp(21)),
          entry->title, MEDIUM, c->text, DT_LEFT);
    label(dc, box(start+available-category, top, category, dp(21)), entry->group,
          SMALL, entry->type == GRAPH_EXAMPLE ? c->accent : c->blue, DT_RIGHT);
    bool function = entry->type == FUNCTION_NAME;
    label(dc, box(start,top+dp(22),available,dp(21)),
          function ? entry->description : entry->code, function ? UI : MONO,
          c->muted, DT_LEFT);
}

static void draw_empty_list(HDC dc, RECT r)
{
    bool library = ui.panel_type == LIBRARY;
    int x = width(r)/2, y = height(r)/2;
    if (height(r) > dp(135)) {
        circle(dc, x, y - dp(36), dp(22), ui.colors.selected, ui.colors.selected);
        for (int i = -1; i <= 1; ++i) {
            fill(dc, box(x-dp(10), y-dp(37)+i*dp(6), dp(i==1 ? 13 : 20), dp(2)),
                 ui.colors.accent);
        }
    }
    label(dc, box(dp(5), y, width(r)-dp(10), dp(24)),
          library ? L"No library matches" : L"Tape is empty", MEDIUM, ui.colors.text, DT_CENTER);
    label(dc, box(dp(5), y+dp(25), width(r)-dp(10), dp(21)),
          library ? L"Try a shorter name or a topic." : L"Press Enter to record a calculation.",
          SMALL, ui.colors.faint, DT_CENTER);
}

static void draw_list(HDC dc, RECT r)
{
    ListState *list = active_list();
    Colors *c = &ui.colors;
    bool library = ui.panel_type == LIBRARY;
    int count = list_count();
    fill(dc, r, c->surface);
    if (!count) {
        draw_empty_list(dc, r);
        return;
    }
    RECT clip = r;
    if (GetClipBox(dc, &clip) == ERROR) clip = r;
    int first = higher(hit_row(clip.top), 0);
    for (int i = first; i < count; ++i) {
        int top = row_top(i) - list->scroll;
        if (top >= clip.bottom) break;
        RECT area = box(0, top, width(r)-dp(11), row_top(i+1)-row_top(i)-dp(4));
        bool selected = list->current == i;
        COLORREF bg = selected ? c->selected : list->hover == i ? c->hover : c->inset;
        COLORREF edge = selected && (GetFocus() == ui.list || ui.high_contrast) ?
                        c->accent : bg;
        rounded(dc, area, dp(8), bg, edge);
        if (selected)
            rounded(dc, box(dp(4), area.top+dp(12), dp(3), height(area)-dp(24)),
                    dp(1), c->accent, c->accent);
        if (library)
            draw_catalog_row(dc, area, &ui.catalog.items[ui.catalog.matches[i]]);
        else
            draw_tape_row(dc, area, &ui.records[i]);
    }
    if (scroll_max()) {
        RECT bar = scrollbar();
        rounded(dc, bar, dp(2), list->dragging ? c->accent : c->axis, c->axis);
    }
}

static void open_row(void)
{
    if (ui.panel_type == LIBRARY) apply_catalog_entry();
    else if (ui.record_count) show_panel(DETAILS);
    else SetFocus(ui.input);
}

static void list_navigation(WPARAM key)
{
    if (!list_count()) return;
    ListState *list = active_list();
    int offset = 0;
    switch (key) {
    case VK_UP: move_selection(list->current - 1); return;
    case VK_DOWN: move_selection(list->current + 1); return;
    case VK_HOME: move_selection(0); return;
    case VK_END: move_selection(list_count() - 1); return;
    case VK_PRIOR: offset = -height(client(ui.list)); break;
    case VK_NEXT: offset = height(client(ui.list)); break;
    default: return;
    }
    int y = row_top(list->current) - list->scroll + offset;
    int index = hit_row(y);
    if (index == list->current) index += offset < 0 ? -1 : 1;
    move_selection(index < 0 ? (offset < 0 ? 0 : list_count()-1) : index);
}

static void delete_selected(void)
{
    remove_record(ui.tape_list.current);
    layout();
    if (ui.record_count) reveal_row();
    else SetFocus(ui.input);
}

static LRESULT CALLBACK list_proc(HWND window, UINT message, WPARAM key, LPARAM data)
{
    ListState *list = active_list();
    bool library = ui.panel_type == LIBRARY;
    int x = GET_X_LPARAM(data), y = GET_Y_LPARAM(data);
    switch (message) {
    case WM_PAINT:
        draw_buffered(window, draw_list);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        redraw(window);
        redraw(ui.window);
        return 0;
    case WM_MOUSEWHEEL:
        scroll_to(list->scroll - MulDiv(GET_WHEEL_DELTA_WPARAM(key), dp(100), WHEEL_DELTA));
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        SetFocus(window);
        RECT bar = scrollbar();
        if (x >= bar.left - dp(3) && scroll_max()) {
            if (y >= bar.top && y < bar.bottom) {
                list->drag_y = y;
                list->drag_scroll = list->scroll;
                SetCapture(window);
                list->dragging = GetCapture() == window;
                redraw(window);
            } else {
                scroll_to(list->scroll + (y < bar.top ? -1 : 1) * height(client(window)));
            }
        } else {
            int index = pointer_row(x, y);
            if (index >= 0) {
                move_selection(index);
                if (message == WM_LBUTTONDBLCLK) open_row();
            }
        }
        return 0;
    }
    case WM_MOUSEMOVE:
        if (list->dragging) {
            int range = height(client(window)) - height(scrollbar());
            if (range > 0) {
                int delta = clamp_int(y - list->drag_y, -range, range);
                scroll_to(list->drag_scroll + MulDiv(delta, scroll_max(), range));
            }
        } else {
            int i = pointer_row(x, y);
            if (list->hover == -1) track_leave(window);
            if (list->hover != i) {
                redraw_row(list->hover);
                list->hover = i;
                redraw_row(i);
            }
        }
        return 0;
    case WM_MOUSELEAVE:
        redraw_row(list->hover);
        list->hover = -1;
        return 0;
    case WM_LBUTTONUP:
        if (GetCapture() == window) ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED:
        list->dragging = false;
        redraw(window);
        return 0;
    case WM_CONTEXTMENU:
        if (!library && ui.record_count) {
            POINT at = {x,y};
            if (x == -1 && y == -1) {
                reveal_row();
                RECT r = client(window);
                int middle = (row_top(list->current) + row_top(list->current + 1)) / 2;
                at.x = width(r) / 2;
                at.y = clamp_int(middle - list->scroll, 0, height(r) - 1);
                ClientToScreen(window, &at);
            } else {
                POINT cursor = at;
                ScreenToClient(window, &cursor);
                int row = pointer_row(cursor.x, cursor.y);
                if (row < 0) return 0;
                SetFocus(window);
                move_selection(row);
            }
            tape_menu(at);
        }
        return 0;
    case WM_KEYDOWN:
        if (key == VK_RETURN) {
            if (!library && GetKeyState(VK_CONTROL) < 0) use_record();
            else open_row();
        } else if (!library && key == 'C' && GetKeyState(VK_CONTROL) < 0) {
            copy_record();
        } else if (!library && key == VK_DELETE) {
            delete_selected();
        } else {
            list_navigation(key);
        }
        return 0;
    case WM_CHAR:
        if (library && key >= 32 && GetKeyState(VK_CONTROL) >= 0) {
            SetFocus(ui.search);
            SendMessageW(ui.search, WM_CHAR, key, data);
        }
        return 0;
    }
    return DefWindowProcW(window, message, key, data);
}

/* Responsive layout --------------------------------------------------- */

static void position_control(HWND window, RECT bounds)
{
    SetWindowPos(window, NULL, bounds.left, bounds.top, higher(1, width(bounds)),
                 higher(1,height(bounds)), SWP_NOACTIVATE | SWP_NOZORDER | SWP_SHOWWINDOW);
}

static void hide_control(HWND window)
{
    if (showing(window)) ShowWindow(window, SW_HIDE);
}

static void tab_stop(HWND window)
{
    if (IsWindowEnabled(window) && ui.tab_count < (int)COUNT(ui.tab_order))
        ui.tab_order[ui.tab_count++] = window;
}

static const wchar_t *accessible_label(int id, const wchar_t *caption)
{
    switch (id) {
    case BTN_CALC: return L"Calculator, F2";
    case BTN_PLOT: return L"Plot, F3";
    case BTN_TAPE: return L"Tape, F4";
    case BTN_SETTINGS: return L"Precision, format and appearance, Control comma";
    case BTN_LIBRARY: return L"Library, F1";
    case BTN_CLEAR: return L"Clear input, Escape";
    case BTN_COPY_LAST: return L"Copy latest result";
    case BTN_MORE: return L"Tape menu";
    case BTN_ZOOM_OUT: return L"Zoom out";
    case BTN_ZOOM_IN: return L"Zoom in";
    case BTN_FIRST_KEY + 5:
        return ui.second ? L"Ten to the power" : L"Common logarithm, base ten";
    case BTN_FIRST_KEY + KEY_COLS - 1: return L"Backspace";
    case BTN_FIRST_KEY + 37: return L"Insert assignment operator";
    case BTN_FIRST_KEY + 40: return L"Insert exponent marker";
    case BTN_COUNT - 1: return L"Calculate, Enter";
    default: return caption;
    }
}

static void button(int id, RECT bounds, enum ButtonStyle style, const wchar_t *caption)
{
    Button *b = &ui.buttons[id];
    bool moved = !showing(b->window) || !EqualRect(&b->bounds, &bounds);
    bool renamed = b->caption != caption || id == BTN_ANGLE;
    b->bounds = bounds;
    b->style = style;
    b->caption = caption;
    b->shown = true;
    bool enabled = true;
    if (id == BTN_COPY_LAST || id == BTN_DETAILS || id == BTN_REUSE ||
        id == BTN_COPY || id == BTN_MORE) enabled = ui.record_count != 0;
    if (id == BTN_NEWER) enabled = ui.tape_list.current > 0;
    if (id == BTN_OLDER) enabled = ui.tape_list.current + 1 < ui.record_count;
    if (id == BTN_INSERT) enabled = ui.catalog.shown > 0;
    if (!!IsWindowEnabled(b->window) != enabled) EnableWindow(b->window, enabled);
    if (renamed) {
        const wchar_t *name = accessible_label(id, caption);
        wchar_t previous[100] = {0};
        GetWindowTextW(b->window, previous, (int)COUNT(previous));
        if (wcscmp(previous, name) != 0) SetWindowTextW(b->window, name);
    }
    if (moved) position_control(b->window, bounds);
    if (id < BTN_FIRST_KEY || id == BTN_FIRST_KEY + ui.key_focus) tab_stop(b->window);
    redraw(b->window);
}

static void layout_header(void)
{
    bool narrow = ui.w < dp(780);
    int h = dp(ui.short_window ? 34 : 38);
    int y = (ui.header - h)/2;
    int x = ui.margin + dp(ui.w < dp(640) ? 44 : narrow ? 140 : 166);
    int w = dp(narrow ? 64 : 106);
    button(BTN_CALC, box(x,y,w,h), TAB, narrow ? L"Calc" : L"Calculator");
    x += w + dp(3);
    w = dp(narrow ? 57 : 73);
    button(BTN_PLOT, box(x,y,w,h), TAB, L"Plot");
    button(BTN_TAPE, box(x+w+dp(3),y,w,h), TAB, L"Tape");
    w = dp(narrow ? 77 : 103);
    x = ui.w - ui.margin - w;
    button(BTN_LIBRARY, box(x,y,w,h), TOOL, narrow ? L"Library" : L"Library   F1");
    w = dp(narrow ? 40 : 98);
    x -= w + dp(8);
    button(BTN_SETTINGS, box(x,y,w,h), TOOL, narrow ? L"\u22ef" : ui.digits);
    w = dp(narrow ? 68 : 80);
    x -= w + dp(8);
    button(BTN_ANGLE, box(x,y,w,h), TOOL, ui.angle);
}

static void layout_editor(void)
{
    RECT area = ui.display;
    int pad = dp(ui.short_window ? 10 : 15);
    int h = dp(ui.short_window ? 32 : 38);
    ui.answer_divider = ui.view == CALCULATOR ?
                        area.top + height(area) * 54/100 : area.bottom;
    int row_top_y = area.top + dp(ui.low_height ? 4 : ui.short_window ? 20 : 25);
    int y = (row_top_y + ui.answer_divider - dp(4))/2;
    int end = area.right - pad;
    if (ui.view != CALCULATOR) {
        int w = dp(90);
        end -= w;
        button(BTN_RUN, box(end, y - h/2, w, h), PRIMARY,
               ui.view == PLOT ? L"Draw" : L"Calculate");
        end -= dp(8);
    }
    button(BTN_CLEAR, box(end - h, y - h/2, h, h), GHOST, L"\u00d7");
    int x = area.left + pad + dp(ui.view == PLOT ? 45 : 28);
    int line = ui.line_height[EDIT_FONT] + dp(2);
    ui.input_frame = box(x, y - line/2, end - h - dp(8) - x, line);
    position_control(ui.input, ui.input_frame);
    tab_stop(ui.input);
    if (ui.view == CALCULATOR) {
        int cy = (area.bottom + ui.answer_divider)/2;
        button(BTN_COPY_LAST, box(end-h,cy-h/2,h,h), GHOST, L"Copy");
    }
}

static void layout_keypad(RECT area)
{
    int gap = dp(ui.low_height ? 3 : ui.short_window ? 5 : 8);
    for (int i = 0; i < KEY_COUNT; ++i) {
        int row = i / KEY_COLS, column = i % KEY_COLS;
        int x0 = area.left + (width(area) + gap) * column / KEY_COLS;
        int x1 = area.left + (width(area) + gap) * (column + 1) / KEY_COLS - gap;
        int y0 = area.top + (height(area) + gap) * row / KEY_ROWS;
        int y1 = area.top + (height(area) + gap) * (row + 1) / KEY_ROWS - gap;
        const Key *k = key_at(i);
        button(BTN_FIRST_KEY + i, box(x0, y0, x1-x0, y1-y0), k->style, k->caption);
    }
}

static void layout_tape(void)
{
    RECT r = ui.history;
    int pad = dp(12), top = r.top + dp(ui.short_window ? 41 : 51);
    int end = r.bottom - pad;
    int h = dp(ui.short_window ? 32 : 37);
    int gap = dp(7);
    int w = (width(r) - 2*pad - 2*gap)/3;
    int x = r.left + pad;
    position_control(ui.list, box(x, top, width(r)-2*pad, end-h-gap-top));
    if (!ui.record_count) {
        button(BTN_EXAMPLES, box(x, end-h, width(r)-2*pad, h), TOOL, L"Browse examples    F1");
        return;
    }
    tab_stop(ui.list);
    button(BTN_MORE, box(r.right-pad-dp(38), r.top+dp(5), dp(38), top-r.top-dp(10)),
           GHOST, L"\u22ef");
    button(BTN_REUSE, box(x, end-h, w, h), TOOL, L"Use input");
    button(BTN_DETAILS, box(x+w+gap, end-h, w, h), TOOL, L"Open");
    button(BTN_COPY, box(x+2*w+2*gap, end-h, w, h), TOOL, L"Copy");
}

static void layout_plot(void)
{
    RECT r = ui.chart;
    int pad = dp(12);
    int h = dp(ui.short_window ? 31 : 35);
    int y = r.top + dp(8), x = r.right - pad - h;
    button(BTN_ZOOM_IN, box(x,y,h,h), TOOL, L"+");
    x -= h + dp(5);
    button(BTN_ZOOM_OUT, box(x,y,h,h), TOOL, L"\u2212");
    x -= dp(69);
    button(BTN_FIT, box(x,y,dp(64),h), TOOL, L"Fit Y");
    x -= dp(76);
    button(BTN_HOME, box(x,y,dp(71),h), TOOL, L"Reset");
    int top = y + h + dp(8);
    position_control(ui.canvas, box(r.left+pad,top,width(r)-2*pad,r.bottom-pad-top));
    tab_stop(ui.canvas);
}

static void layout_panel(void)
{
    RECT r = ui.panel;
    int pad = dp(ui.short_window ? 12 : 17);
    int h = dp(ui.short_window ? 33 : 38);
    int x = r.left + pad, end = r.right - pad;
    int top = r.top + pad;
    button(BTN_BACK, box(end - dp(104), top, dp(104), h), TOOL, L"Back   Esc");
    top += h + dp(11);
    if (ui.panel_type == LIBRARY) {
        ui.input_frame = box(x, top, end - x - dp(109), h + dp(5));
        int line = ui.line_height[CODE] + dp(2);
        position_control(ui.search, box(x+dp(42), top+(height(ui.input_frame)-line)/2,
                                       width(ui.input_frame)-dp(54),line));
        tab_stop(ui.search);
        button(BTN_INSERT, box(end - dp(100), top, dp(100), h+dp(5)), PRIMARY, L"Insert");
        top += height(ui.input_frame) + dp(12);
        position_control(ui.list, box(x,top,end-x,r.bottom-top-pad));
        tab_stop(ui.list);
    } else {
        top += dp(33);
        int bottom = r.bottom - pad - h;
        ui.output_frame = box(x, top, end-x, bottom-top-dp(12));
        RECT output = ui.output_frame;
        InflateRect(&output, -dp(10), -dp(10));
        position_control(ui.output, output);
        tab_stop(ui.output);
        button(BTN_NEWER, box(x,bottom,dp(76),h), TOOL, L"Newer");
        button(BTN_OLDER, box(x+dp(82),bottom,dp(76),h), TOOL, L"Older");
        button(BTN_REUSE, box(end-dp(222),bottom,dp(97),h), TOOL, L"Use input");
        button(BTN_COPY, box(end-dp(117),bottom,dp(117),h), PRIMARY, L"Copy result");
    }
}

static void layout(void)
{
    if (!ui.input || !ui.list || !ui.canvas || !ui.buttons[BTN_COUNT-1].window) return;
    RECT window = client(ui.window);
    if (IsRectEmpty(&window)) return;
    ui.w = width(window);
    ui.h = height(window);
    /* A high-DPI work area can be smaller than the usual minimum. Keep
     * the header groups, detail actions and six keypad rows separated. */
    int fit = lower(MulDiv(ui.w, 96, 480), MulDiv(ui.h, 96, 340));
    int dpi = lower(ui.monitor_dpi, higher(48, fit));
    if (dpi != ui.dpi || !ui.fonts[UI]) {
        ui.dpi = dpi;
        create_fonts();
    }
    ui.short_window = ui.h < dp(555);
    ui.low_height = ui.h < dp(380);
    ui.compact = ui.w < dp(880);
    ui.margin = dp(ui.low_height ? 9 : ui.short_window ? 12 : ui.compact ? 15 : 22);
    ui.header = dp(ui.low_height ? 45 : ui.short_window ? 54 : 70);
    ui.footer = dp(ui.low_height ? 22 : ui.short_window ? 26 : 34);
    int gap = dp(ui.low_height ? 6 : ui.short_window ? 9 : 14);
    int available = ui.h - ui.header - ui.footer;
    int m = ui.margin, w = ui.w - m*2;
    bool main_panel = ui.panel_type == MAIN_PANEL;
    bool show_tape = main_panel && (ui.view == TAPE || (ui.view == CALCULATOR && !ui.compact));
    HWND previous_focus = GetFocus();
    ui.tab_count = 0;
    for (int i = 1; i < BTN_COUNT; ++i) ui.buttons[i].shown = false;
    if (show_tape) measure_tape();
    if (!main_panel) hide_control(ui.input);
    if (ui.panel_type != LIBRARY) hide_control(ui.search);
    if (ui.panel_type != DETAILS && showing(ui.output)) {
        hide_control(ui.output);
        SetWindowTextW(ui.output, L"");
    }
    if (!show_tape && ui.panel_type != LIBRARY) hide_control(ui.list);
    if ((!main_panel || ui.view != PLOT) && showing(ui.canvas)) {
        hide_control(ui.canvas);
        forget_plot_image();
        ui.graph.inside = ui.graph.tracing = false;
    }
    layout_header();
    if (main_panel) {
        int display_h = ui.view == CALCULATOR ?
            clamp_int(available*29/100, dp(ui.low_height ? 84 : ui.short_window ? 111 : 137), dp(200)) :
            dp(ui.low_height ? 48 : ui.short_window ? 70 : 86);
        int left_w = w;
        if (show_tape && ui.view == CALCULATOR)
            left_w = clamp_int((w-gap)*59/100, dp(490), dp(850));
        ui.display = box(m,ui.header,left_w,display_h);
        layout_editor();
        RECT rest = box(m, ui.display.bottom+gap, left_w, available-display_h-gap);
        if (ui.view == CALCULATOR) layout_keypad(rest);
        if (show_tape) {
            ui.history = ui.view == TAPE ? rest :
                box(m+left_w+gap, ui.header, w-left_w-gap, available);
            layout_tape();
        } else if (ui.view == PLOT) {
            ui.chart = rest;
            layout_plot();
        }
    } else {
        ui.panel = box(m,ui.header,w,available);
        layout_panel();
    }
    for (int i = 1; i < BTN_COUNT; ++i) {
        if (!ui.buttons[i].shown) {
            ui.buttons[i].hover = false;
            hide_control(ui.buttons[i].window);
        }
    }
    if (showing(ui.list)) scroll_to(active_list()->scroll);
    HWND focus = GetFocus();
    if ((!focus && previous_focus && GetParent(previous_focus) == ui.window) ||
        (focus && GetParent(focus) == ui.window && (!showing(focus) || !IsWindowEnabled(focus))))
        SetFocus(ui.panel_type == LIBRARY ? ui.search :
                 ui.panel_type == DETAILS ? ui.output : ui.input);
    redraw(ui.window);
    redraw(ui.canvas);
    redraw(ui.input);
    redraw(ui.search);
    redraw(ui.output);
}

static bool change_view(enum View next)
{
    if (GetCapture() == ui.list || GetCapture() == ui.canvas) ReleaseCapture();
    bool was_graph = ui.view == PLOT;
    if (was_graph != (next == PLOT)) {
        remember(was_graph ? &ui.graph_draft : &ui.calc_draft);
        if (!restore(was_graph ? &ui.calc_draft : &ui.graph_draft)) return false;
        ui.recall = -1;
    }
    ui.panel_type = MAIN_PANEL;
    ui.view = next;
    SetWindowTextW(ui.list,L"Calculation tape");
    ui.notice[0] = 0;
    layout();
    if (next == PLOT || was_graph) request_plot(65);
    if (next == TAPE && ui.record_count) {
        reveal_row();
        SetFocus(ui.list);
    } else {
        SetFocus(ui.input);
    }
    return true;
}

static void show_panel(enum Panel next)
{
    if (next == DETAILS && !ui.record_count) return;
    if (GetCapture() == ui.list || GetCapture() == ui.canvas) ReleaseCapture();
    ui.panel_type = next;
    SetWindowTextW(ui.list, next == LIBRARY ? L"Library results" : L"Calculation tape");
    ui.notice[0] = 0;
    if (next == LIBRARY) {
        ui.setting_text = true;
        SetWindowTextW(ui.search, L"");
        ui.setting_text = false;
        filter_catalog();
    } else if (next == DETAILS) {
        update_output();
    }
    layout();
    if (ui.view == PLOT) request_plot(65);
    if (next == LIBRARY) SetFocus(ui.search);
    else if (next == DETAILS) SetFocus(ui.output);
    else {
        SetFocus(ui.view == TAPE && ui.record_count ? ui.list : ui.input);
        if (showing(ui.list)) reveal_row();
    }
}

/* Surface and control painting --------------------------------------- */

static void copy_icon(HDC dc, int cx, int cy, COLORREF color, COLORREF bg)
{
    int side = dp(12), delta = dp(3);
    rounded(dc, box(cx-side/2-delta,cy-side/2-delta,side,side), dp(2), bg, color);
    rounded(dc, box(cx-side/2+delta,cy-side/2+delta,side,side), dp(2), bg, color);
}

static void backspace_icon(HDC dc, int cx, int cy, COLORREF color)
{
    int w = dp(13), h = dp(8);
    POINT outline[] = {
        {cx-w,cy}, {cx-w+dp(7),cy-h}, {cx+w,cy-h}, {cx+w,cy+h},
        {cx-w+dp(7),cy+h}, {cx-w,cy}
    };
    HPEN pen = CreatePen(PS_SOLID, higher(1,dp(2)), color);
    HGDIOBJ old = SelectObject(dc, pen ? (HGDIOBJ)pen : GetStockObject(DC_PEN));
    if (!pen) SetDCPenColor(dc, color);
    Polyline(dc, outline, (int)COUNT(outline));
    int d = dp(4);
    cx += dp(3);
    MoveToEx(dc, cx-d, cy-d, NULL);
    LineTo(dc, cx+d, cy+d);
    MoveToEx(dc, cx-d, cy+d, NULL);
    LineTo(dc, cx+d, cy-d);
    if (old) SelectObject(dc, old);
    if (pen) DeleteObject(pen);
}

static void paint_button(const DRAWITEMSTRUCT *item)
{
    if (!item->CtlID || item->CtlID >= BTN_COUNT) return;
    int id = (int)item->CtlID;
    Button *b = &ui.buttons[id];
    if (!b->caption) return;
    HDC dc = item->hDC;
    RECT r = item->rcItem;
    Colors *c = &ui.colors;
    bool keypad_button = id >= BTN_FIRST_KEY;
    bool header = id <= BTN_LIBRARY;
    bool down = (item->itemState & ODS_SELECTED) != 0;
    bool disabled = (item->itemState & ODS_DISABLED) != 0;
    bool focus = (item->itemState & ODS_FOCUS) && ui.keyboard_focus;
    bool active = (id == BTN_LIBRARY && ui.panel_type == LIBRARY) ||
                  (id == BTN_FIRST_KEY && ui.second) ||
                  (ui.panel_type != LIBRARY && id == (int)ui.view + BTN_CALC);
    COLORREF outside = header || keypad_button ? c->base : c->surface;
    COLORREF bg = outside, color = c->text;
    enum Typeface font = MEDIUM;
    switch (b->style) {
    case TAB: color = c->muted; break;
    case TOOL: bg = header ? c->surface : c->key; color = c->muted; break;
    case GHOST: color = c->muted; font = TITLE; break;
    case PRIMARY: bg = c->accent; color = c->on_accent; font = keypad_button ? DIGIT : MEDIUM; break;
    case NUMBER: bg = c->number; font = DIGIT; break;
    case FUNCTION: bg = c->key; color = c->muted; font = MATH; break;
    case OPERATOR: bg = c->op; color = c->blue; font = DIGIT; break;
    case MODIFIER: bg = c->selected; color = c->accent; break;
    }
    if (id == BTN_ZOOM_IN || id == BTN_ZOOM_OUT) font = TITLE;
    if (active) {
        bg = c->selected;
        color = c->accent;
        if (id == BTN_FIRST_KEY) {
            bg = c->accent;
            color = c->on_accent;
        }
    }
    if (disabled) {
        color = blend(color,outside,56);
        bg = blend(bg,outside,38);
    } else if (down) {
        bg = blend(bg, color, 24);
    } else if (b->hover) {
        bg = blend(bg, color, 10);
    }
    COLORREF edge = (focus || (ui.high_contrast && !disabled)) ? c->accent : bg;
    if (ui.light && b->style == NUMBER && !focus) edge = c->edge;
    fill(dc, r, outside);
    int radius = lower(dp(keypad_button ? 11 : 8), height(r)/3);
    rounded(dc, r, radius, bg, edge);
    if (header && active && ui.high_contrast)
        fill(dc, box(dp(9), r.bottom-dp(5), width(r)-dp(18), dp(2)), color);
    if (focus) {
        RECT inset = r;
        InflateRect(&inset,-dp(3),-dp(3));
        rounded(dc, inset, higher(1,radius-dp(3)), bg, color);
    }
    if (down) OffsetRect(&r,0,dp(1));
    int x = (r.left+r.right)/2, y = (r.top+r.bottom)/2;
    if (id == BTN_COPY_LAST) {
        copy_icon(dc,x,y,color,bg);
    } else if (id == BTN_FIRST_KEY + KEY_COLS - 1) {
        backspace_icon(dc,x,y,color);
    } else {
        if (id == BTN_ANGLE || (id == BTN_SETTINGS && ui.w >= dp(780))) {
            int center = r.right - dp(14);
            stroke(dc, center-dp(4), y-dp(2), center, y+dp(2), color, dp(1));
            stroke(dc, center, y+dp(2), center+dp(4), y-dp(2), color, dp(1));
            r.right -= dp(14);
        }
        if (height(r) < ui.line_height[font] || width(r)-dp(5) <
            text_width(dc,b->caption,(int)wcslen(b->caption),font)) {
            font = font == DIGIT && height(r) >= ui.line_height[MATH] ? MATH : MEDIUM;
        }
        label(dc, r, b->caption, font, color, DT_CENTER);
    }
}

static void draw_brand(HDC dc)
{
    Colors *c = &ui.colors;
    int cx = ui.margin + dp(16), cy = ui.header/2;
    int r = dp(15);
    circle(dc, cx, cy, r, c->base, c->accent);
    HGDIOBJ old_brush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    HGDIOBJ old_pen = SelectObject(dc, GetStockObject(DC_PEN));
    SetDCPenColor(dc, c->accent);
    Ellipse(dc, cx-r/2, cy-r, cx+r/2+1, cy+r+1);
    SelectObject(dc, old_brush);
    SelectObject(dc, old_pen);
    stroke(dc, cx-r-dp(2), cy, cx+r+dp(2), cy, c->accent, dp(1));
    circle(dc, cx+dp(7), cy-dp(5), dp(4), c->accent, c->base);
    int left = cx + dp(26);
    int available = ui.buttons[BTN_CALC].bounds.left - left - dp(5);
    if (available > 0)
        label(dc, box(left, 0, available, ui.header), MERIDIAN_TITLE, LOGO, c->text, DT_LEFT);
}

static void draw_display(HDC dc)
{
    Colors *c = &ui.colors;
    RECT r = ui.display;
    int pad = dp(ui.short_window ? 10 : 15);
    int x = r.left + pad;
    bool calculator = ui.view == CALCULATOR;
    bool graph = ui.view == PLOT;
    rounded(dc, r, dp(14), c->surface, GetFocus() == ui.input ? c->accent : c->edge);
    RECT heading = box(x, r.top+dp(ui.short_window ? 4 : 8), width(r)-pad*2, dp(18));
    if (!ui.low_height) {
        label(dc, heading, graph ? L"EXPRESSION IN X" : L"EXPRESSION", LABEL, c->faint, DT_LEFT);
        const wchar_t *hint = graph ? L"Enter to draw" : L"Enter to calculate";
        if (!graph && ui.record_count) hint = L"\u2191 \u2193 History      Enter to calculate";
        label(dc, heading, hint, SMALL, c->faint, DT_RIGHT);
    }
    RECT prompt = ui.input_frame;
    prompt.right = prompt.left - dp(5);
    prompt.left = x;
    label(dc, prompt, graph ? L"y =" : L"\u203a", graph ? TITLE : RESULT, c->accent, DT_LEFT);
    if (!calculator) return;
    int y = ui.answer_divider;
    fill(dc, box(x,y,width(r)-2*pad,1), c->edge);
    RECT prefix = box(x,y+1,dp(25),r.bottom-y-1);
    int start = r.left + pad + dp(28);
    RECT answer = box(start, y+1, ui.buttons[BTN_COPY_LAST].bounds.left-dp(6)-start,
                      r.bottom-y-1);
    if (calculating()) {
        label(dc, prefix, L"=", TITLE, c->accent, DT_LEFT);
        label(dc, answer, L"Calculating\u2026", TITLE, c->muted, DT_LEFT);
        return;
    }
    Record *record = ui.record_count ? &ui.records[0] : NULL;
    const wchar_t *text = record ? record->text : L"0";
    bool error = record && record->kind == MD_ERROR;
    bool info = record && record->kind == MD_INFO;
    COLORREF color = error ? c->bad : info ? c->blue : record ? c->text : c->faint;
    label(dc, prefix, error ? L"!" : info ? L"i" : L"=", TITLE,
          error ? c->bad : info ? c->blue : c->accent, DT_LEFT);
    if (record && (record->preview_lines > 1 || record->clipped)) {
        label(dc, answer, L"Open \u203a", MEDIUM, c->accent, DT_RIGHT);
        answer.right -= dp(70);
    }
    int n = record ? record->preview_length[0] : 1;
    enum Typeface font = error || info ? MEDIUM : ui.low_height ? SHORT_RESULT : RESULT;
    if (font == RESULT && text_width(dc, text, n, font) > width(answer)) font = SHORT_RESULT;
    if (font == SHORT_RESULT && text_width(dc, text, n, font) > width(answer)) font = CODE;
    text_part(dc, answer, text, n, font, color, DT_LEFT);
}

static void draw_tape_frame(HDC dc)
{
    RECT r = ui.history;
    Colors *c = &ui.colors;
    rounded(dc, r, dp(14), c->surface, GetFocus() == ui.list ? c->accent : c->edge);
    int h = dp(ui.short_window ? 41 : 51);
    label(dc, box(r.left+dp(16), r.top, dp(52), h), L"Tape", TITLE, c->text, DT_LEFT);
    if (ui.record_count) {
        wchar_t count[16];
        swprintf(count, COUNT(count), L"%d", ui.record_count);
        RECT area = box(r.left+dp(72),r.top+(h-dp(21))/2,dp(38),dp(21));
        rounded(dc, area, dp(9), c->inset, c->inset);
        label(dc, area, count, LABEL, c->muted, DT_CENTER);
    }
}

static void draw_plot_frame(HDC dc)
{
    RECT r = ui.chart;
    Colors *c = &ui.colors;
    rounded(dc, r, dp(14), c->surface, GetFocus() == ui.canvas ? c->accent : c->edge);
    RECT home = ui.buttons[BTN_HOME].bounds;
    int start = r.left + dp(18);
    int cy = (home.top + home.bottom)/2;
    stroke(dc,start,cy,start+dp(20),cy,c->accent,dp(3));
    label(dc, box(start+dp(29),home.top,dp(32),height(home)), L"y =", MEDIUM,
          c->muted, DT_LEFT);
    label(dc, box(start+dp(62),home.top,home.left-start-dp(70),height(home)),
          ui.graph.formula, MONO, c->text, DT_LEFT);
}

static void draw_panel(HDC dc)
{
    RECT r = ui.panel;
    RECT back = ui.buttons[BTN_BACK].bounds;
    Colors *c = &ui.colors;
    int pad = dp(ui.short_window ? 12 : 17);
    int x = r.left + pad;
    rounded(dc, r, dp(14), c->surface, c->edge);
    RECT title = box(x,back.top,back.left-x-dp(8),height(back));
    if (ui.panel_type == LIBRARY) {
        label(dc, title, L"Library", LOGO, c->text, DT_LEFT);
        wchar_t count[60];
        swprintf(count, COUNT(count), L"%d %ls", ui.catalog.shown,
                 ui.catalog.shown == 1 ? L"entry" : L"entries");
        title.left += dp(96);
        label(dc, title, count, UI, c->muted, DT_LEFT);
        RECT search = ui.input_frame;
        rounded(dc, search, dp(8), c->inset,
                GetFocus() == ui.search ? c->accent : c->edge);
        int sx = search.left + dp(19), sy = (search.top+search.bottom)/2 - dp(2);
        circle(dc, sx,sy,dp(7),c->inset,c->muted);
        stroke(dc,sx+dp(5),sy+dp(5),sx+dp(11),sy+dp(11),c->muted,dp(2));
    } else {
        Record *record = selected_record();
        if (!record) return;
        bool error = record->kind == MD_ERROR;
        wchar_t heading[100];
        if (error && record->column) {
            swprintf(heading, COUNT(heading), L"Error at byte %lu", (unsigned long)record->column);
        } else {
            wcscpy(heading, error ? L"Error" : record->kind == MD_INFO ? L"Information" : L"Result");
        }
        label(dc, title, heading, LOGO, error ? c->bad : c->text, DT_LEFT);
        label(dc, box(x,back.bottom+dp(5),width(r)-2*pad,dp(31)), record->input, CODE,
              c->muted, DT_LEFT);
        rounded(dc, ui.output_frame, dp(8), c->inset,
                GetFocus() == ui.output ? c->accent : c->edge);
    }
}

static void draw_status(HDC dc)
{
    Colors *c = &ui.colors;
    bool busy = ui.worker.job != NULL || ui.waiting;
    int x = ui.margin, y = ui.h - ui.footer;
    COLORREF dot = busy ? c->warn : c->accent, color = c->faint;
    const wchar_t *text;
    if (ui.notice[0]) {
        color = ui.notice_error ? c->bad : c->muted;
        if (ui.notice_error) dot = c->bad;
        text = ui.notice;
    } else if (busy) {
        text = calculating() ? L"Calculating\u2026   You can keep editing."
                             : L"Sampling the curve\u2026";
        dot = blend(c->warn,c->base,abs((ui.busy_frame % 10)-5)*12);
    } else if (ui.panel_type == LIBRARY) {
        text = L"Search examples and functions     \u2191 \u2193 Browse     Enter to insert";
    } else if (ui.panel_type == DETAILS) {
        text = L"Ctrl+A Select all     Ctrl+C Copy selection     Esc Back";
    } else if (ui.view == PLOT) {
        text = ui.compact ? L"Drag to pan     Wheel to zoom     Home to reset" :
            L"Drag to pan     Wheel to zoom     Shift+\u2190 \u2192 Trace     Ctrl+C Copy point     Home to reset";
    } else if (GetFocus() == ui.list) {
        text = L"\u2191 \u2193 Browse     Enter Open     Ctrl+Enter Use input     Ctrl+C Copy";
    } else {
        text = ui.compact ? L"Ctrl+L Input     F1 Library     F3 Plot     F4 Tape" :
            L"Ctrl+L Focus input     Ctrl+K Library     Ctrl+Enter Plot this expression";
    }
    circle(dc, x+dp(4), y+ui.footer/2, dp(3), dot, dot);
    int space = ui.w - 2*x - dp(17);
    if (!ui.compact && !ui.notice[0]) {
        const wchar_t *hint = L"F2  Calculator     F3  Plot     F4  Tape";
        int end = text_width(dc,hint,(int)wcslen(hint),SMALL);
        if (space - end - dp(24) > text_width(dc,text,(int)wcslen(text),SMALL)) {
            label(dc,box(x,y,ui.w-2*x,ui.footer),hint,SMALL,c->faint,DT_RIGHT);
            space -= end + dp(24);
        }
    }
    label(dc,box(x+dp(17),y,space,ui.footer),text,SMALL,color,DT_LEFT);
}

static void paint_window(HDC dc, RECT client_area)
{
    fill(dc, client_area, ui.colors.base);
    RECT header = box(0, 0, ui.w, ui.header);
    RECT status = box(0, ui.h - ui.footer, ui.w, ui.footer);
    if (RectVisible(dc, &header)) draw_brand(dc);
    if (ui.panel_type == MAIN_PANEL) {
        if (RectVisible(dc, &ui.display)) draw_display(dc);
        if (showing(ui.list) && RectVisible(dc, &ui.history)) draw_tape_frame(dc);
        if (ui.view == PLOT && RectVisible(dc, &ui.chart)) draw_plot_frame(dc);
    } else if (RectVisible(dc, &ui.panel)) {
        draw_panel(dc);
    }
    if (RectVisible(dc, &status)) draw_status(dc);
}

/* Commands and keyboard routing -------------------------------------- */

enum MenuItem {
    MENU_PRECISION = 10, MENU_FORMAT = 20, MENU_THEME = 30,
    MENU_OPEN, MENU_USE, MENU_COPY, MENU_COPY_INPUT, MENU_AS_PLOT,
    MENU_REMOVE, MENU_CLEAR, MENU_COPY_POINT, MENU_RESET, MENU_FIT
};

static POINT below_button(int id)
{
    RECT r = ui.buttons[id].bounds;
    POINT p = {r.right, r.bottom + dp(4)};
    ClientToScreen(ui.window, &p);
    return p;
}

static int popup(HMENU menu, POINT at, bool right)
{
    UINT flags = TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON |
                 (right ? TPM_RIGHTALIGN : TPM_LEFTALIGN);
    int result = TrackPopupMenuEx(menu, flags, at.x, at.y, ui.window, NULL);
    DestroyMenu(menu);
    return result;
}

static HMENU create_menu(void)
{
    HMENU menu = CreatePopupMenu();
    if (!menu) notice(L"Could not open the menu.", true);
    return menu;
}

static void angle_menu(void)
{
    static const wchar_t *const units[] = {L"RAD",L"DEG",L"GRAD",L"TURN"};
    static const wchar_t *const names[] = {L"Radians",L"Degrees",L"Gradians",L"Turns"};
    static const wchar_t *const commands[] = {
        L":angle rad", L":angle deg", L":angle grad", L":angle turn"
    };
    HMENU menu = create_menu();
    if (!menu) return;
    for (size_t i = 0; i < COUNT(units); ++i) {
        UINT flags = wcscmp(units[i],ui.angle) == 0 ? MF_CHECKED : MF_UNCHECKED;
        AppendMenuW(menu,flags,i+1,names[i]);
    }
    int selected = popup(menu, below_button(BTN_ANGLE), true);
    if (selected > 0 && selected <= (int)COUNT(units)) submit(commands[selected-1],false);
}

static void settings_menu(void)
{
    static const int digits[] = {6,10,12,15,17};
    static const struct {
        const char *name;
        const wchar_t *caption, *command;
    } formats[] = {
        {"auto", L"Automatic", L":format auto"},
        {"fixed", L"Fixed decimal", L":format fixed"},
        {"sci", L"Scientific", L":format sci"},
        {"eng", L"Engineering", L":format eng"}
    };
    HMENU menu = create_menu();
    if (!menu) return;
    AppendMenuW(menu, MF_GRAYED, 0, L"Precision");
    for (size_t i = 0; i < COUNT(digits); ++i) {
        wchar_t text[40];
        swprintf(text, COUNT(text), L"%d digits", digits[i]);
        UINT flags = digits[i] == ui.precision ? MF_CHECKED : MF_UNCHECKED;
        AppendMenuW(menu, flags, MENU_PRECISION + i, text);
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_GRAYED, 0, L"Number format");
    for (size_t i = 0; i < COUNT(formats); ++i) {
        UINT flags = !strcmp(formats[i].name, ui.format) ? MF_CHECKED : MF_UNCHECKED;
        AppendMenuW(menu, flags, MENU_FORMAT + i, formats[i].caption);
    }
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, ui.high_contrast ? MF_GRAYED : MF_STRING, MENU_THEME,
                ui.light ? L"Use dark colors" : L"Use light colors");
    int selected = popup(menu, below_button(BTN_SETTINGS), true);
    if (selected >= MENU_PRECISION && selected < MENU_PRECISION + (int)COUNT(digits)) {
        wchar_t command[40];
        swprintf(command, COUNT(command), L":precision %d", digits[selected-MENU_PRECISION]);
        submit(command,false);
    } else if (selected >= MENU_FORMAT && selected < MENU_FORMAT + (int)COUNT(formats)) {
        submit(formats[selected-MENU_FORMAT].command, false);
    } else if (selected == MENU_THEME) {
        ui.light = !ui.light;
        choose_colors();
        layout();
    }
}

static void plot_line(const wchar_t *line)
{
    if (change_view(PLOT) && load_line(line)) draw_formula();
}

static void tape_menu(POINT where)
{
    Record *r = selected_record();
    if (!r) return;
    HMENU menu = create_menu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, MENU_OPEN, L"Open result\tEnter");
    AppendMenuW(menu, MF_STRING, MENU_USE, L"Use input\tCtrl+Enter");
    AppendMenuW(menu, MF_STRING, MENU_COPY, L"Copy result\tCtrl+C");
    AppendMenuW(menu, MF_STRING, MENU_COPY_INPUT, L"Copy input");
    AppendMenuW(menu, MF_STRING, MENU_AS_PLOT, L"Plot input");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, MF_STRING, MENU_REMOVE, L"Remove from tape\tDel");
    AppendMenuW(menu, MF_STRING, MENU_CLEAR, L"Clear visible tape");
    switch (popup(menu,where,false)) {
    case MENU_OPEN: open_row(); break;
    case MENU_USE: use_record(); break;
    case MENU_COPY: copy_record(); break;
    case MENU_COPY_INPUT: copy_text(r->input); break;
    case MENU_AS_PLOT: plot_line(r->input); break;
    case MENU_REMOVE: delete_selected(); break;
    case MENU_CLEAR: clear_tape(); layout(); SetFocus(ui.input); break;
    }
}

static void plot_menu(POINT where)
{
    HMENU menu = create_menu();
    if (!menu) return;
    double x, y;
    UINT point = plot_current() && probe(&x, &y) ? MF_STRING : MF_GRAYED;
    UINT formula = ui.graph.formula[0] ? MF_STRING : MF_GRAYED;
    AppendMenuW(menu, point, MENU_COPY_POINT, L"Copy sampled point\tCtrl+C");
    AppendMenuW(menu, formula, MENU_COPY_INPUT, L"Copy plotted expression");
    AppendMenuW(menu, formula, MENU_USE, L"Use expression in calculator");
    AppendMenuW(menu, MF_SEPARATOR, 0, NULL);
    AppendMenuW(menu, plot_current() || plotting() ? MF_STRING : MF_GRAYED, MENU_FIT, L"Fit Y\tF");
    AppendMenuW(menu, MF_STRING, MENU_RESET, L"Reset view\tHome");
    switch (popup(menu,where,false)) {
    case MENU_COPY_POINT: copy_probe(); break;
    case MENU_COPY_INPUT: copy_text(ui.graph.formula); break;
    case MENU_USE: if (change_view(CALCULATOR)) load_line(ui.graph.formula); break;
    case MENU_FIT: fit_y(); break;
    case MENU_RESET: reset_plot(); break;
    }
}

static void handle_button(int id)
{
    if (id >= BTN_FIRST_KEY && id < BTN_COUNT) {
        press_key(id - BTN_FIRST_KEY);
        return;
    }
    switch (id) {
    case BTN_CALC: change_view(CALCULATOR); break;
    case BTN_PLOT: change_view(PLOT); break;
    case BTN_TAPE: change_view(TAPE); break;
    case BTN_ANGLE: case BTN_SETTINGS:
        if (id == BTN_ANGLE) angle_menu();
        else settings_menu();
        if (ui.panel_type == MAIN_PANEL) SetFocus(ui.input);
        else SetFocus(ui.panel_type == LIBRARY ? ui.search : ui.output);
        break;
    case BTN_LIBRARY: case BTN_EXAMPLES:
        show_panel(ui.panel_type == LIBRARY ? MAIN_PANEL : LIBRARY);
        break;
    case BTN_CLEAR: load_line(L""); break;
    case BTN_RUN: SetFocus(ui.input); run_input(); break;
    case BTN_COPY_LAST: copy_latest(); break;
    case BTN_REUSE: use_record(); break;
    case BTN_COPY: copy_record(); break;
    case BTN_DETAILS: show_panel(DETAILS); break;
    case BTN_MORE: tape_menu(below_button(id)); break;
    case BTN_FIT: fit_y(); SetFocus(ui.canvas); break;
    case BTN_HOME: reset_plot(); SetFocus(ui.canvas); break;
    case BTN_ZOOM_IN: case BTN_ZOOM_OUT:
        zoom_plot(id == BTN_ZOOM_IN ? 0.8 : 1.25, ui.graph.w/2, ui.graph.h/2);
        SetFocus(ui.canvas);
        break;
    case BTN_BACK: show_panel(MAIN_PANEL); break;
    case BTN_INSERT: apply_catalog_entry(); break;
    case BTN_NEWER: select_record(ui.tape_list.current - 1); layout(); break;
    case BTN_OLDER: select_record(ui.tape_list.current + 1); layout(); break;
    }
}

static bool keypad_control(HWND window)
{
    if (!window || window == ui.window) return false;
    int id = GetDlgCtrlID(window);
    return id >= BTN_FIRST_KEY && id < BTN_COUNT;
}

static void cycle_tab(int direction)
{
    if (!ui.tab_count) return;
    HWND focus = GetFocus();
    int index = direction > 0 ? -1 : 0;
    for (int i = 0; i < ui.tab_count; ++i) {
        if (focus == ui.tab_order[i] ||
            (keypad_control(focus) && keypad_control(ui.tab_order[i]))) {
            index = i;
            break;
        }
    }
    index = (index + direction + ui.tab_count) % ui.tab_count;
    HWND next = ui.tab_order[index];
    if (keypad_control(next)) next = ui.buttons[BTN_FIRST_KEY+ui.key_focus].window;
    SetFocus(next);
}

static void delete_word(HWND editor)
{
    wchar_t text[INPUT_CAP] = {0};
    DWORD start, end;
    DWORD len = (DWORD)GetWindowTextW(editor, text, INPUT_CAP);
    edit_selection(editor, text, len, &start, &end);
    if (start == end) {
        while (start && iswspace(text[start-1])) --start;
        if (start && (iswalnum(text[start-1]) || text[start-1] == L'_')) {
            while (start && (iswalnum(text[start-1]) || text[start-1] == L'_')) --start;
        } else if (start) {
            start -= start >= 2 && surrogate_pair(text[start-2], text[start-1]) ? 2 : 1;
        }
    }
    SendMessageW(editor,EM_SETSEL,start,end);
    SendMessageW(editor,EM_REPLACESEL,TRUE,(LPARAM)L"");
}

static bool pretranslate(const MSG *msg)
{
    if (msg->message == WM_MOUSEWHEEL) {
        POINT screen = {GET_X_LPARAM(msg->lParam),GET_Y_LPARAM(msg->lParam)};
        HWND target = WindowFromPoint(screen);
        if (target == ui.canvas || target == ui.list) {
            SendMessageW(target, WM_MOUSEWHEEL, msg->wParam, msg->lParam);
            return true;
        }
    }
    if (msg->message == WM_LBUTTONDOWN || msg->message == WM_RBUTTONDOWN) {
        ui.keyboard_focus = false;
        return false;
    }
    if (msg->message != WM_KEYDOWN && msg->message != WM_SYSKEYDOWN) return false;
    WPARAM key = msg->wParam;
    HWND focus = GetFocus();
    bool ctrl = GetKeyState(VK_CONTROL) < 0;
    bool shift = GetKeyState(VK_SHIFT) < 0;
    bool repeat = (msg->lParam & (1L << 30)) != 0;
    /* A held key must not carry an action across a focus or panel change.
     * In particular, inserting a library command must never submit it. */
    if (repeat && (key == VK_RETURN || key == VK_ESCAPE || key == VK_F1 ||
                   (ctrl && key == 'K') || (key == VK_DELETE && ui.deleting_row))) return true;
    if (key == VK_DELETE) ui.deleting_row = focus == ui.list && ui.panel_type != LIBRARY;
    if (GetKeyState(VK_MENU) < 0) {
        if (!ctrl && key == 'A') {
            angle_menu();
            return true;
        }
        return false;
    }
    if (key == VK_TAB) {
        ui.keyboard_focus = true;
        if (ctrl) change_view((enum View)(((int)ui.view + (shift ? 2 : 1)) % 3));
        else cycle_tab(shift ? -1 : 1);
        return true;
    }
    if (key == VK_ESCAPE) {
        if (ui.panel_type != MAIN_PANEL) show_panel(MAIN_PANEL);
        else if (focus != ui.input) SetFocus(ui.input);
        else load_line(L"");
        return true;
    }
    if (key == VK_F1 || (ctrl && key == 'K')) {
        handle_button(BTN_LIBRARY);
        return true;
    }
    if (key >= VK_F2 && key <= VK_F4) {
        change_view((enum View)(key - VK_F2));
        return true;
    }
    if (ctrl && key == VK_OEM_COMMA) {
        settings_menu();
        return true;
    }
    if (ctrl && key == 'L') {
        if (ui.panel_type != MAIN_PANEL) show_panel(MAIN_PANEL);
        SetFocus(ui.input);
        SendMessageW(ui.input,EM_SETSEL,0,-1);
        return true;
    }
    if (ctrl && shift && key == 'C') {
        if (ui.panel_type == DETAILS) copy_record();
        else copy_latest();
        return true;
    }
    if (ctrl && key == 'A' && (focus == ui.input || focus == ui.search || focus == ui.output)) {
        SendMessageW(focus, EM_SETSEL, 0, -1);
        return true;
    }
    if (ctrl && key == VK_BACK && (focus == ui.input || focus == ui.search)) {
        delete_word(focus);
        return true;
    }
    if (focus == ui.input) {
        if ((ctrl && key == 'V') || (!ctrl && shift && key == VK_INSERT)) {
            paste_line();
            return true;
        }
        if (key == VK_RETURN) {
            if (ctrl && ui.view != PLOT) {
                wchar_t line[INPUT_CAP];
                if (GetWindowTextW(ui.input, line, INPUT_CAP) > 0) plot_line(line);
                else change_view(PLOT);
            } else run_input();
            return true;
        }
        if (key == VK_UP || key == VK_DOWN) {
            if (ui.view == PLOT) SetFocus(ui.canvas);
            else if (ctrl && ui.record_count && showing(ui.list)) SetFocus(ui.list);
            else recall(key == VK_UP ? 1 : -1);
            return true;
        }
    } else if (focus == ui.search) {
        if (key == VK_RETURN) {
            apply_catalog_entry();
            return true;
        }
        if (key == VK_UP || key == VK_DOWN || key == VK_PRIOR || key == VK_NEXT) {
            list_navigation(key);
            return true;
        }
    } else if (focus && focus != ui.window) {
        int id = GetDlgCtrlID(focus);
        if (id >= BTN_CALC && id < BTN_COUNT) {
            if (key == VK_RETURN) {
                SendMessageW(focus,BM_CLICK,0,0);
                return true;
            }
            if (keypad_control(focus) && key >= VK_LEFT && key <= VK_DOWN) {
                int r = (id - BTN_FIRST_KEY) / KEY_COLS;
                int c = (id - BTN_FIRST_KEY) % KEY_COLS;
                if (key == VK_LEFT) c = (c + KEY_COLS - 1) % KEY_COLS;
                if (key == VK_RIGHT) c = (c + 1) % KEY_COLS;
                if (key == VK_UP) r = (r + KEY_ROWS - 1) % KEY_ROWS;
                if (key == VK_DOWN) r = (r + 1) % KEY_ROWS;
                ui.key_focus = r*KEY_COLS + c;
                ui.keyboard_focus = true;
                SetFocus(ui.buttons[BTN_FIRST_KEY+ui.key_focus].window);
                return true;
            }
        }
    }
    return false;
}

/* Win32 integration --------------------------------------------------- */

static bool delete_pair(HWND editor, bool backward)
{
    DWORD start = 0, end = 0;
    SendMessageW(editor, EM_GETSEL, (WPARAM)&start, (LPARAM)&end);
    wchar_t text[INPUT_CAP];
    DWORD length = (DWORD)GetWindowTextW(editor, text, INPUT_CAP);
    if (start > end || end > length) return false;
    bool split_start = start && surrogate_pair(text[start-1], text[start]);
    bool split_end = end && surrogate_pair(text[end-1], text[end]);
    if (split_start || split_end) {
        if (split_start) --start;
        if (split_end) ++end;
    } else if (start != end) {
        return false;
    } else if (backward && start >= 2 && surrogate_pair(text[start-2], text[start-1])) {
        start -= 2;
    } else if (!backward && end < length && surrogate_pair(text[end], text[end+1])) {
        end += 2;
    } else {
        return false;
    }
    SendMessageW(editor, EM_SETSEL, start, end);
    SendMessageW(editor, EM_REPLACESEL, TRUE, (LPARAM)L"");
    return true;
}

static LRESULT CALLBACK expression_proc(HWND window, UINT message, WPARAM key, LPARAM data)
{
    if (message == WM_PASTE) {
        paste_line();
        return 0;
    }
    if (message == WM_CHAR && key == VK_BACK && delete_pair(window, true)) return 0;
    if (message == WM_KEYDOWN && key == VK_DELETE && GetKeyState(VK_CONTROL) >= 0 &&
        GetKeyState(VK_SHIFT) >= 0 && delete_pair(window, false)) return 0;
    return CallWindowProcW(ui.input_proc, window, message, key, data);
}

static LRESULT CALLBACK button_proc(HWND window, UINT message, WPARAM key, LPARAM data)
{
    int id = GetDlgCtrlID(window);
    if (id > 0 && id < BTN_COUNT) {
        Button *b = &ui.buttons[id];
        if (message == WM_MOUSEMOVE && !b->hover) {
            b->hover = true;
            track_leave(window);
            redraw(window);
        } else if (message == WM_MOUSELEAVE) {
            b->hover = false;
            redraw(window);
        } else if (message == WM_CHAR && key > 32 && GetKeyState(VK_CONTROL) >= 0 &&
                   ui.panel_type != DETAILS) {
            HWND editor = ui.panel_type == LIBRARY ? ui.search : ui.input;
            SetFocus(editor);
            SendMessageW(editor, message, key, data);
            return 0;
        }
        if (b->original) return CallWindowProcW(b->original, window, message, key, data);
    }
    return DefWindowProcW(window, message, key, data);
}

static HWND child(const wchar_t *type, const wchar_t *name, int id, DWORD flags)
{
    return CreateWindowExW(0, type, name, WS_CHILD | WS_TABSTOP | WS_CLIPSIBLINGS | flags,
                           0, 0, 0, 0, ui.window, (HMENU)(INT_PTR)id, ui.instance, NULL);
}

static bool create_controls(void)
{
    ui.input = child(L"EDIT", L"", CTL_INPUT, ES_AUTOHSCROLL | ES_NOHIDESEL);
    ui.search = child(L"EDIT", L"", CTL_SEARCH, ES_AUTOHSCROLL);
    ui.output = child(L"EDIT", L"", CTL_OUTPUT, ES_MULTILINE | ES_READONLY |
                      ES_AUTOHSCROLL | ES_AUTOVSCROLL | WS_VSCROLL | WS_HSCROLL | ES_NOHIDESEL);
    ui.list = child(LIST_CLASS, L"Calculation tape", CTL_LIST, 0);
    ui.canvas = child(PLOT_CLASS, L"Plot of y as a function of x", CTL_CANVAS, 0);
    if (!ui.input || !ui.search || !ui.output || !ui.list || !ui.canvas) return false;
    ui.input_proc = (WNDPROC)SetWindowLongPtrW(ui.input, GWLP_WNDPROC, (LONG_PTR)expression_proc);
    if (!ui.input_proc) return false;
    SendMessageW(ui.input, EM_SETLIMITTEXT, MD_LINE_MAX, 0);
    SendMessageW(ui.search, EM_SETLIMITTEXT, SEARCH_CAP - 1, 0);
    SendMessageW(ui.output, EM_SETLIMITTEXT, 0x7ffffffe, 0);
    for (int i = 1; i < BTN_COUNT; ++i) {
        HWND control = child(L"BUTTON", L"", i, BS_OWNERDRAW | BS_NOTIFY);
        if (!control) return false;
        ui.buttons[i].window = control;
        WNDPROC previous = (WNDPROC)SetWindowLongPtrW(control,GWLP_WNDPROC,(LONG_PTR)button_proc);
        if (!previous) return false;
        ui.buttons[i].original = previous;
    }
    return true;
}

static void control_command(int id, int code)
{
    if (id > 0 && id < BTN_COUNT) {
        if (code == BN_CLICKED || code == BN_DOUBLECLICKED) handle_button(id);
        return;
    }
    if (code == EN_SETFOCUS || code == EN_KILLFOCUS) {
        redraw(ui.window);
    } else if (code == EN_CHANGE) {
        if (id == CTL_INPUT && !ui.setting_text) {
            ++ui.revision;
            ui.recall = -1;
            ui.fresh = false;
        } else if (id == CTL_SEARCH && !ui.setting_text && ui.panel_type == LIBRARY) {
            filter_catalog();
        }
    } else if (code == EN_MAXTEXT) {
        notice(L"The editor has reached its length limit.", true);
    } else if (code == EN_ERRSPACE) {
        notice(L"Insufficient memory for the editor.", true);
    }
}

static void on_timer(UINT_PTR id)
{
    if (id == PLOT_TIMER) {
        KillTimer(ui.window, PLOT_TIMER);
        if (!ui.graph.delayed) return;
        ui.graph.delayed = false;
        ui.graph.pending = true;
        schedule();
    } else if (id == NOTICE_TIMER) {
        KillTimer(ui.window, NOTICE_TIMER);
        ui.notice[0] = 0;
        redraw_status();
    } else if (id == BUSY_TIMER && ui.worker.job && !ui.notice[0]) {
        ui.busy_frame = (ui.busy_frame + 1) % 10;
        redraw_status();
    }
}

/* Resolve newer DPI entry points at run time for older Win32 systems. */
static void enable_dpi_awareness(void)
{
    HMODULE user = GetModuleHandleW(L"user32.dll");
    FARPROC address = GetProcAddress(user, "SetProcessDpiAwarenessContext");
    if (address) {
        BOOL (WINAPI *set_context)(HANDLE);
        memcpy(&set_context, &address, sizeof(set_context));
        if (set_context((HANDLE)(INT_PTR)-4)) return;  /* per-monitor V2 */
    }
    SetProcessDPIAware();
}

static int window_dpi(HWND window)
{
    FARPROC address = GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
    if (address && window) {
        UINT (WINAPI *get_dpi)(HWND);
        memcpy(&get_dpi, &address, sizeof(get_dpi));
        UINT dpi = get_dpi(window);
        if (dpi) return (int)dpi;
    }
    HDC screen = GetDC(NULL);
    if (!screen) return 96;
    int dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(NULL, screen);
    return dpi > 0 ? dpi : 96;
}

static RECT work_area(HWND window)
{
    MONITORINFO monitor = {0};
    monitor.cbSize = sizeof(monitor);
    HMONITOR handle = MonitorFromWindow(window,MONITOR_DEFAULTTOPRIMARY);
    if (GetMonitorInfoW(handle,&monitor)) return monitor.rcWork;
    RECT screen = box(0,0,GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN));
    SystemParametersInfoW(SPI_GETWORKAREA,0,&screen,0);
    return screen;
}

static LRESULT CALLBACK window_proc(HWND window, UINT message, WPARAM key, LPARAM data)
{
    switch (message) {
    case WM_CREATE:
        ui.window = window;
        ui.monitor_dpi = window_dpi(window);
        choose_colors();
        if (!create_controls()) return -1;
        layout();
        return 0;
    case WM_PAINT:
        draw_buffered(window,paint_window);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_DRAWITEM: {
        const DRAWITEMSTRUCT *item = (const DRAWITEMSTRUCT *)data;
        int saved = SaveDC(item->hDC);
        paint_button(item);
        if (saved) RestoreDC(item->hDC, saved);
        return TRUE;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT: {
        HDC dc = (HDC)key;
        COLORREF color = (HWND)data == ui.input ? ui.colors.surface : ui.colors.inset;
        SetTextColor(dc, ui.colors.text);
        SetBkColor(dc, color);
        SetDCBrushColor(dc, color);
        return (LRESULT)GetStockObject(DC_BRUSH);
    }
    case WM_COMMAND:
        control_command(LOWORD(key), HIWORD(key));
        return 0;
    case WM_SETFOCUS:
        if (ui.input)
            SetFocus(ui.panel_type == LIBRARY ? ui.search :
                     ui.panel_type == DETAILS ? ui.output : ui.input);
        return 0;
    case WM_LBUTTONDOWN: {
        POINT where = {GET_X_LPARAM(data),GET_Y_LPARAM(data)};
        if (ui.panel_type == MAIN_PANEL && PtInRect(&ui.display,where)) {
            if (ui.view == CALCULATOR && where.y >= ui.answer_divider && ui.record_count) {
                select_record(0);
                show_panel(DETAILS);
            } else {
                SetFocus(ui.input);
            }
        } else if (ui.panel_type == LIBRARY && PtInRect(&ui.input_frame,where)) {
            SetFocus(ui.search);
        }
        return 0;
    }
    case WM_SIZE:
        if (key != SIZE_MINIMIZED) layout();
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *limit = (MINMAXINFO *)data;
        RECT available = work_area(window);
        limit->ptMinTrackSize.x = lower(width(available), MulDiv(526, ui.monitor_dpi, 96));
        limit->ptMinTrackSize.y = lower(height(available), MulDiv(446, ui.monitor_dpi, 96));
        return 0;
    }
    case WM_DPICHANGED: {
        ui.monitor_dpi = HIWORD(key) ? HIWORD(key) : window_dpi(window);
        RECT suggested = *(const RECT *)data;
        SetWindowPos(window,NULL,suggested.left,suggested.top,width(suggested),height(suggested),
                     SWP_NOACTIVATE | SWP_NOZORDER);
        ui.graph.dirty = true;
        layout();
        return 0;
    }
    case WM_SETTINGCHANGE:
    case WM_SYSCOLORCHANGE:
        choose_colors();
        layout();
        return 0;
    case WM_TIMER:
        on_timer(key);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window,message,key,data);
}

/* Create the taskbar glyph from the same meridian as the window header. */
static HICON application_icon(void)
{
    BITMAPINFO info = {0};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = 32;
    info.bmiHeader.biHeight = -32;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void *bits = NULL;
    HBITMAP color = CreateDIBSection(NULL,&info,DIB_RGB_COLORS,&bits,NULL,0);
    if (!color) return NULL;
    if (!bits) {
        DeleteObject(color);
        return NULL;
    }
    uint32_t *pixel = bits;
    for (int y = 0; y < 32; ++y) {
        for (int x = 0; x < 32; ++x) {
            double a = x-15.5, b = y-15.5;
            double ring = hypot(a,b), ellipse = hypot(a*2,b);
            bool marker = hypot(a-6,b+4) < 3.5;
            bool ink = fabs(ring-12.5) < 1.2 || fabs(ellipse-12.5) < 1.6 ||
                       (fabs(b) <= 1 && fabs(a) < 15) || marker;
            pixel[y*32+x] = ring > 17.5 ? 0 : ink ? 0xff60e2c2u : 0xff17202eu;
        }
    }
    unsigned char mask[128] = {0};
    ICONINFO icon = {0};
    icon.fIcon = TRUE;
    icon.hbmMask = CreateBitmap(32,32,1,1,mask);
    icon.hbmColor = color;
    HICON result = icon.hbmMask ? CreateIconIndirect(&icon) : NULL;
    if (icon.hbmMask) DeleteObject(icon.hbmMask);
    DeleteObject(color);
    return result;
}

static bool register_classes(HICON icon)
{
    WNDCLASSEXW wc = {0};
    wc.cbSize = sizeof(wc);
    wc.hInstance = ui.instance;
    wc.hCursor = LoadCursorW(NULL,IDC_ARROW);
    wc.hIcon = icon;
    wc.lpszClassName = WINDOW_CLASS;
    wc.lpfnWndProc = window_proc;
    if (!RegisterClassExW(&wc)) return false;
    wc.style = CS_DBLCLKS;
    wc.lpszClassName = LIST_CLASS;
    wc.lpfnWndProc = list_proc;
    if (!RegisterClassExW(&wc)) return false;
    wc.lpszClassName = PLOT_CLASS;
    wc.lpfnWndProc = plot_proc;
    return RegisterClassExW(&wc) != 0;
}

static int message_loop(void)
{
    HANDLE events[] = {ui.worker.done, ui.worker.thread};
    for (;;) {
        DWORD event = MsgWaitForMultipleObjectsEx((DWORD)COUNT(events), events, INFINITE,
                                                  QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (event == WAIT_FAILED || event == WAIT_OBJECT_0 + 1) return 1;
        if (event == WAIT_OBJECT_0 && IsWindow(ui.window)) finish_job();
        /* Check for a finished job even during continuous input. */
        MSG message;
        for (int n = 0; n < 64 && PeekMessageW(&message, NULL, 0, 0, PM_REMOVE); ++n) {
            if (message.message == WM_QUIT) return (int)message.wParam;
            if (!pretranslate(&message)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
        }
    }
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR command, int show)
{
    (void)previous;
    (void)command;
    enable_dpi_awareness();
    ui.instance = instance;
    ui.dpi = ui.monitor_dpi = window_dpi(NULL);
    ui.recall = -1;
    ui.tape_list.hover = ui.catalog_list.hover = -1;
    ui.graph.span_x = ui.graph.span_y = 20;
    ui.graph.equal_units = true;
    wcscpy(ui.graph.formula,L"sin(x)");
    strcpy(ui.graph.expression,"sin(x)");
    wcscpy(ui.graph_draft.line,ui.graph.formula);
    ui.graph_draft.end = (DWORD)wcslen(ui.graph.formula);
    HICON icon = application_icon();
    int result = 1;
    if (start_worker() && load_catalog() && register_classes(icon)) {
        RECT desktop = work_area(NULL);
        int w = lower(dp(1130), width(desktop));
        int h = lower(dp(756), height(desktop));
        int x = desktop.left + (width(desktop)-w)/2;
        int y = desktop.top + (height(desktop)-h)/2;
        HWND window = CreateWindowExW(0,WINDOW_CLASS,MERIDIAN_TITLE,
                       WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,x,y,w,h,
                       NULL,NULL,instance,NULL);
        if (window) {
            ShowWindow(window,show);
            UpdateWindow(window);
            SetFocus(ui.input);
            result = message_loop();
            if (IsWindow(window)) DestroyWindow(window);
        }
    }
    if (result)
        MessageBoxW(NULL,L"Meridian could not start or continue this session.",
                    MERIDIAN_TITLE,MB_OK | MB_ICONERROR);
    stop_worker();
    for (int i = 0; i < ui.record_count; ++i) release_record(&ui.records[i]);
    unload_catalog();
    forget_plot_image();
    delete_fonts(ui.fonts);
    UnregisterClassW(PLOT_CLASS, instance);
    UnregisterClassW(LIST_CLASS, instance);
    UnregisterClassW(WINDOW_CLASS, instance);
    if (icon) DestroyIcon(icon);
    return result;
}
