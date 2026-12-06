// Single compilation unit for nanosvg implementation.
// nanosvg uses stdio/math/stdlib; isolate implementation here.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define NANOSVG_IMPLEMENTATION
#include <nanosvg.h>

#define NANOSVGRAST_IMPLEMENTATION
#include <nanosvgrast.h>
