#include "engine.h"

#include <float.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* Keep UTF-8 aliases usable with any compiler source character set. */
#define DEGREE   "\xC2\xB0"
#define DELTA    "\xCE\x94"
#define MICRO    "\xC2\xB5"
#define GREEK_MU "\xCE\xBC"
#define OMEGA    "\xCE\xA9"
#define ANGSTROM "\xC3\x85"
#define PERMILLE "\xE2\x80\xB0"

#define COUNT(a) (sizeof(a) / sizeof((a)[0]))
#define UNIT_DEPTH 16

typedef enum {
    U_RATIO, U_LENGTH, U_MASS, U_TIME, U_CURRENT, U_TEMPERATURE, U_AMOUNT,
    U_INTENSITY, U_ANGLE, U_DATA, U_AREA, U_VOLUME, U_SPEED, U_ACCELERATION,
    U_FREQUENCY, U_SPIN, U_SOLID_ANGLE, U_FORCE, U_PRESSURE, U_ENERGY, U_POWER,
    U_CHARGE, U_VOLTAGE, U_RESISTANCE, U_CONDUCTANCE, U_CAPACITANCE,
    U_INDUCTANCE, U_FLUX, U_FIELD, U_LIGHT, U_ILLUMINANCE, U_DOSE, U_CATALYSIS,
    U_VISCOSITY, U_DIFFUSIVITY, U_CONCENTRATION, U_FLOW, U_BITRATE
} Quantity;

typedef struct {
    const char *name, *coherent;
    int8_t dim[9];  /* m, kg, s, A, K, mol, cd, rad, bit */
} Kind;

/* Arithmetic uses one coherent spelling for each common dimension vector.
   An explicit conversion can still choose any unit with the same vector. */
static const Kind kinds[] = {
    [U_RATIO]         = {"ratio",                "",         {0}},
    [U_LENGTH]        = {"length",               "m",        {1}},
    [U_MASS]          = {"mass",                 "kg",       {0, 1}},
    [U_TIME]          = {"time",                 "s",        {0, 0, 1}},
    [U_CURRENT]       = {"current",              "A",        {0, 0, 0, 1}},
    [U_TEMPERATURE]   = {"temperature",          "K",        {0, 0, 0, 0, 1}},
    [U_AMOUNT]        = {"amount",               "mol",      {0, 0, 0, 0, 0, 1}},
    [U_INTENSITY]     = {"luminous intensity",   "cd",       {0, 0, 0, 0, 0, 0, 1}},
    [U_ANGLE]         = {"angle",                "rad",      {0, 0, 0, 0, 0, 0, 0, 1}},
    [U_DATA]          = {"data",                 "bit",      {0, 0, 0, 0, 0, 0, 0, 0, 1}},
    [U_AREA]          = {"area",                 "m^2",      {2}},
    [U_VOLUME]        = {"volume",               "m^3",      {3}},
    [U_SPEED]         = {"speed",                "m/s",      {1, 0, -1}},
    [U_ACCELERATION]  = {"acceleration",         "m/s^2",    {1, 0, -2}},
    [U_FREQUENCY]     = {"frequency / activity", "Hz",       {0, 0, -1}},
    [U_SPIN]          = {"angular speed",        "rad/s",    {0, 0, -1, 0, 0, 0, 0, 1}},
    [U_SOLID_ANGLE]   = {"solid angle",          "sr",       {0, 0, 0, 0, 0, 0, 0, 2}},
    [U_FORCE]         = {"force",                "N",        {1, 1, -2}},
    [U_PRESSURE]      = {"pressure",             "Pa",       {-1, 1, -2}},
    [U_ENERGY]        = {"energy",               "J",        {2, 1, -2}},
    [U_POWER]         = {"power",                "W",        {2, 1, -3}},
    [U_CHARGE]        = {"charge",               "C",        {0, 0, 1, 1}},
    [U_VOLTAGE]       = {"voltage",              "V",        {2, 1, -3, -1}},
    [U_RESISTANCE]    = {"resistance",           "ohm",      {2, 1, -3, -2}},
    [U_CONDUCTANCE]   = {"conductance",          "S",        {-2, -1, 3, 2}},
    [U_CAPACITANCE]   = {"capacitance",          "F",        {-2, -1, 4, 2}},
    [U_INDUCTANCE]    = {"inductance",           "H",        {2, 1, -2, -2}},
    [U_FLUX]          = {"magnetic flux",        "Wb",       {2, 1, -2, -1}},
    [U_FIELD]         = {"flux density",         "T",        {0, 1, -2, -1}},
    [U_LIGHT]         = {"luminous flux",        "lm",       {0, 0, 0, 0, 0, 0, 1, 2}},
    [U_ILLUMINANCE]   = {"illuminance",          "lx",       {-2, 0, 0, 0, 0, 0, 1, 2}},
    [U_DOSE]          = {"dose",                 "m^2/s^2",  {2, 0, -2}},
    [U_CATALYSIS]     = {"catalytic activity",   "kat",      {0, 0, -1, 0, 0, 1}},
    [U_VISCOSITY]     = {"dynamic viscosity",    "Pa*s",     {-1, 1, -1}},
    [U_DIFFUSIVITY]   = {"kinematic viscosity",  "m^2/s",    {2, 0, -1}},
    [U_CONCENTRATION] = {"concentration",        "mol/m^3",  {-3, 0, 0, 0, 0, 1}},
    [U_FLOW]          = {"volume flow",          "m^3/s",    {3, 0, -1}},
    [U_BITRATE]       = {"data rate",            "bit/s",    {0, 0, -1, 0, 0, 0, 0, 0, 1}}
};

enum { SI = 1, DATA = 2 };

typedef struct {
    const char *symbol, *word;
    double scale;
    int family;
} Prefix;

