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

#ifndef KEYVI_COMPRESSION_ZSTD_DICTIONARY_TRAINER_H_
#define KEYVI_COMPRESSION_ZSTD_DICTIONARY_TRAINER_H_

#include <zdict.h>

#include <cstddef>
#include <cstdint>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace keyvi::compression {

/**
 * Trains a zstd dictionary (e.g. for ZstdDictCompressionStrategy) from samples, the data as it will be compressed.
 *
 * Any number of samples can be added, the trainer keeps a uniform random sample of at most max_samples (reservoir
 * sampling), the seed makes it reproducible. Empty samples are ignored.
 */
class ZstdDictionaryTrainer final {
 public:
  static constexpr size_t DEFAULT_MAX_SAMPLES = 5000;
  static constexpr size_t DEFAULT_DICTIONARY_SIZE = size_t{16} * 1024;

  /** minimum size of the samples for training, less data is too little to learn from */
  static constexpr size_t MIN_SAMPLES_SIZE = 1024;

  /**
   * minimum number of samples for training
   *
   * libzstd < 1.6.0 crashes (reads out of bounds) instead of failing if the first 75% of the samples, which it trains
   * on, have less than 8 bytes. With at least 11 non-empty samples these are at least 8 samples of at least 1 byte,
   * 15 leaves a margin.
   */
  static constexpr size_t MIN_NUMBER_OF_SAMPLES = 15;

  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters): max_samples and seed, both with defaults
  explicit ZstdDictionaryTrainer(const size_t max_samples = DEFAULT_MAX_SAMPLES, const uint64_t seed = 0)
      : max_samples_(max_samples), random_(seed) {
    if (max_samples_ < MIN_NUMBER_OF_SAMPLES) {
      throw std::invalid_argument("max_samples must be at least " + std::to_string(MIN_NUMBER_OF_SAMPLES));
    }
  }

  void Add(const char* data, const size_t size) {
    if (size == 0) {
      return;
    }
    ++number_of_values_;
    if (samples_.size() < max_samples_) {
      samples_.emplace_back(data, size);
      return;
    }

    // reservoir sampling: the value replaces a sample with probability max_samples / number_of_values
    // (modulo instead of a std distribution: the same samples on all platforms, the bias is negligible)
    const uint64_t index = random_() % number_of_values_;
    if (index < max_samples_) {
      samples_[index].assign(data, size);
    }
  }

  /**
   * Returns the dictionary, at most dictionary_size bytes. It can be smaller, e.g. if there are not enough samples.
   *
   * Throws std::runtime_error if there are less than MIN_NUMBER_OF_SAMPLES samples, the samples are smaller than
   * MIN_SAMPLES_SIZE or the training fails.
   */
  [[nodiscard]] std::string Train(const size_t dictionary_size = DEFAULT_DICTIONARY_SIZE) const {
    if (samples_.size() < MIN_NUMBER_OF_SAMPLES) {
      throw std::runtime_error("training the compression dictionary failed: not enough samples, " +
                               std::to_string(samples_.size()) + " samples, at least " +
                               std::to_string(MIN_NUMBER_OF_SAMPLES) + " required");
    }

    std::string samples;
    std::vector<size_t> sample_sizes;
    sample_sizes.reserve(samples_.size());
    for (const std::string& sample : samples_) {
      samples.append(sample);
      sample_sizes.push_back(sample.size());
    }
    if (samples.size() < MIN_SAMPLES_SIZE) {
      throw std::runtime_error("training the compression dictionary failed: not enough data, " +
                               std::to_string(samples.size()) + " bytes in " + std::to_string(samples_.size()) +
                               " samples, at least " + std::to_string(MIN_SAMPLES_SIZE) + " bytes required");
    }

    std::string dictionary(dictionary_size, '\0');
    const size_t size = ZDICT_trainFromBuffer(dictionary.data(), dictionary.size(), samples.data(), sample_sizes.data(),
                                              static_cast<unsigned>(sample_sizes.size()));
    if (ZDICT_isError(size) != 0U) {
      throw std::runtime_error(std::string("training the compression dictionary failed: ") + ZDICT_getErrorName(size));
    }
    dictionary.resize(size);
    return dictionary;
  }

  /** The number of values added, without empty ones. */
  [[nodiscard]] uint64_t GetNumberOfValues() const { return number_of_values_; }

  /** The number of samples kept for training, at most max_samples. */
  [[nodiscard]] size_t GetNumberOfSamples() const { return samples_.size(); }

 private:
  size_t max_samples_;
  std::mt19937_64 random_;
  uint64_t number_of_values_ = 0;
  std::vector<std::string> samples_;
};

}  // namespace keyvi::compression

#endif  // KEYVI_COMPRESSION_ZSTD_DICTIONARY_TRAINER_H_
