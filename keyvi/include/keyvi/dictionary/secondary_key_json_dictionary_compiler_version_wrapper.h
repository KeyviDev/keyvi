/* keyvi - A key value store.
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

/*
 * secondary_key_json_dictionary_compiler_version_wrapper.h
 *
 * Compiler for secondary key dictionaries with JSON values, the format is chosen by the parameter
 * "value_store_version" (see json_dictionary_compiler_version_wrapper.h).
 */

#ifndef KEYVI_DICTIONARY_FSA_INTERNAL_SECONDARY_KEY_JSON_DICTIONARY_COMPILER_VERSION_WRAPPER_H_
#define KEYVI_DICTIONARY_FSA_INTERNAL_SECONDARY_KEY_JSON_DICTIONARY_COMPILER_VERSION_WRAPPER_H_

#include <map>
#include <ostream>
#include <string>
#include <vector>

#include "keyvi/dictionary/dictionary_compiler.h"
#include "keyvi/dictionary/fsa/internal/json_dictionary_compiler_version_wrapper.h"
#include "keyvi/dictionary/fsa/internal/v1/json_value_store.h"  // NOLINT(misc-include-cleaner): ValueStoreComponents
#include "keyvi/dictionary/fsa/internal/v2/json_value_store.h"  // NOLINT(misc-include-cleaner): ValueStoreComponents
#include "keyvi/dictionary/fsa/internal/value_store_types.h"
#include "keyvi/dictionary/secondary_key_dictionary_compiler.h"
#include "keyvi/util/configuration.h"

namespace keyvi::dictionary::fsa::internal {

/**
 * Compiler for secondary key dictionaries with JSON values.
 *
 * The format is chosen by "value_store_version" (default: DEFAULT_JSON_FORMAT), the compiler routes to the compiler of
 * the format.
 */
class SecondaryKeyJsonDictionaryCompilerVersionWrapper final {
 public:
  using callback_t = DictionaryCompiler<>::callback_t;

  explicit SecondaryKeyJsonDictionaryCompilerVersionWrapper(
      const std::vector<std::string>& secondary_keys,
      const keyvi::util::parameters_t& params = keyvi::util::parameters_t())
      : value_store_type_(JsonFormatFromParams(params)) {
    compiler_.Emplace(value_store_type_, secondary_keys, params);
  }

  void Add(const std::string& input_key, const std::map<std::string, std::string>& meta, const std::string& value) {
    compiler_.Visit([&input_key, &meta, &value](auto& compiler) { compiler.Add(input_key, meta, value); });
  }

  void Compile(callback_t progress_callback = nullptr, void* user_data = nullptr) {
    compiler_.Visit(
        [&progress_callback, user_data](auto& compiler) { compiler.Compile(progress_callback, user_data); });
  }

  void SetManifest(const std::string& manifest) {
    compiler_.Visit([&manifest](auto& compiler) { compiler.SetManifest(manifest); });
  }

  void Write(std::ostream& stream) {
    compiler_.Visit([&stream](auto& compiler) { compiler.Write(stream); });
  }

  void WriteToFile(const std::string& filename) {
    compiler_.Visit([&filename](auto& compiler) { compiler.WriteToFile(filename); });
  }

  [[nodiscard]] fsa::internal::value_store_t GetValueStoreType() const { return value_store_type_; }

 private:
  fsa::internal::value_store_t value_store_type_;
  JsonFormatVariant<SecondaryKeyDictionaryCompiler> compiler_;
};

}  // namespace keyvi::dictionary::fsa::internal

#endif  // KEYVI_DICTIONARY_FSA_INTERNAL_SECONDARY_KEY_JSON_DICTIONARY_COMPILER_VERSION_WRAPPER_H_