/* Try longer symbols first. Uppercase K for kilo is limited to data. */
static const Prefix prefixes[] = {
    {"Ki", "kibi", 0x1p10, DATA}, {"Mi", "mebi", 0x1p20, DATA},
    {"Gi", "gibi", 0x1p30, DATA}, {"Ti", "tebi", 0x1p40, DATA},
    {"Pi", "pebi", 0x1p50, DATA}, {"Ei", "exbi", 0x1p60, DATA},
    {"Zi", "zebi", 0x1p70, DATA}, {"Yi", "yobi", 0x1p80, DATA},
    {"K", "", 1e3, DATA},
    {"da", "deca", 1e1, SI}, {"", "deka", 1e1, SI},
    {"Q", "quetta", 1e30, SI}, {"R", "ronna", 1e27, SI},
    {"Y", "yotta", 1e24, SI}, {"Z", "zetta", 1e21, SI},
    {"E", "exa", 1e18, SI}, {"P", "peta", 1e15, SI},
    {"T", "tera", 1e12, SI}, {"G", "giga", 1e9, SI},
    {"M", "mega", 1e6, SI}, {"k", "kilo", 1e3, SI},
    {"h", "hecto", 1e2, SI}, {"d", "deci", 1e-1, SI},
    {"c", "centi", 1e-2, SI}, {"m", "milli", 1e-3, SI},
    {"u", "micro", 1e-6, SI}, {MICRO, "", 1e-6, SI},
    {GREEK_MU, "", 1e-6, SI}, {"n", "nano", 1e-9, SI},
    {"p", "pico", 1e-12, SI}, {"f", "femto", 1e-15, SI},
    {"a", "atto", 1e-18, SI}, {"z", "zepto", 1e-21, SI},
    {"y", "yocto", 1e-24, SI}, {"r", "ronto", 1e-27, SI},
    {"q", "quecto", 1e-30, SI}
};

typedef struct {
    Quantity kind;
    const char *symbol, *aliases, *words;
    double scale, offset;
    int prefixes;
} UnitDef;

#define INCH 0.0254
#define FOOT 0.3048
#define POUND 0.45359237
#define GRAVITY 9.80665
#define POUND_FORCE (POUND * GRAVITY)
#define US_GALLON 0.003785411784
#define IMP_GALLON 0.00454609
#define JULIAN_YEAR 31557600.0
#define AU_METRES 149597870700.0
#define LIGHT_SPEED 299792458.0
#define BTU_IT 1055.05585262

/* Symbols and aliases are case-sensitive. Word forms use ASCII case folding.
   Each factor maps to the coherent unit in kinds, before adding the offset. */
