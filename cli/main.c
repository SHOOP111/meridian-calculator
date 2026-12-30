/* One calculator session for all arguments or all lines read from stdin. */
#include "meridian.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <fcntl.h>
#include <io.h>
#include <wchar.h>
typedef wchar_t Argument;

static int console(FILE *stream)
{
    DWORD mode;
    int fd = _fileno(stream);
    return fd >= 0 && GetConsoleMode((HANDLE)_get_osfhandle(fd), &mode) != 0;
}

/* The console uses UTF-16. Files and pipes stay byte streams, including
   when one side of an interactive session is redirected. */
static int write_text(FILE *stream, const char *text)
{
    if (!console(stream)) return fputs(text, stream) >= 0;
    wchar_t part[2049];
    size_t left = strlen(text);
    while (left) {
        size_t bytes = left < 2048 ? left : 2048;
        while (bytes && ((unsigned char)text[bytes] & 0xc0) == 0x80) --bytes;
        if (!bytes) return 0;
        int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, (int)bytes, part, 2048);
        if (!n) return 0;
        part[n] = 0;
        if (fputws(part, stream) < 0) return 0;
        text += bytes;
        left -= bytes;
    }
    return 1;
}

static int utf8_line(const wchar_t *src, char *line)
{
    return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, src, -1,
                               line, MD_LINE_MAX + 1, NULL, NULL) != 0;
}

static void clear_screen(void)
{
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO info;
    if (!GetConsoleScreenBufferInfo(h, &info)) return;
    COORD start = {0, info.srWindow.Top};
    DWORD written, cells = (DWORD)info.dwSize.X * (info.srWindow.Bottom - info.srWindow.Top + 1);
    FillConsoleOutputCharacterW(h, L' ', cells, start, &written);
    FillConsoleOutputAttribute(h, info.wAttributes, cells, start, &written);
    SetConsoleCursorPosition(h, start);
}
#else
#include <unistd.h>
typedef char Argument;

static int write_text(FILE *stream, const char *text) { return fputs(text, stream) >= 0; }

static void clear_screen(void)
{
    const char *term = getenv("TERM");
    if (term && strcmp(term, "dumb")) write_text(stdout, "\033[2J\033[H");
}
#endif

enum Input { FINISHED, RECEIVED, INVALID, IO_ERROR };

/* Drain the entire record on errors. A long line must never execute its
   remaining bytes as a separate expression or command. */
static enum Input read_line(char *line, int wide, int first)
{
    size_t n = 0;
    int invalid = 0;
#ifdef _WIN32
    wchar_t input[MD_LINE_MAX + 2];
#endif
    for (;;) {
        int c;
#ifdef _WIN32
        if (wide) {
            wint_t wc = fgetwc(stdin);
            /* On Windows U+FFFF and WEOF have the same numeric value. */
            c = wc == WEOF && (feof(stdin) || ferror(stdin)) ? EOF : (int)wc;
        } else
#endif
            c = fgetc(stdin);
        if (c == EOF) {
            if (ferror(stdin)) return IO_ERROR;
            if (!n && !invalid) return FINISHED;
            break;
        }
        if (c == '\n') break;
        if (!c || n == MD_LINE_MAX + 1) { invalid = 1; continue; }
#ifdef _WIN32
        if (wide) {
            input[n++] = (wchar_t)c;
            continue;
        }
#endif
        line[n++] = (char)c;
        /* A batch file may start with a UTF-8 byte order mark. Remove
           it before counting the input limit, only at byte zero. */
        if (first && !wide && !invalid && n == 3 && !memcmp(line, "\xef\xbb\xbf", 3)) {
            first = 0;
            n = 0;
        }
    }
    if (invalid) return INVALID;
#ifdef _WIN32
    if (wide) {
        if (n && input[n-1] == L'\r') --n;
        if (n && input[n-1] == L'\r') return INVALID;
        input[n] = 0;
        return utf8_line(input, line) ? RECEIVED : INVALID;
    }
#endif
    if (n && line[n-1] == '\r') --n;
    if (n && line[n-1] == '\r') return INVALID;
    line[n] = 0;
    return n > MD_LINE_MAX ? INVALID : RECEIVED;
}

static int display(MdReply *reply, int interactive)
{
    if (reply->kind == MD_CLEAR && interactive) clear_screen();
    FILE *stream = reply->kind == MD_ERROR ? stderr : stdout;
    if (reply->kind == MD_ERROR) {
        char where[64] = "Error. ";
        if (reply->column) snprintf(where, sizeof(where), "Error at byte %zu. ", reply->column);
        if (!write_text(stream, where)) return 0;
    }
    const char *text = reply->text;
    if (!text && reply->kind == MD_ERROR) text = "Calculation failed.";
    if (text && *text) {
        if (!write_text(stream, text)) return 0;
        if (text[strlen(text)-1] != '\n' && !write_text(stream, "\n")) return 0;
    }
    return fflush(stream) == 0;
}

#ifdef _WIN32
int wmain(int argc, Argument **argv)
#else
int main(int argc, Argument **argv)
#endif
{
    int wide = 0;
#ifdef _WIN32
    wide = console(stdin);
    if ((argc == 1 && (_fileno(stdin) < 0 ||
                       _setmode(_fileno(stdin), wide ? _O_U16TEXT : _O_BINARY) == -1)) ||
        (console(stdout) && _setmode(_fileno(stdout), _O_U16TEXT) == -1) ||
        (console(stderr) && _setmode(_fileno(stderr), _O_U16TEXT) == -1)) return EXIT_FAILURE;
    int interactive = argc == 1 && wide && console(stdout);
#else
    int interactive = argc == 1 && isatty(STDIN_FILENO) && isatty(STDOUT_FILENO);
#endif
    MdSession *session = md_create();
    if (!session) {
        write_text(stderr, "Could not create a calculator session.\n");
        return EXIT_FAILURE;
    }
    int status = EXIT_SUCCESS;
    if (interactive) write_text(stdout, "Meridian " MD_VERSION "   :help   :quit\n");
    int arg = 1, first = 1;
    char line[MD_LINE_MAX + 2];
    for (;;) {
        const char *expr = line;
        enum Input input = RECEIVED;
        if (argc > 1) {
            if (arg == argc) break;
#ifdef _WIN32
            if (!utf8_line(argv[arg++], line)) input = INVALID;
#else
            expr = argv[arg++];
#endif
            if (input == RECEIVED && argc == 2 && !strcmp(expr, "--help")) expr = ":help";
        } else {
            if (interactive && (!write_text(stdout, "> ") || fflush(stdout))) {
                status = EXIT_FAILURE;
                break;
            }
            input = read_line(line, wide, first);
            first = 0;
        }
        if (input == FINISHED) break;
        if (input == IO_ERROR) {
            write_text(stderr, "Cannot read input.\n");
            status = EXIT_FAILURE;
            break;
        }
        if (input == INVALID) {
            write_text(stderr, "Use one UTF-8 line of at most 16384 bytes without NUL characters.\n");
            if (!interactive) status = EXIT_FAILURE;
            continue;
        }
        MdReply reply = md_run(session, expr);
        int ok = display(&reply, interactive);
        int stop = reply.kind == MD_QUIT;
        if (!ok || (reply.kind == MD_ERROR && !interactive)) status = EXIT_FAILURE;
        md_reply_free(&reply);
        if (stop || !ok) break;
    }
    md_destroy(session);
    return status;
}
