/* * keyvi - A key value store.
 *
 * Copyright 2015 Hendrik Muhs<hendrik.muhs@gmail.com>
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

/*
 * intrinsics.h
 *
 *  Created on: Oct 6, 2015
 *      Author: hendrik
 */

#ifndef KEYVI_DICTIONARY_FSA_INTERNAL_INTRINSICS_H_
#define KEYVI_DICTIONARY_FSA_INTERNAL_INTRINSICS_H_

#include <cstdint>

#if !defined(KEYVI_DISABLE_OPTIMIZATIONS) && defined(__SSE4_2__)
#define KEYVI_SSE42
#endif

// x86-64: SSE2 is part of the baseline, AVX2 and AVX-512 get selected at runtime
#if !defined(KEYVI_DISABLE_OPTIMIZATIONS) && (defined(__x86_64__) || defined(_M_X64))
#define KEYVI_X86_64_SIMD
#include <immintrin.h>

#if defined(__GNUC__) || defined(__clang__)
#define KEYVI_TARGET_AVX2 __attribute__((target("avx2")))
#define KEYVI_TARGET_AVX512BW __attribute__((target("avx512f,avx512bw")))
#else
// MSVC allows AVX2 and AVX-512 intrinsics without a target attribute
#define KEYVI_TARGET_AVX2
#define KEYVI_TARGET_AVX512BW
#endif
#endif

// AArch64: NEON is part of the baseline, no runtime selection needed. The NEON code assumes little endian, big endian
// uses the scalar implementation.
#if !defined(KEYVI_DISABLE_OPTIMIZATIONS) && (defined(__aarch64__) || defined(_M_ARM64)) && !defined(__AARCH64EB__)
#define KEYVI_AARCH64_NEON
#include <arm_neon.h>
#endif

#ifdef _MSC_VER
#include <intrin.h>
#endif

namespace keyvi::dictionary::fsa::internal {

/**
 * Count trailing zero bits, the input must not be 0.
 */
inline uint32_t CountTrailingZeros64(uint64_t value) {
#if defined(_MSC_VER) && !defined(__clang__)
  unsigned long index;  // NOLINT(runtime/int)
  _BitScanForward64(&index, value);
  return static_cast<uint32_t>(index);
#else
  return static_cast<uint32_t>(__builtin_ctzll(value));
#endif
}

/**
 * Hint the CPU to load the cache line of the given address, the data is expected to be written.
 * A no-op if the compiler provides no prefetch.
 */
inline void Prefetch(const void* address) {
#if defined(__GNUC__) || defined(__clang__)
  __builtin_prefetch(address, 1);
#elif defined(_MSC_VER) && defined(_M_X64)
  _mm_prefetch(static_cast<const char*>(address), _MM_HINT_T0);
#elif defined(_MSC_VER) && defined(_M_ARM64)
  __prefetch(address);
#else
  (void)address;
#endif
}

/**
 * Multiply 2 64-bit values to a 128-bit product.
 * @param high receives the high 64 bits of the product
 * @return the low 64 bits of the product
 */
inline uint64_t Multiply64To128(uint64_t lhs, uint64_t rhs, uint64_t* high) {
#ifdef __SIZEOF_INT128__
  const __uint128_t product = static_cast<__uint128_t>(lhs) * rhs;
  *high = static_cast<uint64_t>(product >> 64U);
  return static_cast<uint64_t>(product);
#elif defined(_MSC_VER) && defined(_M_X64)
  return _umul128(lhs, rhs, high);
#elif defined(_MSC_VER) && defined(_M_ARM64)
  *high = __umulh(lhs, rhs);
  return lhs * rhs;
#else
  // portable fallback, compute the high half from 32-bit partial products
  const uint64_t lhs_low = lhs & 0xffffffffULL;
  const uint64_t lhs_high = lhs >> 32U;
  const uint64_t rhs_low = rhs & 0xffffffffULL;
  const uint64_t rhs_high = rhs >> 32U;
  const uint64_t low_low = lhs_low * rhs_low;
  const uint64_t high_low = lhs_high * rhs_low;
  const uint64_t low_high = lhs_low * rhs_high;
  const uint64_t high_high = lhs_high * rhs_high;
  const uint64_t cross = (low_low >> 32U) + (high_low & 0xffffffffULL) + low_high;
  *high = high_high + (high_low >> 32U) + (cross >> 32U);
  return lhs * rhs;
#endif
}

#ifdef KEYVI_X86_64_SIMD
enum class SimdLevel : uint8_t { SSE2, AVX2, AVX512BW };

#ifdef _MSC_VER
// also used for clang-cl, __builtin_cpu_supports would require the compiler runtime library
inline SimdLevel DetectSimdLevel() {
  int info[4];
  __cpuid(info, 0);
  if (info[0] < 7) {
    return SimdLevel::SSE2;
  }
  __cpuid(info, 1);
  // OSXSAVE and AVX
  if (!(info[2] & (1 << 27)) || !(info[2] & (1 << 28))) {
    return SimdLevel::SSE2;
  }
  const uint64_t xcr0 = _xgetbv(0);
  // the OS must save and restore the XMM and YMM registers
  if ((xcr0 & 0x6) != 0x6) {
    return SimdLevel::SSE2;
  }
  __cpuidex(info, 7, 0);
  const bool avx2 = (info[1] & (1 << 5)) != 0;
  const bool avx512bw = (info[1] & (1 << 16)) && (info[1] & (1 << 30));
  // the OS must save and restore the opmask and ZMM registers, too
  if (avx2 && avx512bw && (xcr0 & 0xe6) == 0xe6) {
    return SimdLevel::AVX512BW;
  }
  return avx2 ? SimdLevel::AVX2 : SimdLevel::SSE2;
}
#else
inline SimdLevel DetectSimdLevel() {
  // checks OS support for the YMM and ZMM registers, too
  __builtin_cpu_init();
  // the lines and branches taken depend on the CPU of the coverage run
  // GCOVR_EXCL_START
  if (__builtin_cpu_supports("avx512bw") && __builtin_cpu_supports("avx2")) {
    return SimdLevel::AVX512BW;
  }
  return __builtin_cpu_supports("avx2") ? SimdLevel::AVX2 : SimdLevel::SSE2;
  // GCOVR_EXCL_STOP
}
#endif

/**
 * The SIMD instruction set to use, detected once per process.
 */
inline SimdLevel GetSimdLevel() {
#ifdef __AVX512BW__
  // compiled for AVX-512 anyway, no need to check
  return SimdLevel::AVX512BW;
#else
  // the guard for the one time initialization adds a branch that can not be covered
  static const SimdLevel level = DetectSimdLevel();  // GCOVR_EXCL_BR_LINE
  return level;
#endif
}
#endif

}  // namespace keyvi::dictionary::fsa::internal

#endif  // KEYVI_DICTIONARY_FSA_INTERNAL_INTRINSICS_H_
