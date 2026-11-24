#pragma once
#if defined(CLMU_SHARED_MEMORY_COMPAT)
#include "LmuDataLayout.h"
#include "LmuNativeSync.h"
#else
#include <utility>
#include <SharedMemoryInterface.hpp>
#endif
#include "LmuAbiChecks.h"
