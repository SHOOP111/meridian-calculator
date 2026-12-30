# Meridian

Meridian is a C17 scientific calculator with a terminal interface, a native
Windows application and an embeddable library. All three use the same
expression language and workspace.

Enter these lines in order to compute a speed and convert the result.

```text
distance = 12[km]
speed(d,t) = d / t
speed(distance, 45[min]) -> km/h
ans -> m/s
```

The third line gives `16[km/h]`. The fourth converts that value to metres per
second. Use `:help` to see the commands, `:examples` for more calculations
and `:help sin` or `:help :plot` for a specific topic.

## Windows download

Open the [Windows builds](https://github.com/SHOOP111/meridian-calculator/actions/workflows/windows.yml)
on GitHub and choose a successful run on `main`. Under **Artifacts**, download
**Meridian-Windows-x64** and extract the archive. Open `meridian-studio.exe`
for the desktop calculator or run `meridian.exe` in a terminal. The archive
also contains SHA-256 checksums for both files.

GitHub Actions builds both executables on a hosted Windows runner for each
push to `main`. The workflow also supports pull requests and manual runs.

## Build

Use CMake 3.21 or newer and a C17 toolchain with native C complex arithmetic,
`<complex.h>`, the standard math library and UTF-8 source support. Use GCC
or Clang with a suitable C library on POSIX systems. On Windows, use a
MinGW-w64 toolchain with a recent runtime such as UCRT. The Microsoft C
compiler lacks the native complex operators used by the engine.

With Ninja and the selected compiler on your path, the build commands are

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

| CMake target | Output | Configuration |
| --- | --- | --- |
| `meridian` | Static library and public [C header](include/meridian.h) | Always built |
| `meridian-cli` | `meridian` or `meridian.exe` | Disable with `-DMERIDIAN_BUILD_CLI=OFF` |
| `meridian-studio` | `meridian-studio.exe` | Windows only. Disable with `-DMERIDIAN_BUILD_STUDIO=OFF` |

Keep IEEE floating-point semantics enabled. The engine uses finite-value
checks, signed zero and NaN gaps in sampled data. Some calculations gain
precision on platforms where `long double` is wider than `double`.

## Terminal and Studio

Run `./build/meridian` for the calculator prompt. Each command-line
argument is a complete input line, and all arguments share one session.
Quote expressions so the shell passes their operators through.

```sh
./build/meridian --help
./build/meridian "radius = 2[cm]" "pi*radius^2 -> mm^2"
./build/meridian "A = [2,1;1,3]" "linsolve(A, [5;6])"
./build/meridian ":exact -r 1/28"
```

With no arguments, redirected standard input accepts one calculation per
line. See [the example session](examples/session.txt). On a POSIX shell use
`./build/meridian < examples/session.txt`. In PowerShell use
`Get-Content -Encoding UTF8 examples/session.txt | ./build/meridian.exe`.
Files and pipes use UTF-8. A leading UTF-8 byte order mark is optional on
standard input. Windows console input and output use Unicode.

Batch mode writes results to standard output and diagnostics to standard
error. It continues after a rejected line and exits with a failure status
if any line failed. Use `:quit` to stop early.

On Windows, launch `build/meridian-studio.exe` for the graphical calculator.
Press **F1** to search the library, **F3** to graph a function of `x` and
**F4** to browse the tape. The [Studio guide](docs/studio.md) covers
keyboard shortcuts, plotting and editing while a calculation runs.

## Expressions

| Input | Meaning |
| --- | --- |
| `2^3^2` | Powers group from the right. `**` also denotes a power. |
| `2pi`, `3(4+5)` | Implicit multiplication has the same priority as multiplication and division. |
| `(3+4i) / (1-i)` | Complex arithmetic with the imaginary unit `i` |
| `if(x == 0, 1, sin(x)/x)` | Evaluate only the selected branch for a defined `x` |
| `[1,2;3,4]` | Matrix with two rows and two columns |
| `f(t) = exp(-t^2)` | Define a function of one parameter |
| `integrate(f(x), x, -1, 1)` | Evaluate a definite integral using a temporary binding for `x` |
| `:diff x^2*sin(x)` | Differentiate symbolically |

Names are case-sensitive. Use up to 63 ASCII letters, digits and underscores,
starting with a letter or underscore. Built-in functions, constants, logical
keywords and `ans` are reserved for global names. A name followed by
parentheses denotes a call. Write `x*(x+1)` to multiply a variable by
a parenthesized expression.

Numeric expressions and assignments update `ans`. Definitions store a parsed
formula and look up global variables when called. A function sees its own
parameters and the workspace. Pass a local plotting or integration variable
to the function explicitly. Ordinary numeric values use double precision.
Use `:exact` for exact rational arithmetic in its own expression language.

## Commands and workspace

| Task | Commands |
| --- | --- |
| Browse the catalog | `:functions probability`, `:constants`, `:units km/h` |
| Inspect values | `:vars`, `:help name`, `:full`, `:full expression` |
| Change the workspace | `:del name`, `:reset`, `:undo`, `:redo` |
| Recall inputs or clear the display | `:history 10`, `:clear` |
| Inspect or change settings | `:settings`, `:angle deg`, `:precision 15`, `:format eng`, `:seed 42` |
| Save and restore | `:save session.mdw`, `:save! session.mdw`, `:load session.mdw` |

The defaults are radians, automatic formatting and 12 significant digits.
Angle modes are `rad`, `deg`, `grad` and `turn`. Formats are `auto`, `fixed`,
`sci` and `eng`. Precision runs from 1 to 17 and counts decimal places in
fixed mode. Query a setting by omitting its argument.

Each successful workspace change creates an undo point. You can undo up to
32 changes. A new change after undo discards the redo branch. Variables,
functions, `ans`, settings and the random stream move together. A failed
calculation leaves that state intact. The last 256 submitted nonblank lines
that passed input validation remain in history, including calculation
errors. Undo and clearing the display leave history intact.

Workspace files contain the current state. History, undo snapshots and
Studio’s tape stay in memory. Loading validates the whole file before
replacing the workspace and can be undone. File writes themselves cannot
be undone. Use double quotes around paths containing separators such as
semicolons. Backslashes in a path are literal.

`:save`, CSV exports and image exports require a new filename. A failed
write can leave a partial new file. Use `:save!` to replace a regular
workspace file. It stages a sibling file, so the directory must be writable.
Replacement can change file identity and metadata.

## Embedding the engine

Link your target to the `meridian` library and include `meridian.h`.
Use one session sequentially. Separate sessions have independent state.

```c
#include <meridian.h>
#include <stdio.h>

int main(void)
{
    MdSession *session = md_create();
    if (!session) return 1;
    MdReply reply = md_run(session, "sqrt(9[cm^2]) -> cm");
    int failed = reply.kind == MD_ERROR;
    if (reply.text)
        fprintf(failed ? stderr : stdout, "%s\n", reply.text);
    md_reply_free(&reply);
    md_destroy(session);
    return failed;
}
```

- Pass one NUL-terminated UTF-8 line to `md_run`. A trailing line ending is
  optional. Reply text belongs to the caller and may be null. Release every
  reply with `md_reply_free`. A nonzero `column` is a one-based byte position
  in the original UTF-8 line.
- Handle `MD_RESULT`, `MD_INFO`, `MD_ERROR` and `MD_EMPTY` as appropriate.
  `MD_CLEAR` and `MD_QUIT` request actions from the host. The session stays
  alive until `md_destroy`.
- Compare `md_revision` before and after a call to detect commits, undo and
  redo. Read settings with `md_angle`, `md_format` and `md_precision`.
  Catalog strings from `md_function` have static lifetime. History lines
  from `md_history_line` are borrowed, oldest first. Copy them before the
  next `md_run` if you need to keep them.
- `md_sample` evaluates a real expression at caller-supplied coordinates
  without changing the session. Missing points become `NAN`. An entirely
  missing interval fails unless you use `md_sample_range` for refinement.
  Both calls report structural and resource errors through the return value
  and optional diagnostic buffer.

## Limits

| Resource | Limit |
| --- | --- |
| Input line | 16,384 UTF-8 bytes excluding the line ending |
| Parsed expression | 8,192 nodes and up to 128 nested operations |
| Workspace | 160 names plus `ans`, with a 16 MiB budget for matrix data and stored definitions |
| User function | 32 parameters and up to 64 nested user calls |
| Matrix | 65,536 cells |
| Sampling API | 1 to 65,536 coordinates per call |
| Evaluation scratch arena | 64 MiB |
| Reply text | 8 MiB |

The evaluator also counts computational work. A large or nested calculation
can reach this budget before the size limits. The specialized guides explain
their own numerical assumptions and limits.

## Guides

| Topic | Reference |
| --- | --- |
| Numbers and quantities | [Exact arithmetic](docs/exact.md) · [Units](docs/units.md) · [Programmer tools](docs/programmer.md) |
| Mathematics | [Numerical calculus](docs/numerics.md) · [Symbolic calculus](docs/symbolic.md) · [Linear algebra and signals](docs/linear.md) |
| Data and measurement | [Statistics and finance](docs/stats.md) · [Measurement uncertainty](docs/uncertainty.md) · [CSV](docs/csv.md) |
| Visualization | [Terminal and SVG graphs](docs/graph.md) · [Domain coloring](docs/domain.md) · [Windows Studio](docs/studio.md) |