static const UnitDef units[] = {
    {U_RATIO, "1", "", "one unity", 1, 0, 0},
    {U_RATIO, "%", "pct", "percent", 1e-2, 0, 0},
    {U_RATIO, "permille", PERMILLE, "permille", 1e-3, 0, 0},
    {U_RATIO, "bp", "", "basispoint basispoints", 1e-4, 0, 0},
    {U_RATIO, "ppm", "", "partspermillion", 1e-6, 0, 0},
    {U_RATIO, "ppb", "", "partsperbillion", 1e-9, 0, 0},
    {U_RATIO, "ppt", "", "partspertrillion", 1e-12, 0, 0},

    {U_LENGTH, "m", "", "meter meters metre metres", 1, 0, SI},
    {U_LENGTH, "in", "", "inch inches", INCH, 0, 0},
    {U_LENGTH, "ft", "", "foot feet", FOOT, 0, 0},
    {U_LENGTH, "yd", "", "yard yards", 0.9144, 0, 0},
    {U_LENGTH, "mi", "", "mile miles", 1609.344, 0, 0},
    {U_LENGTH, "nmi", "NM", "nauticalmile nauticalmiles", 1852, 0, 0},
    {U_LENGTH, "mil", "thou", "mils", INCH / 1000, 0, 0},
    {U_LENGTH, "point", "ptDTP", "points", INCH / 72, 0, 0},
    {U_LENGTH, "ftUS", "usft", "surveyfoot surveyfeet", 1200.0 / 3937, 0, 0},
    {U_LENGTH, "fathom", "ftm", "fathoms", 6 * FOOT, 0, 0},
    {U_LENGTH, "fur", "", "furlong furlongs", 201.168, 0, 0},
    {U_LENGTH, "ch", "", "chain chains", 20.1168, 0, 0},
    {U_LENGTH, "rd", "", "rod rods", 5.0292, 0, 0},
    {U_LENGTH, "au", "AU", "astronomicalunit astronomicalunits", AU_METRES, 0, 0},
    {U_LENGTH, "ly", "", "lightyear lightyears", LIGHT_SPEED * JULIAN_YEAR, 0, SI},
    {U_LENGTH, "pc", "", "parsec parsecs", AU_METRES * 648000 / MD_PI, 0, SI},
    {U_LENGTH, "angstrom", ANGSTROM " \xE2\x84\xAB", "angstrom angstroms", 1e-10, 0, 0},
    {U_LENGTH, "micron", "", "microns", 1e-6, 0, 0},
    {U_LENGTH, "a0", "", "bohr", 5.29177210544e-11, 0, 0},

    {U_AREA, "are", "a", "ares", 100, 0, 0},
    {U_AREA, "ha", "", "hectare hectares", 1e4, 0, 0},
    {U_AREA, "acre", "ac", "acres", 43560 * FOOT * FOOT, 0, 0},
    {U_AREA, "sqft", "", "squarefoot squarefeet", FOOT * FOOT, 0, 0},
    {U_AREA, "sqin", "", "squareinch squareinches", INCH * INCH, 0, 0},
    {U_AREA, "barn", "", "barn barns", 1e-28, 0, SI},

    {U_VOLUME, "L", "l", "liter liters litre litres", 1e-3, 0, SI},
    {U_VOLUME, "cc", "", "cubiccentimeter cubiccentimeters cubiccentimetre cubiccentimetres", 1e-6, 0, 0},
    {U_VOLUME, "cuft", "", "cubicfoot cubicfeet", FOOT * FOOT * FOOT, 0, 0},
    {U_VOLUME, "gal", "galUS usgal", "gallon gallons", US_GALLON, 0, 0},
    {U_VOLUME, "qt", "qtUS", "quart quarts", US_GALLON / 4, 0, 0},
    {U_VOLUME, "pt", "ptUS", "pint pints", US_GALLON / 8, 0, 0},
    {U_VOLUME, "cup", "cupUS", "cups", US_GALLON / 16, 0, 0},
    {U_VOLUME, "floz", "fl_oz flozUS", "fluidounce fluidounces", US_GALLON / 128, 0, 0},
    {U_VOLUME, "tbsp", "", "tablespoon tablespoons", US_GALLON / 256, 0, 0},
    {U_VOLUME, "tsp", "", "teaspoon teaspoons", US_GALLON / 768, 0, 0},
    {U_VOLUME, "bbl", "", "barrel barrels", US_GALLON * 42, 0, 0},
    {U_VOLUME, "galUK", "impgal UKgal", "imperialgallon imperialgallons", IMP_GALLON, 0, 0},
    {U_VOLUME, "qtUK", "impqt", "imperialquart imperialquarts", IMP_GALLON / 4, 0, 0},
    {U_VOLUME, "ptUK", "imppt", "imperialpint imperialpints", IMP_GALLON / 8, 0, 0},
    {U_VOLUME, "flozUK", "impfloz", "imperialfluidounce imperialfluidounces", IMP_GALLON / 160, 0, 0},
    {U_VOLUME, "cupMetric", "", "metriccup metriccups", 250e-6, 0, 0},
    {U_VOLUME, "tbspMetric", "", "metrictablespoon metrictablespoons", 15e-6, 0, 0},
    {U_VOLUME, "tspMetric", "", "metricteaspoon metricteaspoons", 5e-6, 0, 0},

    {U_MASS, "kg", "", "kilogram kilograms", 1, 0, 0},
    {U_MASS, "g", "", "gram grams gramme grammes", 1e-3, 0, SI},
    {U_MASS, "t", "", "tonne tonnes metricton metrictons", 1e3, 0, SI},
    {U_MASS, "lb", "lbs", "pound pounds", POUND, 0, 0},
    {U_MASS, "oz", "", "ounce ounces", POUND / 16, 0, 0},
    {U_MASS, "st", "", "stone stones", 14 * POUND, 0, 0},
    {U_MASS, "gr", "", "grain grains", POUND / 7000, 0, 0},
    {U_MASS, "ozt", "", "troyounce troyounces", 480 * POUND / 7000, 0, 0},
    {U_MASS, "ton", "tonUS", "tons shortton shorttons", 2000 * POUND, 0, 0},
    {U_MASS, "longton", "tonUK", "longtons", 2240 * POUND, 0, 0},
    {U_MASS, "slug", "", "slugs", POUND_FORCE / FOOT, 0, 0},
    {U_MASS, "ct", "", "carat carats", 2e-4, 0, 0},
    {U_MASS, "Da", "u amu", "dalton daltons", 1.66053906892e-27, 0, SI},

    {U_TIME, "s", "sec secs", "second seconds", 1, 0, SI},
    {U_TIME, "min", "mins", "minute minutes", 60, 0, 0},
    {U_TIME, "h", "hr hrs", "hour hours", 3600, 0, 0},
    {U_TIME, "d", "", "day days", 86400, 0, 0},
    {U_TIME, "wk", "wks", "week weeks", 604800, 0, 0},
    {U_TIME, "fortnight", "", "fortnights", 1209600, 0, 0},
    {U_TIME, "yr", "yrs", "year years julianyear julianyears", JULIAN_YEAR, 0, SI},

    {U_CURRENT, "A", "", "amp amps ampere amperes", 1, 0, SI},
    {U_TEMPERATURE, "K", "", "kelvin kelvins", 1, 0, SI},
    {U_TEMPERATURE, "degC", DEGREE "C \xE2\x84\x83", "celsius centigrade", 1, 273.15, 0},
    {U_TEMPERATURE, "degF", DEGREE "F \xE2\x84\x89", "fahrenheit",
        5.0 / 9, 273.15 - 32 * (5.0 / 9), 0},
    {U_TEMPERATURE, "degR", DEGREE "R", "rankine", 5.0 / 9, 0, 0},
    {U_TEMPERATURE, "deltaC", DELTA DEGREE "C deltaK", "deltacelsius", 1, 0, 0},
    {U_TEMPERATURE, "deltaF", DELTA DEGREE "F", "deltafahrenheit", 5.0 / 9, 0, 0},
    {U_AMOUNT, "mol", "", "mole moles", 1, 0, SI},
    {U_AMOUNT, "entity", "", "entities particle particles", 1 / 6.02214076e23, 0, 0},
    {U_INTENSITY, "cd", "", "candela candelas", 1, 0, SI},

    {U_ANGLE, "rad", "", "radian radians", 1, 0, SI},
    {U_ANGLE, "deg", DEGREE, "degree degrees", MD_PI / 180, 0, SI},
    {U_ANGLE, "turn", "rev", "turns revolution revolutions", 2 * MD_PI, 0, 0},
    {U_ANGLE, "grad", "gon", "gradian gradians", MD_PI / 200, 0, 0},
    {U_ANGLE, "arcmin", "\xE2\x80\xB2", "arcminute arcminutes", MD_PI / 10800, 0, 0},
    {U_ANGLE, "arcsec", "\xE2\x80\xB3", "arcsecond arcseconds", MD_PI / 648000, 0, SI},
    {U_ANGLE, "mas", "", "milliarcsecond milliarcseconds", MD_PI / 648000000, 0, 0},
    {U_SOLID_ANGLE, "sr", "", "steradian steradians", 1, 0, SI},
    {U_SPIN, "rpm", "", "revolutionsperminute", 2 * MD_PI / 60, 0, 0},
    {U_SPIN, "rps", "", "revolutionspersecond", 2 * MD_PI, 0, 0},
    {U_FREQUENCY, "Hz", "", "hertz", 1, 0, SI},
    {U_FREQUENCY, "Bq", "", "becquerel becquerels", 1, 0, SI},
    {U_FREQUENCY, "Ci", "", "curie curies", 3.7e10, 0, SI},

    {U_SPEED, "mps", "", "meterspersecond metrespersecond", 1, 0, 0},
    {U_SPEED, "kph", "kmh", "kilometersperhour kilometresperhour", 1000.0 / 3600, 0, 0},
    {U_SPEED, "mph", "", "milesperhour", 1609.344 / 3600, 0, 0},
    {U_SPEED, "fps", "", "feetpersecond", FOOT, 0, 0},
    {U_SPEED, "kn", "", "knot knots", 1852.0 / 3600, 0, 0},
    {U_SPEED, "c0", "", "lightspeed", LIGHT_SPEED, 0, 0},
    {U_ACCELERATION, "g0", "g_0", "gravity gee", GRAVITY, 0, 0},
    {U_ACCELERATION, "Gal", "", "galileo", 0.01, 0, SI},
    {U_FORCE, "N", "", "newton newtons", 1, 0, SI},
    {U_FORCE, "dyn", "", "dyne dynes", 1e-5, 0, SI},
    {U_FORCE, "lbf", "", "poundforce", POUND_FORCE, 0, 0},
    {U_FORCE, "kip", "", "kilopoundforce", 1000 * POUND_FORCE, 0, 0},
    {U_FORCE, "ozf", "", "ounceforce", POUND_FORCE / 16, 0, 0},
    {U_FORCE, "kgf", "kp", "kilogramforce", GRAVITY, 0, 0},
    {U_FORCE, "gf", "", "gramforce", GRAVITY / 1000, 0, 0},

    {U_PRESSURE, "Pa", "", "pascal pascals", 1, 0, SI},
    {U_PRESSURE, "bar", "", "bars", 1e5, 0, SI},
    {U_PRESSURE, "atm", "", "atmosphere atmospheres", 101325, 0, 0},
    {U_PRESSURE, "Torr", "torr", "", 101325.0 / 760, 0, SI},
    {U_PRESSURE, "mmHg", "", "millimetersofmercury millimetresofmercury", 133.322387415, 0, 0},
    {U_PRESSURE, "inHg", "", "inchesofmercury", 133.322387415 * 25.4, 0, 0},
    {U_PRESSURE, "mmH2O", "", "millimetersofwater millimetresofwater", GRAVITY, 0, 0},
    {U_PRESSURE, "cmH2O", "", "centimetersofwater centimetresofwater", GRAVITY * 10, 0, 0},
    {U_PRESSURE, "inH2O", "", "inchesofwater", GRAVITY * 25.4, 0, 0},
    {U_PRESSURE, "psi", "", "poundspersquareinch", POUND_FORCE / (INCH * INCH), 0, SI},
    {U_PRESSURE, "ksi", "", "kilopoundspersquareinch", 1000 * POUND_FORCE / (INCH * INCH), 0, 0},
    {U_PRESSURE, "psf", "", "poundspersquarefoot", POUND_FORCE / (FOOT * FOOT), 0, 0},

    {U_ENERGY, "J", "", "joule joules", 1, 0, SI},
    {U_ENERGY, "Wh", "", "watthour watthours", 3600, 0, SI},
    {U_ENERGY, "eV", "", "electronvolt electronvolts", 1.602176634e-19, 0, SI},
    {U_ENERGY, "erg", "", "ergs", 1e-7, 0, SI},
    {U_ENERGY, "cal", "", "calorie calories", 4.184, 0, SI},
    {U_ENERGY, "Cal", "", "foodcalorie foodcalories", 4184, 0, 0},
    {U_ENERGY, "BTU", "Btu btu", "britishthermalunit", BTU_IT, 0, 0},
    {U_ENERGY, "therm", "", "therms", 100000 * BTU_IT, 0, 0},
    {U_ENERGY, "ftlbf", "ft_lbf", "footpound", FOOT * POUND_FORCE, 0, 0},
    {U_ENERGY, "Eh", "", "hartree hartrees", 4.3597447222060e-18, 0, 0},
    {U_POWER, "W", "", "watt watts", 1, 0, SI},
    {U_POWER, "hp", "", "horsepower", 550 * FOOT * POUND_FORCE, 0, 0},
    {U_POWER, "PS", "", "metrichorsepower", 75 * GRAVITY, 0, 0},
    {U_POWER, "TR", "", "tonofrefrigeration", 12000 * BTU_IT / 3600, 0, 0},

    {U_CHARGE, "C", "", "coulomb coulombs", 1, 0, SI},
    {U_CHARGE, "Ah", "", "amperehour amperehours", 3600, 0, SI},
    {U_VOLTAGE, "V", "", "volt volts", 1, 0, SI},
    {U_RESISTANCE, "ohm", "Ohm " OMEGA " \xE2\x84\xA6", "ohm ohms", 1, 0, SI},
    {U_CONDUCTANCE, "S", "", "siemens", 1, 0, SI},
    {U_CAPACITANCE, "F", "", "farad farads", 1, 0, SI},
    {U_INDUCTANCE, "H", "", "henry henries", 1, 0, SI},
    {U_FLUX, "Wb", "", "weber webers", 1, 0, SI},
    {U_FLUX, "Mx", "", "maxwell maxwells", 1e-8, 0, SI},
    {U_FIELD, "T", "", "tesla teslas", 1, 0, SI},
    {U_FIELD, "G", "", "gauss", 1e-4, 0, SI},
    {U_LIGHT, "lm", "", "lumen lumens", 1, 0, SI},
    {U_ILLUMINANCE, "lx", "", "lux", 1, 0, SI},
    {U_ILLUMINANCE, "fc", "", "footcandle footcandles", 1 / (FOOT * FOOT), 0, 0},
    {U_DOSE, "Gy", "", "gray grays", 1, 0, SI},
    {U_DOSE, "Sv", "", "sievert sieverts", 1, 0, SI},
    {U_DOSE, "rem", "", "rems", 0.01, 0, SI},
    {U_CATALYSIS, "kat", "", "katal katals", 1, 0, SI},
    {U_CATALYSIS, "U", "", "enzymeunit", 1e-6 / 60, 0, SI},
    {U_VISCOSITY, "P", "", "poise", 0.1, 0, SI},
    {U_DIFFUSIVITY, "St", "", "stokes", 1e-4, 0, SI},
    {U_CONCENTRATION, "M", "", "molar", 1000, 0, SI},
    {U_FLOW, "cfm", "", "cubicfeetperminute", FOOT * FOOT * FOOT / 60, 0, 0},
    {U_FLOW, "gpm", "", "gallonsperminute", US_GALLON / 60, 0, 0},

    {U_DATA, "bit", "b", "bit bits", 1, 0, SI | DATA},
    {U_DATA, "B", "byte", "byte bytes", 8, 0, SI | DATA},
    {U_DATA, "nibble", "", "nibbles", 4, 0, 0},
    {U_BITRATE, "bps", "", "bitspersecond", 1, 0, SI | DATA},
    {U_BITRATE, "Bps", "", "bytespersecond", 8, 0, SI | DATA}
};

