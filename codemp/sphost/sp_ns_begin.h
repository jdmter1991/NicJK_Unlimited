// NicJK unified engine: opens the SP host namespace for original SP engine sources.
// Everything that must NOT be namespaced is included here first (include guards then keep the SP headers
// from including it again inside the namespace): the C and C++ standard headers, the plain-C helpers in
// shared/qcommon (q_platform, q_math, q_color, q_string - compiled once in the NicJK engine and shared),
// gsl-lite and the Windows headers.
#pragma once

#include <assert.h>
#include <math.h>
#include <float.h>
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <ctype.h>
#include <limits.h>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <cmath>
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <algorithm>
#include <array>
#include <exception>
#include <functional>
#include <limits>
#include <list>
#include <map>
#include <memory>
#include <new>
#include <set>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>
#ifdef _WIN32
#	include <intrin.h>
#endif

#include "qcommon/q_platform.h"		// shared/qcommon
#include "qcommon/q_math.h"
#include "qcommon/q_color.h"
#include "qcommon/q_string.h"
#include "qcommon/safe/gsl.h"

#ifdef JK2_MODE
#	define SPHOST_NAMESPACE	sphost_jo
#else
#	define SPHOST_NAMESPACE	sphost_ja
#endif
