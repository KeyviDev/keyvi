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

#ifndef KEYVI_DICTIONARY_FSA_INTERNAL_V2_JSON_ZSTD_DICTIONARY_TRAINER_H_
#define KEYVI_DICTIONARY_FSA_INTERNAL_V2_JSON_ZSTD_DICTIONARY_TRAINER_H_

#include <cstddef>
#include <cstdint>
#include <string>

#include "msgpack.hpp"

#include "keyvi/compression/zstd_dictionary_trainer.h"
#include "keyvi/dictionary/fsa/internal/v2/json_value_encoder.h"
#include "keyvi/util/configuration.h"

namespace keyvi::dictionary::fsa::internal::v2 {

/**
 * Trains a zstd dictionary for the JSON value store v2 with compression "zstd_dict" (parameter
 * "compression_dictionary") from JSON values, see compression::ZstdDictionaryTrainer.
 *
 * Values are converted to msgpack like the value store does, configured by the same parameters as the compiler (e.g.
 * "floating_point_precision"), parameters that do not apply are ignored.
 */
class JsonZstdDictionaryTrainer final {
 public:
  explicit JsonZstdDictionaryTrainer(const keyvi::util::parameters_t& params = keyvi::util::parameters_t(),
                                     // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
                                     const size_t max_samples = compression::ZstdDictionaryTrainer::DEFAULT_MAX_SAMPLES,
                                     const uint64_t seed = 0)
      : encoder_(params), trainer_(max_samples, seed) {}

  void Add(const std::string& json_value) {
    encoder_.Encode(json_value, &msgpack_buffer_);
    trainer_.Add(msgpack_buffer_.data(), msgpack_buffer_.size());
  }

  /** See compression::ZstdDictionaryTrainer::Train */
  [[nodiscard]] std::string Train(
      const size_t dictionary_size = compression::ZstdDictionaryTrainer::DEFAULT_DICTIONARY_SIZE) const {
    return trainer_.Train(dictionary_size);
  }

  [[nodiscard]] uint64_t GetNumberOfValues() const { return trainer_.GetNumberOfValues(); }

  [[nodiscard]] size_t GetNumberOfSamples() const { return trainer_.GetNumberOfSamples(); }

 private:
  JsonValueEncoder encoder_;
  compression::ZstdDictionaryTrainer trainer_;
  msgpack::sbuffer msgpack_buffer_;
};

}  // namespace keyvi::dictionary::fsa::internal::v2

#endif  // KEYVI_DICTIONARY_FSA_INTERNAL_V2_JSON_ZSTD_DICTIONARY_TRAINER_H_