static int unit_error(char *err, size_t cap, const char *format, ...)
{
    if (err && cap) {
        va_list args;
        va_start(args, format);
        vsnprintf(err, cap, format, args);
        va_end(args);
    }
    return 0;
}

MdUnit md_unit_one(void)
{
    MdUnit scalar = { .scale = 1 };
    return scalar;
}

/* Use the same inverse conversion for formatting and value(). A round trip
   through kelvins can leave a few ulps at the zero of an affine scale. */
MdNum md_unit_display(MdNum z, const MdUnit *unit)
{
    double real = creal(z) - unit->offset;
    if (unit->offset && fabs(real) <= 2 * DBL_EPSILON * fabs(unit->offset))
        real = 0;
    return real / unit->scale + I * (cimag(z) / unit->scale);
}

int md_unit_same(const MdUnit *a, const MdUnit *b)
{
    return a && b && memcmp(a->dim, b->dim, sizeof(a->dim)) == 0;
}

int md_unit_plain(const MdUnit *a)
{
    return a && memcmp(a->dim, kinds[U_RATIO].dim, sizeof(a->dim)) == 0;
}

/* The parser and value arithmetic share exponent arithmetic. Only the
   parser also needs to accumulate the scale of a compound spelling. */
static int product_dims(const MdUnit *a, const MdUnit *b, int divide,
                        MdUnit *result, char *err, size_t cap)
{
    if (a->offset != 0 || b->offset != 0)
        return unit_error(err, cap,
            "use K for temperature products or deltaC and deltaF for intervals");
    for (size_t i = 0; i < COUNT(result->dim); ++i) {
        int value = a->dim[i] + (divide ? -b->dim[i] : b->dim[i]);
        if (value < INT8_MIN || value > INT8_MAX)
            return unit_error(err, cap, "unit exponent outside -128 to 127");
        result->dim[i] = (int8_t)value;
    }
    return 1;
}

