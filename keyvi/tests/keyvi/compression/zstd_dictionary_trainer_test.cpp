/* * keyvi - A key value store.
 *
 * Copyright 2026 Hendrik Muhs<hendrik.muhs@gmail.com>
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

#include "keyvi/compression/zstd_dictionary_trainer.h"

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>

#include <boost/test/unit_test.hpp>

namespace keyvi::compression {

namespace {

/** samples with some structure */
std::string Sample(const size_t i) {
  return "{name: product " + std::to_string(i * 7919 % 1000) + ", category: " + std::to_string(i % 5) +
         ", price: " + std::to_string(i % 300) + "}";
}

// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
std::string Train(const size_t count, const size_t max_samples = ZstdDictionaryTrainer::DEFAULT_MAX_SAMPLES,
                  const uint64_t seed = 0) {
  ZstdDictionaryTrainer trainer(max_samples, seed);
  for (size_t i = 0; i < count; ++i) {
    const std::string sample = Sample(i);
    trainer.Add(sample.data(), sample.size());
  }
  return trainer.Train();
}

}  // namespace

BOOST_AUTO_TEST_SUITE(ZstdDictionaryTrainerTests)

BOOST_AUTO_TEST_CASE(DictionarySize) {
  const std::string dictionary = Train(2000);
  BOOST_CHECK_GT(dictionary.size(), 0);
  BOOST_CHECK_LE(dictionary.size(), ZstdDictionaryTrainer::DEFAULT_DICTIONARY_SIZE);

  ZstdDictionaryTrainer trainer;
  for (size_t i = 0; i < 2000; ++i) {
    const std::string sample = Sample(i);
    trainer.Add(sample.data(), sample.size());
  }
  BOOST_CHECK_LE(trainer.Train(4096).size(), 4096);
}

BOOST_AUTO_TEST_CASE(Sampling) {
  ZstdDictionaryTrainer trainer(100);
  for (size_t i = 0; i < 1000; ++i) {
    const std::string sample = Sample(i);
    trainer.Add(sample.data(), sample.size());
  }
  BOOST_CHECK_EQUAL(1000, trainer.GetNumberOfValues());
  BOOST_CHECK_EQUAL(100, trainer.GetNumberOfSamples());
  BOOST_CHECK(!trainer.Train().empty());

  // reproducible with the same seed, other seeds sample other values
  BOOST_CHECK(Train(3000, 500) == Train(3000, 500));
  BOOST_CHECK(Train(3000, 500, 1) == Train(3000, 500, 1));
  BOOST_CHECK(Train(3000, 500) != Train(3000, 500, 1));
}

BOOST_AUTO_TEST_CASE(EmptySamples) {
  ZstdDictionaryTrainer trainer;
  trainer.Add("", 0);
  const std::string sample = Sample(1);
  trainer.Add(sample.data(), sample.size());
  trainer.Add("", 0);
  BOOST_CHECK_EQUAL(1, trainer.GetNumberOfValues());
  BOOST_CHECK_EQUAL(1, trainer.GetNumberOfSamples());
}

BOOST_AUTO_TEST_CASE(Errors) {
  BOOST_CHECK_THROW(ZstdDictionaryTrainer(0), std::invalid_argument);
  BOOST_CHECK_THROW(ZstdDictionaryTrainer(ZstdDictionaryTrainer::MIN_NUMBER_OF_SAMPLES - 1), std::invalid_argument);

  // no data or too little data
  BOOST_CHECK_THROW((void)ZstdDictionaryTrainer().Train(), std::runtime_error);
  ZstdDictionaryTrainer trainer;
  for (int i = 0; i < 20; ++i) {
    trainer.Add("1", 1);
  }
  BOOST_CHECK_THROW((void)trainer.Train(), std::runtime_error);

  // enough data but too few samples: libzstd < 1.6.0 trains on the first 5 samples (5 bytes) and crashes
  ZstdDictionaryTrainer few_samples;
  for (int i = 0; i < 5; ++i) {
    few_samples.Add("1", 1);
  }
  const std::string large_sample(600, 'x');
  few_samples.Add(large_sample.data(), large_sample.size());
  few_samples.Add(large_sample.data(), large_sample.size());
  BOOST_CHECK_THROW((void)few_samples.Train(), std::runtime_error);

  // errors of zstd, e.g. a dictionary size below its minimum
  ZstdDictionaryTrainer enough_samples;
  for (size_t i = 0; i < 2000; ++i) {
    const std::string sample = Sample(i);
    enough_samples.Add(sample.data(), sample.size());
  }
  BOOST_CHECK_THROW((void)enough_samples.Train(100), std::runtime_error);
}

BOOST_AUTO_TEST_SUITE_END()

}  // namespace keyvi::compression
