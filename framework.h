#pragma once

#include "targetver.h"

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif
#include <malloc.h>
#include <memory.h>
#include <stdlib.h>
#include <tchar.h>