static int power_dims(const MdUnit *a, double power, MdUnit *result, char *err, size_t cap)
{
    if (!isfinite(power))
        return unit_error(err, cap, "unit power must be finite");
    if (a->offset != 0)
        return unit_error(err, cap,
            "convert to K before taking a power or use deltaC and deltaF for intervals");
    if (fabs(power) > 128 && !md_unit_plain(a))
        return unit_error(err, cap, "unit exponent outside -128 to 127");
    for (size_t i = 0; i < COUNT(result->dim); ++i) {
        double value = a->dim[i] * power;
        double nearest = round(value);
        /* Allow arithmetic roundoff in roots such as (x^3)^(1/3). A
           nonzero exponent near zero must never erase a dimension. */
        if (fabs(value - nearest) > 8 * DBL_EPSILON * fabs(value))
            return unit_error(err, cap, "power would leave a fractional unit exponent");
        if (nearest < INT8_MIN || nearest > INT8_MAX)
            return unit_error(err, cap, "unit exponent outside -128 to 127");
        result->dim[i] = (int8_t)nearest;
    }
    return 1;
}

static int append_axis(char *text, const char *symbol, int exponent)
{
    size_t used = strlen(text);
    const char *separator = used ? "*" : "";
    int n = exponent == 1
        ? snprintf(text + used, MD_UNIT_LABEL - used, "%s%s", separator, symbol)
        : snprintf(text + used, MD_UNIT_LABEL - used, "%s%s^%d", separator, symbol, exponent);
    return n >= 0 && (size_t)n < MD_UNIT_LABEL - used;
}

/* Every generated label must itself be a valid unit expression. Keep -128
   in the numerator as a signed exponent because +128 is unrepresentable. */
