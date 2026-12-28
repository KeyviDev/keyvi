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

#ifndef KEYVI_DICTIONARY_FSA_INTERNAL_V2_JSON_VALUE_ENCODER_H_
#define KEYVI_DICTIONARY_FSA_INTERNAL_V2_JSON_VALUE_ENCODER_H_

#include <string>

#include "msgpack.hpp"

#include "keyvi/dictionary/fsa/internal/constants.h"
#include "keyvi/util/configuration.h"
#include "keyvi/util/msgpack_util.h"

namespace keyvi::dictionary::fsa::internal::v2 {

/**
 * Converts JSON values to msgpack as stored by the JSON value store (v2), configured by the value store parameters
 * ("floating_point_precision"). Parameters that do not apply are ignored.
 */
class JsonValueEncoder final {
 public:
  explicit JsonValueEncoder(const keyvi::util::parameters_t& parameters = keyvi::util::parameters_t())
      // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-array-to-pointer-decay,hicpp-no-array-decay)
      : single_precision_float_(keyvi::util::mapGet<std::string>(parameters, SINGLE_PRECISION_FLOAT_KEY, {}) ==
                                "single") {}

  /** Replaces the content of msgpack_buffer with the encoded value. */
  // NOLINTNEXTLINE(misc-include-cleaner): msgpack::sbuffer is provided by msgpack.hpp
  void Encode(const std::string& json_value, msgpack::sbuffer* msgpack_buffer) const {
    msgpack_buffer->clear();
    keyvi::util::JsonStringToMsgPack(json_value, msgpack_buffer, single_precision_float_);
  }

 private:
  bool single_precision_float_;
};

}  // namespace keyvi::dictionary::fsa::internal::v2

#endif  // KEYVI_DICTIONARY_FSA_INTERNAL_V2_JSON_VALUE_ENCODER_H_
