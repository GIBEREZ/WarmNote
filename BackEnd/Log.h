#pragma once

#include <cstdio>

#ifndef WARMNOTE_ENABLE_LOGGING
#define WARMNOTE_ENABLE_LOGGING 1
#endif

#if WARMNOTE_ENABLE_LOGGING
#define WARM_LOGE(...)                                                                                                 \
    do                                                                                                                 \
    {                                                                                                                  \
        std::fprintf(stderr, __VA_ARGS__);                                                                             \
        std::fprintf(stderr, "\n");                                                                                    \
    } while (0)
#else
#define WARM_LOGE(...) ((void)0)
#endif