static int coherent_label(MdUnit *unit)
{
    static const char *const axes[] = {"m", "kg", "s", "A", "K", "mol", "cd", "rad", "bit"};
    for (size_t i = 0; i < COUNT(kinds); ++i) {
        if (memcmp(unit->dim, kinds[i].dim, sizeof(unit->dim)) == 0) {
            size_t len = strlen(kinds[i].coherent);
            if (len >= sizeof(unit->label))
                return 0;
            memcpy(unit->label, kinds[i].coherent, len + 1);
            return 1;
        }
    }
    char top[MD_UNIT_LABEL] = "", bottom[MD_UNIT_LABEL] = "";
    int divisors = 0, n;
    for (size_t i = 0; i < COUNT(axes); ++i) {
        int d = unit->dim[i];
        if (!d)
            continue;
        if (d < 0 && d != INT8_MIN) {
            if (!append_axis(bottom, axes[i], -d))
                return 0;
            ++divisors;
        } else if (!append_axis(top, axes[i], d)) {
            return 0;
        }
    }
    if (!divisors)
        n = snprintf(unit->label, sizeof(unit->label), "%s", top);
    else
        n = snprintf(unit->label, sizeof(unit->label), divisors > 1 ? "%s/(%s)" : "%s/%s",
                     *top ? top : "1", bottom);
    return n >= 0 && (size_t)n < sizeof(unit->label);
}

int md_unit_combine(const MdUnit *a, const MdUnit *b, int divide,
                    MdUnit *out, char *err, size_t errcap)
{
    if (!a || !b || !out)
        return unit_error(err, errcap, "missing unit in product");

    /* Magnitudes have already been converted. Retain the display choice
       for simple scaling without rebuilding all nine exponents. */
    if (!a->offset && !b->offset) {
        int plain_b = md_unit_plain(b);
        if (plain_b && (!b->label[0] || !md_unit_plain(a))) {
            *out = *a;
            return 1;
        }
        if (!divide && md_unit_plain(a) && (!plain_b || !a->label[0])) {
            *out = *b;
            return 1;
        }
    }

    MdUnit result = md_unit_one();
    if (!product_dims(a, b, divide, &result, err, errcap))
        return 0;
    if (!coherent_label(&result))
        return unit_error(err, errcap, "compound unit label too long");
    *out = result;
    return 1;
}

int md_unit_power(const MdUnit *a, double power, MdUnit *out, char *err, size_t errcap)
{
    MdUnit result = md_unit_one();
    if (!a || !out)
        return unit_error(err, errcap, "missing unit in power");
    if (power == 1) {
        *out = *a;
        return 1;
    }
    if (!power_dims(a, power, &result, err, errcap))
        return 0;
    if (!coherent_label(&result))
        return unit_error(err, errcap, "powered unit label too long");
    *out = result;
    return 1;
}

static int ascii_lower(char c)
{
    return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : (unsigned char)c;
}

static int equal_letters(const char *a, const char *b, size_t length)
{
    for (size_t i = 0; i < length; ++i)
        if (ascii_lower(a[i]) != ascii_lower(b[i]))
            return 0;
    return 1;
}

static int in_list(const char *text, size_t length, const char *list, int words)
{
    while (*list) {
        const char *end = strchr(list, ' ');
        size_t n = end ? (size_t)(end - list) : strlen(list);
        if (n == length && (words ? equal_letters(text, list, n) : !memcmp(text, list, n)))
            return 1;
        if (!end)
            break;
        list = end + 1;
    }
    return 0;
}

static const UnitDef *find_unit(const char *text, size_t length, int prefix, int words)
{
    for (size_t i = 0; i < COUNT(units); ++i) {
        const UnitDef *u = &units[i];
        if (prefix && !(u->prefixes & prefix))
            continue;
        if (words) {
            if (in_list(text, length, u->words, 1))
                return u;
        } else if ((*u->symbol == *text && strlen(u->symbol) == length &&
                    !memcmp(u->symbol, text, length))
                   || in_list(text, length, u->aliases, 0)) {
            return u;
        }
    }
    return NULL;
}

static int lookup_unit(const char *name, size_t length, MdUnit *out)
{
    /* Exact symbols and names win over any possible prefix split. */
    const UnitDef *u = find_unit(name, length, 0, 0);
    double multiplier = 1;
    if (!u)
        u = find_unit(name, length, 0, 1);
    for (size_t i = 0; !u && i < COUNT(prefixes); ++i) {
        const Prefix *p = &prefixes[i];
        size_t n = strlen(p->symbol);
        if (n && n < length && !memcmp(p->symbol, name, n))
            u = find_unit(name + n, length - n, p->family, 0);
        n = strlen(p->word);
        if (!u && n && n < length && equal_letters(p->word, name, n))
            u = find_unit(name + n, length - n, p->family, 1);
        if (u)
            multiplier = p->scale;
    }
    if (!u)
        return 0;
    *out = md_unit_one();
    memcpy(out->dim, kinds[u->kind].dim, sizeof(out->dim));
    out->scale = multiplier * u->scale;
    out->offset = u->offset;
    return 1;
}

typedef struct {
    const char *begin, *next;
    char *err;
    size_t errcap;
} UnitParser;

static int syntax_error(const UnitParser *p, const char *message)
{
    return unit_error(p->err, p->errcap, "%s at byte %zu in unit", message,
                      (size_t)(p->next - p->begin) + 1);
}

/* Typeset units often use a no-break space, thin space or narrow no-break
   space. Consume the original bytes so diagnostics keep their positions. */
static size_t space_width(const char *p)
{
    if ((unsigned char)*p < 128)
        return *p == ' ';
    if (!strncmp(p, "\xC2\xA0", 2))
        return 2;
    if (!strncmp(p, "\xE2\x80\x89", 3) || !strncmp(p, "\xE2\x80\xAF", 3))
        return 3;
    return 0;
}

static void skip_spaces(UnitParser *p)
{
    size_t width;
    while ((width = space_width(p->next)) != 0)
        p->next += width;
}

