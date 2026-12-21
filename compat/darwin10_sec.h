// SPDX-License-Identifier: GPL-3.0-or-later
// Workaround for modern clang compiling the 10.6 Security.framework header's signed-shift enum
// macro. Included via -include only when building the x86_64 10.6 FLTK slice.
#include <Security/SecKeychain.h>
#undef AUTH_TYPE_FIX_
#define AUTH_TYPE_FIX_(x) \
    (((unsigned)(x) >> 24) | (((unsigned)(x) >> 8) & 0xff00) | \
     (((unsigned)(x) << 8) & 0xff0000) | (((unsigned)(x) & 0xff) << 24))
