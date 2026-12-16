// The part of C23's <stdbit.h> that libxm uses (16.39c); newlib has no <stdbit.h>.
#pragma once

#define stdc_count_ones(x) ((unsigned)__builtin_popcountll(x))