static size_t product_width(const char *p, int *divide)
{
    if ((unsigned char)*p < 128) {
        *divide = *p == '/';
        return *divide || *p == '*';
    }
    *divide = 1;
    if (!strncmp(p, "\xC3\xB7", 2))
        return 2;
    if (!strncmp(p, "\xE2\x88\x95", 3) || !strncmp(p, "\xE2\x81\x84", 3))
        return 3;
    *divide = 0;
    if (!strncmp(p, "\xC2\xB7", 2) || !strncmp(p, "\xC3\x97", 2))
        return 2;
    if (!strncmp(p, "\xE2\x8B\x85", 3))
        return 3;
    return 0;
}

/* Return a digit value, a sign character, or -1 for a non-exponent byte.
   All multi-byte sequences are recognized only in their entirety. */
static int exponent_token(const char *p, int raised, size_t *width)
{
    const unsigned char *s = (const unsigned char *)p;
    if (!raised) {
        *width = 1;
        if (*p >= '0' && *p <= '9')
            return *p - '0';
        if (*p == '+' || *p == '-')
            return *p;
        if (!strncmp(p, "\xE2\x88\x92", 3)) {
            *width = 3;
            return '-';
        }
    } else if (s[0] == 0xC2) {
        *width = 2;
        if (s[1] == 0xB9)
            return 1;
        if (s[1] == 0xB2 || s[1] == 0xB3)
            return s[1] - 0xB0;
    } else if (s[0] == 0xE2 && s[1] == 0x81) {
        *width = 3;
        if (s[2] == 0xB0 || (s[2] >= 0xB4 && s[2] <= 0xB9))
            return s[2] - 0xB0;
        if (s[2] == 0xBA || s[2] == 0xBB)
            return s[2] == 0xBA ? '+' : '-';
    }
    return -1;
}

static size_t power_width(const char *p)
{
    if (*p == '^') return 1;
    return p[0] == '*' && p[1] == '*' ? 2 : 0;
}

static int parse_exponent(UnitParser *p, int *exponent)
{
    size_t marker = power_width(p->next);
    int raised = !marker;
    int grouped = 0, sign = 1, magnitude = 0;
    size_t width = 0;
    if (!raised) {
        p->next += marker;
        skip_spaces(p);
        if (*p->next == '(') {
            grouped = 1;
            ++p->next;
            skip_spaces(p);
        }
    }
    int token = exponent_token(p->next, raised, &width);
    if (token == '+' || token == '-') {
        sign = token == '-' ? -1 : 1;
        p->next += width;
        token = exponent_token(p->next, raised, &width);
    }
    if (token < 0 || token > 9)
        return syntax_error(p, "expected an integer exponent");
    do {
        magnitude = magnitude * 10 + token;
        if (magnitude > 128)
            return syntax_error(p, "unit power exceeds 128 in magnitude");
        p->next += width;
        token = exponent_token(p->next, raised, &width);
    } while (token >= 0 && token <= 9);
    if (!raised && *p->next == '.')
        return syntax_error(p, "unit powers must be integers");
    if (grouped) {
        skip_spaces(p);
        if (*p->next != ')')
            return syntax_error(p, "expected ')' after integer exponent");
        ++p->next;
    }
    *exponent = sign * magnitude;
    return 1;
}

static int symbol_end(const char *p)
{
    size_t width;
    int divide;
    return !*p || *p == '(' || *p == ')' || *p == '^' || space_width(p)
           || product_width(p, &divide) || exponent_token(p, 1, &width) >= 0;
}

static int valid_scale(UnitParser *p, double scale)
{
    if (isfinite(scale) && scale >= DBL_MIN)
        return 1;
    return syntax_error(p, "unit scale outside the normal floating-point range");
}

static int parse_product(UnitParser *p, int depth, MdUnit *out);

static int parse_factor(UnitParser *p, int depth, MdUnit *out)
{
    skip_spaces(p);
    if (*p->next == '(') {
        if (depth >= UNIT_DEPTH)
            return syntax_error(p, "unit parentheses nested too deeply");
        ++p->next;
        if (!parse_product(p, depth + 1, out))
            return 0;
        if (*p->next != ')')
            return syntax_error(p, "expected ')' to close unit group");
        ++p->next;
    } else {
        const char *name = p->next;
        while (!symbol_end(p->next))
            ++p->next;
        size_t n = (size_t)(p->next - name);
        if (!n)
            return syntax_error(p, "expected a unit name or '('");
        if (!lookup_unit(name, n, out))
            return unit_error(p->err, p->errcap,
                "unknown unit '%.*s' at byte %zu (unit symbols are case-sensitive)",
                (int)n, name, (size_t)(name - p->begin) + 1);
    }

    const char *after = p->next;
    size_t width;
    skip_spaces(p);
    if (!power_width(p->next) && exponent_token(p->next, 1, &width) < 0) {
        p->next = after;  /* Whitespace here can be a product separator. */
        return 1;
    }
    int power = 1;
    if (!parse_exponent(p, &power))
        return 0;
    if (power != 1) {
        MdUnit result = md_unit_one();
        if (!power_dims(out, power, &result, p->err, p->errcap))
            return 0;
        result.scale = out->scale == 1 ? 1 : pow(out->scale, power);
        if (!valid_scale(p, result.scale))
            return 0;
        *out = result;
    }
    return 1;
}

