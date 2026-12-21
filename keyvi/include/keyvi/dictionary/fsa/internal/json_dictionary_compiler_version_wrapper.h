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
 * json_dictionary_compiler_version_wrapper.h
 *
 * Compiler for dictionaries with JSON values, the format is chosen by the parameter "value_store_version". Also the
 * helpers for the JSON formats, shared with the other JSON version wrappers.
 */

#ifndef KEYVI_DICTIONARY_FSA_INTERNAL_JSON_DICTIONARY_COMPILER_VERSION_WRAPPER_H_
#define KEYVI_DICTIONARY_FSA_INTERNAL_JSON_DICTIONARY_COMPILER_VERSION_WRAPPER_H_

#include <ostream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>

#include "keyvi/dictionary/dictionary_compiler.h"
#include "keyvi/dictionary/fsa/internal/constants.h"
#include "keyvi/dictionary/fsa/internal/v1/json_value_store.h"  // NOLINT(misc-include-cleaner): ValueStoreComponents
#include "keyvi/dictionary/fsa/internal/v2/json_value_store.h"  // NOLINT(misc-include-cleaner): ValueStoreComponents
#include "keyvi/dictionary/fsa/internal/value_store_types.h"
#include "keyvi/util/configuration.h"

namespace keyvi::dictionary::fsa::internal {

/**
 * The formats (value store types) of JSON dictionaries.
 *
 * A JSON dictionary can be written in different formats, chosen by version with the parameter "value_store_version":
 * "1" (JSON, fsa/internal/v1) or "2" (JSON_V2, fsa/internal/v2). A version always means the same format, new formats
 * get a new version.
 */

/** The format written by default */
static constexpr value_store_t DEFAULT_JSON_FORMAT = value_store_t::JSON;

/**
 * Returns the JSON format with the given version, throws std::invalid_argument for unknown versions.
 *
 * name: the name of the parameter for the error message
 */
inline fsa::internal::value_store_t JsonFormatFromVersion(const std::string& version,
                                                          const std::string_view name = VALUE_STORE_VERSION_KEY) {
  if (version == "1") {
    return fsa::internal::value_store_t::JSON;
  }
  if (version == "2") {
    return fsa::internal::value_store_t::JSON_V2;
  }
  throw std::invalid_argument("unknown " + std::string(name) + ": " + version);
}

/** Returns the version of the JSON format, throws std::invalid_argument if it is not a JSON format. */
inline std::string JsonFormatVersion(const fsa::internal::value_store_t type) {
  if (type == fsa::internal::value_store_t::JSON) {
    return "1";
  }
  // callers pass JSON formats only
  if (type == fsa::internal::value_store_t::JSON_V2) {  // GCOVR_EXCL_BR_LINE
    return "2";
  }
  throw std::invalid_argument("not a JSON format: " + std::to_string(static_cast<int>(type)));  // GCOVR_EXCL_LINE
}

/**
 * Returns the JSON format requested in params ("value_store_version", default: DEFAULT_JSON_FORMAT).
 *
 * Throws std::invalid_argument for unknown formats. Parameters that do not apply to the format are ignored
 * (e.g. compression_threshold for version 2, which compresses every value).
 */
inline fsa::internal::value_store_t JsonFormatFromParams(const keyvi::util::parameters_t& params) {
  const auto version = params.find(VALUE_STORE_VERSION_KEY);
  return version == params.end() ? DEFAULT_JSON_FORMAT : JsonFormatFromVersion(version->second);
}

/**
 * Holds a T<Type> for one of the JSON formats, the format is chosen at runtime. Empty until Emplace.
 *
 * Used by the JSON compilers and merger (e.g. JsonDictionaryCompiler) to route to the implementation of a format.
 */
template <template <fsa::internal::value_store_t> class T>
class JsonFormatVariant final {
 public:
  /** Creates the T of the given format, returns false if type is not a JSON format. */
  template <typename... Args>
  bool Emplace(const fsa::internal::value_store_t type, const Args&... args) {
    if (type == fsa::internal::value_store_t::JSON) {
      variant_.template emplace<T<fsa::internal::value_store_t::JSON>>(args...);
      return true;
    }
    if (type == fsa::internal::value_store_t::JSON_V2) {
      variant_.template emplace<T<fsa::internal::value_store_t::JSON_V2>>(args...);
      return true;
    }
    return false;
  }

  void Reset() { variant_.template emplace<std::monostate>(); }

  [[nodiscard]] bool Empty() const { return std::holds_alternative<std::monostate>(variant_); }

  /** Calls func with the T of the format, does nothing if empty. */
  template <typename F>
  void Visit(const F& func) {
    std::visit(
        [&func](auto& alternative) {
          if constexpr (!std::is_same_v<std::decay_t<decltype(alternative)>, std::monostate>) {
            func(alternative);
          }
        },
        variant_);
  }

  /** Calls func with the T of the format, does nothing if empty. */
  template <typename F>
  void Visit(const F& func) const {
    std::visit(
        [&func](const auto& alternative) {
          if constexpr (!std::is_same_v<std::decay_t<decltype(alternative)>, std::monostate>) {
            func(alternative);
          }
        },
        variant_);
  }

 private:
  std::variant<std::monostate, T<fsa::internal::value_store_t::JSON>, T<fsa::internal::value_store_t::JSON_V2>>
      variant_;
};

/**
 * Compiler for dictionaries with JSON values.
 *
 * The format is chosen by "value_store_version" (default: DEFAULT_JSON_FORMAT), the compiler routes to the compiler of
 * the format.
 */
class JsonDictionaryCompilerVersionWrapper final {
 public:
  using callback_t = DictionaryCompiler<>::callback_t;

  explicit JsonDictionaryCompilerVersionWrapper(const keyvi::util::parameters_t& params = keyvi::util::parameters_t())
      : value_store_type_(JsonFormatFromParams(params)) {
    compiler_.Emplace(value_store_type_, params);
  }

  void Add(const std::string& input_key, const std::string& value) {
    compiler_.Visit([&input_key, &value](auto& compiler) { compiler.Add(input_key, value); });
  }

  void Compile(callback_t progress_callback = nullptr, void* user_data = nullptr) {
    compiler_.Visit(
        [&progress_callback, user_data](auto& compiler) { compiler.Compile(progress_callback, user_data); });
  }

  void SetManifest(const std::string& manifest) {
    compiler_.Visit([&manifest](auto& compiler) { compiler.SetManifest(manifest); });
  }

  void SetSpecializedDictionaryProperties(const std::string& specialized_dictionary_properties) {
    compiler_.Visit([&specialized_dictionary_properties](auto& compiler) {
      compiler.SetSpecializedDictionaryProperties(specialized_dictionary_properties);
    });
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
  JsonFormatVariant<DictionaryCompiler> compiler_;
};

}  // namespace keyvi::dictionary::fsa::internal

#endif  // KEYVI_DICTIONARY_FSA_INTERNAL_JSON_DICTIONARY_COMPILER_VERSION_WRAPPER_H_
