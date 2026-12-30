// The few VST3 SDK types that igorski's effect code mentions, so that it builds without the SDK.
// SPDX-License-Identifier: ISC
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
namespace Steinberg {
typedef int32_t int32;
typedef uint32_t uint32;
typedef int64_t int64;
typedef uint64_t uint64;
struct FUID { constexpr FUID(uint32, uint32, uint32, uint32) {} };
}
