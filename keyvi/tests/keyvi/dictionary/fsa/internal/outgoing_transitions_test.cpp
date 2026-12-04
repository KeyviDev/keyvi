//
// keyvi - A key value store.
//
// Copyright 2026 Hendrik Muhs<hendrik.muhs@gmail.com>
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//   http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.
//

/*
 * outgoing_transitions_test.cpp
 *
 * Tests all implementations of OutgoingTransitionsBitmap the CPU supports against a simple reference.
 */

#include <algorithm>
#include <array>
#include <cstdint>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "keyvi/dictionary/fsa/internal/outgoing_transitions.h"

namespace keyvi {
namespace dictionary {
namespace fsa {
namespace internal {

namespace {

using bitmap_t = std::array<uint64_t, 4>;
using implementation_t = void (*)(const unsigned char*, uint64_t*);

/**
 * All implementations available on this CPU, including the runtime dispatch.
 */
std::vector<std::pair<std::string, implementation_t>> Implementations() {
  std::vector<std::pair<std::string, implementation_t>> implementations;

  implementations.emplace_back("scalar", &OutgoingTransitionsBitmapScalar);
  implementations.emplace_back("dispatch", &OutgoingTransitionsBitmap);

#if defined(KEYVI_X86_64_SIMD)
  const SimdLevel level = DetectSimdLevel();

  implementations.emplace_back("sse2", &OutgoingTransitionsBitmapSse2);
  if (level == SimdLevel::AVX2 || level == SimdLevel::AVX512BW) {
    implementations.emplace_back("avx2", &OutgoingTransitionsBitmapAvx2);
  } else {
    BOOST_TEST_MESSAGE("CPU does not support AVX2, skipping the AVX2 implementation");
  }
  if (level == SimdLevel::AVX512BW) {
    implementations.emplace_back("avx512", &OutgoingTransitionsBitmapAvx512);
  } else {
    BOOST_TEST_MESSAGE("CPU does not support AVX-512BW, skipping the AVX-512 implementation");
  }
#endif

#if defined(KEYVI_AARCH64_NEON)
  implementations.emplace_back("neon", &OutgoingTransitionsBitmapNeon);
#endif

  return implementations;
}

bitmap_t Reference(const unsigned char* labels) {
  bitmap_t bitmap = {0, 0, 0, 0};
  for (int symbol = 0; symbol < 256; ++symbol) {
    if (labels[symbol] == symbol) {
      bitmap[symbol / 64] |= static_cast<uint64_t>(1) << (symbol % 64);
    }
  }
  return bitmap;
}

/**
 * Check all implementations with labels placed at every offset in [0, 64), so that loads are unaligned.
 *
 * The labels end exactly at the end of the allocation, reads beyond the 256 labels are reported by address sanitizer
 * or valgrind (they can not change the result, so they go unnoticed in a normal run).
 */
void CheckAllImplementations(const std::vector<unsigned char>& labels, const std::string& description) {
  static const auto implementations = Implementations();

  for (size_t offset = 0; offset < 64; ++offset) {
    std::vector<unsigned char> buffer(offset + 256, 0xAA);
    std::copy(labels.begin(), labels.end(), buffer.begin() + offset);
    const unsigned char* state_labels = buffer.data() + offset;

    const bitmap_t expected = Reference(state_labels);

    for (const auto& [name, implementation] : implementations) {
      BOOST_TEST_CONTEXT(description << ", implementation " << name << ", offset " << offset) {
        bitmap_t actual = {0xdeadbeef, 0xdeadbeef, 0xdeadbeef, 0xdeadbeef};
        implementation(state_labels, actual.data());
        BOOST_CHECK_EQUAL_COLLECTIONS(expected.begin(), expected.end(), actual.begin(), actual.end());
      }
    }
  }
}

std::vector<unsigned char> NoTransitions() {
  std::vector<unsigned char> labels(256);
  for (int i = 0; i < 256; ++i) {
    labels[i] = static_cast<unsigned char>(i + 1);
  }
  return labels;
}

}  // namespace

BOOST_AUTO_TEST_SUITE(OutgoingTransitionsTests)

BOOST_AUTO_TEST_CASE(NoOutgoingTransitions) {
  CheckAllImplementations(NoTransitions(), "no transitions");
}

BOOST_AUTO_TEST_CASE(AllOutgoingTransitions) {
  std::vector<unsigned char> labels(256);
  for (int i = 0; i < 256; ++i) {
    labels[i] = static_cast<unsigned char>(i);
  }
  CheckAllImplementations(labels, "all transitions");
}

BOOST_AUTO_TEST_CASE(ZeroLabels) {
  // an empty bucket has label 0, which only matches symbol 0
  CheckAllImplementations(std::vector<unsigned char>(256, 0), "all labels 0");
}

BOOST_AUTO_TEST_CASE(SingleOutgoingTransition) {
  // covers the chunk and word boundaries of all implementations
  for (int symbol = 0; symbol < 256; ++symbol) {
    std::vector<unsigned char> labels = NoTransitions();
    labels[symbol] = static_cast<unsigned char>(symbol);
    CheckAllImplementations(labels, "single transition " + std::to_string(symbol));
  }
}

BOOST_AUTO_TEST_CASE(RandomOutgoingTransitions) {
  std::mt19937 generator(42);
  std::uniform_int_distribution<int> label_distribution(0, 255);
  std::uniform_real_distribution<double> probability_distribution(0.0, 1.0);

  for (int round = 0; round < 2000; ++round) {
    // vary the density from very sparse to very dense
    const double density = (round % 20) / 19.0;
    std::vector<unsigned char> labels(256);
    for (int i = 0; i < 256; ++i) {
      labels[i] = probability_distribution(generator) < density
                      ? static_cast<unsigned char>(i)
                      : static_cast<unsigned char>(label_distribution(generator));
    }
    CheckAllImplementations(labels, "random round " + std::to_string(round));
  }
}

#if defined(KEYVI_X86_64_SIMD)
BOOST_AUTO_TEST_CASE(RuntimeSelectionUsesBestImplementation) {
  BOOST_CHECK(GetSimdLevel() == DetectSimdLevel());
}
#endif

BOOST_AUTO_TEST_SUITE_END()

} /* namespace internal */
} /* namespace fsa */
} /* namespace dictionary */
} /* namespace keyvi */