static int parse_product(UnitParser *p, int depth, MdUnit *out)
{
    if (!parse_factor(p, depth, out))
        return 0;
    for (;;) {
        const char *after = p->next;
        skip_spaces(p);
        if (!*p->next || *p->next == ')')
            return 1;
        int divide;
        size_t width = product_width(p->next, &divide);
        if (!width && after == p->next)
            return syntax_error(p, "expected '*' or '/' between units");
        p->next += width;
        MdUnit right, result = md_unit_one();
        if (!parse_factor(p, depth, &right)
            || !product_dims(out, &right, divide, &result, p->err, p->errcap))
            return 0;

        /* Work on bounded mantissas so a range error occurs in ldexp,
           with a defined result, even on targets without IEEE arithmetic. */
        if (right.scale == 1) {
            result.scale = out->scale;
        } else {
            int x, y;
            double a = frexp(out->scale, &x), b = frexp(right.scale, &y);
            result.scale = divide ? ldexp(a / b, x - y) : ldexp(a * b, x + y);
            if (!valid_scale(p, result.scale))
                return 0;
        }
        *out = result;
    }
}

int md_unit_parse(const char *text, MdUnit *out, char *err, size_t errcap)
{
    char source[MD_UNIT_LABEL];
    size_t n = 0;
    if (!text || !out)
        return unit_error(err, errcap, "missing unit expression");
    while (n < sizeof(source) && text[n]) {
        char c = text[n];
        source[n++] = c >= '\t' && c <= '\r' ? ' ' : c;
    }
    if (n == sizeof(source))
        return unit_error(err, errcap, "unit expression exceeds %d bytes", MD_UNIT_LABEL - 1);
    source[n] = '\0';
    UnitParser parser = {source, source, err, errcap};
    skip_spaces(&parser);
    if (!*parser.next)
        return unit_error(err, errcap, "empty unit expression");
    const char *label = parser.next;
    MdUnit result;
    if (!parse_product(&parser, 0, &result))
        return 0;
    if (*parser.next)
        return syntax_error(&parser, "unexpected ')'");
    /* Normalize spacing in the stored spelling for display and save/load. */
    size_t used = 0;
    while (*label) {
        size_t width = space_width(label);
        if (width) {
            if (used && result.label[used - 1] != ' ')
                result.label[used++] = ' ';
            label += width;
        } else {
            result.label[used++] = *label++;
        }
    }
    if (used && result.label[used - 1] == ' ')
        --used;
    if (used == 1 && result.label[0] == '1')
        used = 0;
    result.label[used] = '\0';
    *out = result;
    return 1;
}

static int contains_word(const char *text, const char *needle, size_t length)
{
    size_t n = strlen(text);
    if (length > n)
        return 0;
    for (size_t i = 0; i <= n - length; ++i)
        if (equal_letters(text + i, needle, length))
            return 1;
    return 0;
}

static int show_conversion(const char *filter, MdBuf *out)
{
    MdUnit unit;
    if (!md_unit_parse(filter, &unit, NULL, 0) || !coherent_label(&unit))
        return 0;
    md_printf(out, "x[%s] = (x * %.15g", filter, unit.scale);
    if (unit.offset != 0)
        md_printf(out, " + %.15g", unit.offset);
    md_printf(out, ")[%s]\n", unit.label[0] ? unit.label : "1");
    return 1;
}

static int show_prefixes(const char *filter, size_t n, MdBuf *out)
{
    int all = (n == 6 && equal_letters(filter, "prefix", n))
              || (n == 8 && equal_letters(filter, "prefixes", n));
    int decimal = n == 2 && equal_letters(filter, "SI", n);
    int binary = n == 3 && equal_letters(filter, "IEC", n);
    int seen = 0;
    for (size_t i = 0; i < COUNT(prefixes); ++i) {
        const Prefix *p = &prefixes[i];
        if (!*p->word || !*p->symbol)
            continue;
        if (!all && !(decimal && p->family == SI) && !(binary && p->family == DATA)
            && !(strlen(p->word) == n && equal_letters(filter, p->word, n)))
            continue;
        if (!seen)
            md_puts(out, "Prefix     Family  Name        Multiplier\n");
        md_printf(out, "%-10s %-7s %-11s %.15g\n", p->symbol,
                  p->family == SI ? "SI" : "IEC", p->word, p->scale);
        seen = 1;
    }
    return seen;
}

void md_units_catalog(const char *filter, MdBuf *out)
{
    if (!out)
        return;
    if (!filter)
        filter = "";
    size_t n = strlen(filter);
    int found = n && show_conversion(filter, out);
    if (!n) {
        md_puts(out, "Symbols are case-sensitive. Try :units km/h for a formula or :units prefixes for factors.\n"
                     "SI    q r y z a f p n u m c d da h k M G T P E Z Y R Q\n"
                     "IEC   Ki Mi Gi Ti Pi Ei Zi Yi for bits, bytes and rates\n"
                     "Micro also accepts " MICRO " and " GREEK_MU ". Use kg for kilograms and mg for milligrams.\n");
        found = 1;
    } else if (show_prefixes(filter, n, out))
        found = 1;
    int heading = 0;
    for (size_t i = 0; i < COUNT(units); ++i) {
        const UnitDef *u = &units[i];
        const Kind *kind = &kinds[u->kind];
        if (n && !contains_word(u->symbol, filter, n) && !contains_word(u->aliases, filter, n)
            && !contains_word(u->words, filter, n) && !contains_word(kind->name, filter, n))
            continue;
        if (!heading) {
            md_puts(out, "Symbol     Prefix  Quantity                Aliases and names\n");
            heading = 1;
        }
        const char *supported = (u->prefixes & DATA) ? "SI+IEC" : (u->prefixes & SI) ? "SI" : "-";
        const char *words = u->words;
        size_t first = strcspn(words, " ");
        if (first && (in_list(words, first, u->symbol, 0) || in_list(words, first, u->aliases, 0)))
            words += first + (words[first] == ' ');
        md_printf(out, "%-10s %-7s %-23s %s%s%s\n", u->symbol, supported, kind->name,
                  u->aliases, *u->aliases && *words ? " " : "", words);
        found = 1;
    }
    if (!found)
        md_puts(out, "No matching units. Try :units for the full catalog.\n");
}
