# Numeric CSV files

Use `:import` to load a table into one workspace variable. Use `:export`
to save a real matrix or vector to a new file. Both commands accept UTF-8
paths, including paths with spaces. Relative paths use the process's
working directory.

```text
:import readings ; "Hourly readings.csv" ; header
summary(col(readings,2))
fitline = linfit(col(readings,1),col(readings,2))
:export fitted.csv ; hcat(readings,polyval(fitline,col(readings,1)))
```

For a two-column input file with a header like the following, the exported
table has the original two columns and a third column containing the fitted
values.

```csv
"Elapsed time, hours","Reading"
0,5.2
1,6.75
2,8.1
3,9.9
```

## Import

```text
:import samples ; samples.csv
:import samples ; "measurements/April data.csv" ; header
```

The first form reads every record as numbers. The second discards the first
record as a header while using it to establish the column count. Header text
never becomes a variable or part of an expression. Use a valid variable
name. The import replaces a previous definition with that name after the
whole file has been read and accepted.

* A comma separates fields. Use a dot for the decimal point. Optional
  signs, decimal fractions and scientific notation are accepted, including
  `-3`, `.25`, `4.` and `6.02e+23`.
* Fields may be quoted with double quotes. Double a quote inside a quoted
  header label. A quoted header may contain commas and line breaks.
  Spaces and tabs around a numeric field or its contents are ignored.
* Each data field must contain one finite decimal number. Empty cells,
  blank data rows, formulas, arithmetic expressions, unit labels,
  thousands separators and non-finite numbers cause an error. A nonzero
  value too small to represent also causes an error.
* Every record must have the same width, including the optional header.
  Error positions count records and fields starting at 1, including the
  header. A line break inside a quoted label continues the same record.
* Use UTF-8 text with LF, CRLF or CR line endings. Meridian checks the
  encoding of the optional header too. A byte order mark at the beginning
  and a single final line ending are optional. The file size limit is
  8 MiB. A numeric literal may contain at most 512 bytes.

The imported matrix must contain 1 through 65,536 data cells. A single
record becomes a row vector, and a file with one number per record becomes
a column vector. A single number in a file produces a one-cell matrix.
Use `at(samples,1)` to read the first entry as a scalar.

## Export

```text
:export coordinates.csv ; [1,2;3,4]
:export probabilities.csv ; normcdf(linspace(-3,3,61))
```

The expression must yield a dimensionless matrix or vector containing
finite real entries. A one-cell matrix such as `[pi]` can hold a scalar
for export. Rows and columns keep their orientation. Output has no header
and uses comma-separated decimal numbers, a dot decimal point, CRLF line
endings and enough significant digits for a double-precision round trip.
Session precision and display format have no effect on the file.

Meridian evaluates and encodes the entire result before creating the
destination. **An existing file is never overwritten.** A device error
during writing can leave a partial new file and produces a diagnostic.

For either command, enclose a path containing semicolons or unmatched
brackets in double quotes. In `:export "April; run 2.csv" ; [1,2;3,4]`,
Meridian treats the first semicolon as part of the filename, the second
as the argument separator and the third as a matrix row separator.

For more analysis options see [Statistics, probability and finance](stats.md)
and [Matrices, vectors and Fourier transforms](linear.md).
