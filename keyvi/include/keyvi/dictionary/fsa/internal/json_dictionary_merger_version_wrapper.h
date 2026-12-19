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
 * json_dictionary_merger_version_wrapper.h
 *
 * Merger for dictionaries with JSON values, the merged dictionary has the format of the inputs (see
 * json_dictionary_compiler_version_wrapper.h).
 */

#ifndef KEYVI_DICTIONARY_FSA_INTERNAL_JSON_DICTIONARY_MERGER_VERSION_WRAPPER_H_
#define KEYVI_DICTIONARY_FSA_INTERNAL_JSON_DICTIONARY_MERGER_VERSION_WRAPPER_H_

#include <optional>
#include <ostream>
#include <stdexcept>
#include <string>
#include <utility>

#include "keyvi/dictionary/dictionary_merger.h"
#include "keyvi/dictionary/dictionary_properties.h"
#include "keyvi/dictionary/fsa/internal/constants.h"
#include "keyvi/dictionary/fsa/internal/json_dictionary_compiler_version_wrapper.h"
#include "keyvi/dictionary/fsa/internal/v1/json_value_store.h"  // NOLINT(misc-include-cleaner): ValueStoreComponents
#include "keyvi/dictionary/fsa/internal/v2/json_value_store.h"  // NOLINT(misc-include-cleaner): ValueStoreComponents
#include "keyvi/dictionary/fsa/internal/value_store_types.h"
#include "keyvi/util/configuration.h"

namespace keyvi::dictionary::fsa::internal {

/**
 * Merger for dictionaries with JSON values, the merged dictionary has the format of the inputs.
 *
 * The format is determined by the first input that is added successfully, all inputs must have the same format.
 * Without inputs, the merged dictionary has the default format (DEFAULT_JSON_FORMAT). "value_store_version" does not
 * apply, it is ignored.
 */
class JsonDictionaryMergerVersionWrapper final {
 public:
  explicit JsonDictionaryMergerVersionWrapper(keyvi::util::parameters_t params = keyvi::util::parameters_t())
      : params_(std::move(params)) {}

  void Add(const std::string& filename) {
    const fsa::internal::value_store_t type = DictionaryProperties::FromFile(filename).GetValueStoreType();
    if (!value_store_type_) {
      if (!Create(type)) {
        throw std::invalid_argument(filename + ": " + FormatDescription(type));
      }
      try {
        merger_.Visit([&filename](auto& merger) { merger.Add(filename); });
      } catch (...) {
        // the format is only set by a successful Add, a failing input does not determine the format
        merger_.Reset();
        value_store_type_.reset();
        throw;
      }
      return;
    }
    if (type != *value_store_type_) {
      throw std::invalid_argument("all inputs must be JSON dictionaries of the same format, " + filename + ": " +
                                  FormatDescription(type) + ", expected " + FormatDescription(*value_store_type_));
    }
    merger_.Visit([&filename](auto& merger) { merger.Add(filename); });
  }

  void SetManifest(const std::string& manifest) {
    // can be called before the first Add
    manifest_ = manifest;
    merger_.Visit([&manifest](auto& merger) { merger.SetManifest(manifest); });
  }

  void Merge() {
    CreateIfNeeded();
    merger_.Visit([](auto& merger) { merger.Merge(); });
  }

  void Merge(const std::string& filename) {
    CreateIfNeeded();
    merger_.Visit([&filename](auto& merger) { merger.Merge(filename); });
  }

  void Write(std::ostream& stream) {
    if (merger_.Empty()) {
      throw merger_exception("not merged yet");
    }
    merger_.Visit([&stream](auto& merger) { merger.Write(stream); });
  }

  void WriteToFile(const std::string& filename) {
    if (merger_.Empty()) {
      throw merger_exception("not merged yet");
    }
    merger_.Visit([&filename](auto& merger) { merger.WriteToFile(filename); });
  }

  [[nodiscard]] const MergeStats& GetStats() const {
    const MergeStats* stats = &no_stats_;
    merger_.Visit([&stats](const auto& merger) { stats = &merger.GetStats(); });
    return *stats;
  }

  /** The format of the merged dictionary: the format of the inputs, the default before the first successful Add. */
  [[nodiscard]] fsa::internal::value_store_t GetValueStoreType() const {
    return value_store_type_.value_or(DEFAULT_JSON_FORMAT);
  }

 private:
  keyvi::util::parameters_t params_;
  std::optional<std::string> manifest_;
  std::optional<fsa::internal::value_store_t> value_store_type_;
  JsonFormatVariant<DictionaryMerger> merger_;
  MergeStats no_stats_;

  /** creates the merger for the given format, false if it is not a JSON format */
  bool Create(const fsa::internal::value_store_t type) {
    if (!merger_.Emplace(type, params_)) {
      return false;
    }
    value_store_type_ = type;
    if (manifest_) {
      merger_.Visit([this](auto& merger) { merger.SetManifest(*manifest_); });
    }
    return true;
  }

  /** the format for error messages */
  static std::string FormatDescription(const fsa::internal::value_store_t type) {
    if (type == fsa::internal::value_store_t::JSON || type == fsa::internal::value_store_t::JSON_V2) {
      return std::string(VALUE_STORE_VERSION_KEY) + " " + JsonFormatVersion(type);
    }
    return "not a JSON dictionary";
  }

  void CreateIfNeeded() {
    if (!value_store_type_) {
      Create(DEFAULT_JSON_FORMAT);
    }
  }
};

}  // namespace keyvi::dictionary::fsa::internal

#endif  // KEYVI_DICTIONARY_FSA_INTERNAL_JSON_DICTIONARY_MERGER_VERSION_WRAPPER_H_
