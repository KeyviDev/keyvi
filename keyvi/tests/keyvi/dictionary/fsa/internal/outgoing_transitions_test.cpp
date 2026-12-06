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

#include <array>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <random>
#include <sstream>
#include <string>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "keyvi/dictionary/fsa/internal/outgoing_transitions.h"

namespace keyvi::dictionary::fsa::internal {

namespace {

using implementation_t = outgoing_transitions_bitmap_t (*)(const unsigned char*);
using benchmark_t = uint64_t (*)(const std::vector<unsigned char>&, const std::vector<uint32_t>&, size_t);

/**
 * Compute the bitmaps of the given states repeatedly and iterate over the transitions like GetOutGoingTransitions,
 * returns a checksum of all transitions.
 *
 * The implementation is a template parameter, so it gets inlined like in the runtime dispatch.
 */
template <implementation_t Function>
uint64_t RunBenchmark(const std::vector<unsigned char>& labels, const std::vector<uint32_t>& states, size_t rounds) {
  // volatile prevents the compiler from computing the bitmaps only once for all rounds
  const std::vector<unsigned char>* volatile labels_volatile = &labels;
  uint64_t checksum = 0;

  for (size_t round = 0; round < rounds; ++round) {
    const std::vector<unsigned char>& labels_round = *labels_volatile;
    for (const uint32_t state : states) {
      const outgoing_transitions_bitmap_t bitmap = Function(&labels_round[state]);

      // reading the bitmap word by word matters: combining the words with vector loads causes store forwarding
      // stalls if the implementation was not inlined
      uint64_t first_symbol_of_word = 0;
      for (uint64_t bits : bitmap) {
        for (; bits != 0; bits &= bits - 1) {
          checksum += first_symbol_of_word + CountTrailingZeros64(bits);
        }
        first_symbol_of_word += 64;
      }
    }
  }
  return checksum;
}

struct Implementation {
  std::string name;
  implementation_t function;
  benchmark_t benchmark;
};

template <implementation_t Function>
Implementation MakeImplementation(const std::string& name) {
  return {name, Function, &RunBenchmark<Function>};
}

#ifdef KEYVI_X86_64_SIMD
/**
 * The runtime dispatch with a fixed SIMD level, so that every level of the dispatch gets tested, not only the best
 * level of the CPU.
 */
template <SimdLevel Level>
outgoing_transitions_bitmap_t DispatchWithLevel(const unsigned char* labels) {
  return OutgoingTransitionsBitmap(labels, Level);
}
#endif

/**
 * All implementations available on this CPU, including the runtime dispatch.
 */
std::vector<Implementation> Implementations() {
  std::vector<Implementation> implementations;

  implementations.push_back(MakeImplementation<&OutgoingTransitionsBitmapScalar>("scalar"));
  implementations.push_back(MakeImplementation<&OutgoingTransitionsBitmap>("dispatch"));

#ifdef KEYVI_X86_64_SIMD
  const SimdLevel level = DetectSimdLevel();

  implementations.push_back(MakeImplementation<&OutgoingTransitionsBitmapSse2>("sse2"));
  implementations.push_back(MakeImplementation<&DispatchWithLevel<SimdLevel::SSE2>>("dispatch sse2"));
  if (level == SimdLevel::AVX2 || level == SimdLevel::AVX512BW) {
    implementations.push_back(MakeImplementation<&OutgoingTransitionsBitmapAvx2>("avx2"));
    implementations.push_back(MakeImplementation<&DispatchWithLevel<SimdLevel::AVX2>>("dispatch avx2"));
  } else {
    BOOST_TEST_MESSAGE("CPU does not support AVX2, skipping the AVX2 implementation");
  }
  if (level == SimdLevel::AVX512BW) {
    implementations.push_back(MakeImplementation<&OutgoingTransitionsBitmapAvx512>("avx512"));
    implementations.push_back(MakeImplementation<&DispatchWithLevel<SimdLevel::AVX512BW>>("dispatch avx512"));
  } else {
    BOOST_TEST_MESSAGE("CPU does not support AVX-512BW, skipping the AVX-512 implementation");
  }
#endif

#ifdef KEYVI_AARCH64_NEON
  implementations.push_back(MakeImplementation<&OutgoingTransitionsBitmapNeon>("neon"));
#endif

  return implementations;
}

outgoing_transitions_bitmap_t Reference(const std::vector<unsigned char>& labels) {
  outgoing_transitions_bitmap_t bitmap = {0, 0, 0, 0};
  for (uint32_t symbol = 0; symbol < 256; ++symbol) {
    if (labels.at(symbol) == symbol) {
      bitmap.at(symbol / 64) |= static_cast<uint64_t>(1) << (symbol % 64);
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

  const outgoing_transitions_bitmap_t expected = Reference(labels);

  for (size_t offset = 0; offset < 64; ++offset) {
    std::vector<unsigned char> buffer(offset + 256, 0xAA);
    std::memcpy(&buffer[offset], labels.data(), labels.size());
    const unsigned char* state_labels = &buffer[offset];

    for (const auto& implementation : implementations) {
      BOOST_TEST_CONTEXT(description << ", implementation " << implementation.name << ", offset " << offset) {
        const outgoing_transitions_bitmap_t actual = implementation.function(state_labels);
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

BOOST_AUTO_TEST_CASE(LoadLittleEndian) {
  // the scalar implementation relies on byte i of the loaded integer being byte i in memory, on every byte order
  const std::array<unsigned char, 8> bytes = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
  BOOST_CHECK_EQUAL(0x0807060504030201ULL, LoadLittleEndian64(bytes.data()));
}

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
  std::mt19937 generator(42);  // NOLINT(cert-msc32-c,cert-msc51-cpp): reproducible on purpose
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

#ifdef KEYVI_X86_64_SIMD
BOOST_AUTO_TEST_CASE(RuntimeSelectionUsesBestImplementation) {
  BOOST_CHECK(GetSimdLevel() == DetectSimdLevel());
}
#endif

/**
 * Not a test: measures all implementations and logs the results. It only fails if the implementations disagree.
 *
 * Disabled by default, run it explicitly in a release build:
 *
 *   unit_test_all --run_test=OutgoingTransitionsTests/OutgoingTransitionsBenchmark --log_level=message
 */
BOOST_AUTO_TEST_CASE(OutgoingTransitionsBenchmark, *boost::unit_test::disabled()) {
#ifdef NDEBUG
  // fits into the L2 cache, the benchmark measures computation not memory
  constexpr size_t BUFFER_SIZE = size_t{64} * 1024;
  constexpr size_t NUMBER_OF_STATES = 4096;
  constexpr size_t ROUNDS = 500;
  constexpr int REPETITIONS = 5;

  std::mt19937 generator(42);  // NOLINT(cert-msc32-c,cert-msc51-cpp): reproducible on purpose
  std::uniform_int_distribution<int> label_distribution(0, 255);
  std::uniform_int_distribution<int> transitions_distribution(1, 3);
  std::uniform_int_distribution<uint32_t> state_distribution(0, BUFFER_SIZE - 1);

  std::vector<unsigned char> labels(BUFFER_SIZE + 256);
  for (auto& label : labels) {
    label = static_cast<unsigned char>(label_distribution(generator));
  }
  // most states of a dictionary have only a few transitions
  std::vector<uint32_t> states(NUMBER_OF_STATES);
  for (auto& state : states) {
    state = state_distribution(generator);
    for (int transition = transitions_distribution(generator); transition > 0; --transition) {
      const int symbol = label_distribution(generator);
      labels[state + symbol] = static_cast<unsigned char>(symbol);
    }
  }

  const auto implementations = Implementations();
  BOOST_REQUIRE(implementations.front().name == "scalar");
  double scalar_nanoseconds = 0;
  uint64_t reference_checksum = 0;

  for (size_t i = 0; i < implementations.size(); ++i) {
    const auto& implementation = implementations[i];
    double best_nanoseconds = 0;
    uint64_t checksum = 0;
    for (int repetition = 0; repetition < REPETITIONS; ++repetition) {
      const auto start = std::chrono::steady_clock::now();
      checksum = implementation.benchmark(labels, states, ROUNDS);
      const auto end = std::chrono::steady_clock::now();
      const double nanoseconds = std::chrono::duration<double, std::nano>(end - start).count();
      if (repetition == 0 || nanoseconds < best_nanoseconds) {
        best_nanoseconds = nanoseconds;
      }
    }

    if (i == 0) {
      scalar_nanoseconds = best_nanoseconds;
      reference_checksum = checksum;
    }
    BOOST_CHECK_EQUAL(reference_checksum, checksum);

    // format before logging, the log stream resets the precision
    std::ostringstream result;
    result << std::left << std::setw(16) << implementation.name << std::right << std::fixed << std::setprecision(2)
           << std::setw(7) << best_nanoseconds / (NUMBER_OF_STATES * ROUNDS) << " ns/state, " << std::setw(5)
           << scalar_nanoseconds / best_nanoseconds << "x scalar";
    BOOST_TEST_MESSAGE("outgoing transitions benchmark: " << result.str());
  }
#else
  BOOST_TEST_MESSAGE("outgoing transitions benchmark: skipped, requires a release build");
#endif
}

BOOST_AUTO_TEST_SUITE_END()

}  // namespace keyvi::dictionary::fsa::internal
