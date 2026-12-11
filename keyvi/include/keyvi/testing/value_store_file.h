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

/*
 * value_store_file.h
 *
 * Utility for value store unit tests: a value store file that is opened for reading and removed on destruction.
 */

#ifndef KEYVI_TESTING_VALUE_STORE_FILE_H_
#define KEYVI_TESTING_VALUE_STORE_FILE_H_

#include <filesystem>
#include <fstream>
#include <ios>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

#include <boost/filesystem/operations.hpp>
#include <boost/filesystem/path.hpp>
#include <boost/interprocess/file_mapping.hpp>

#include "keyvi/dictionary/fsa/internal/constants.h"
#include "keyvi/dictionary/fsa/internal/value_store_properties.h"
#include "keyvi/dictionary/loading_strategy.h"
#include "keyvi/util/configuration.h"

namespace keyvi::testing {

/** parameters for a value store in unit tests: temp directory, 10MB memory limit and the given extra parameters */
inline keyvi::util::parameters_t ValueStoreParams(const keyvi::util::parameters_t& extra = {}) {
  keyvi::util::parameters_t params = {{TEMPORARY_PATH_KEY, std::filesystem::temp_directory_path().string()},
                                      {"memory_limit_mb", "10"}};
  for (const auto& [key, value] : extra) {
    params[key] = value;
  }
  return params;
}

/** a path in the temp directory that does not exist */
inline std::string UniqueValueStorePath() {
  return (std::filesystem::temp_directory_path() /
          boost::filesystem::unique_path("value-store-unit-test-%%%%-%%%%-%%%%-%%%%").string())
      .string();
}

/**
 * A value store file, opened for reading with ReaderT. The file is removed on destruction.
 */
template <typename ReaderT>
class ValueStoreFile final {
 public:
  /** takes ownership of an existing value store file */
  explicit ValueStoreFile(std::string filename)
      : filename_(std::move(filename)),
        file_mapping_(filename_.c_str(), boost::interprocess::read_only),
        properties_(ReadProperties(filename_)) {}

  /** writes the value store to a new file */
  template <typename ValueStoreT>
  static ValueStoreFile Write(ValueStoreT* value_store) {
    const std::string filename = UniqueValueStorePath();
    {
      std::ofstream out_stream(filename, std::ios::binary);
      value_store->Write(out_stream);
    }
    return ValueStoreFile(filename);
  }

  ValueStoreFile(const ValueStoreFile&) = delete;
  ValueStoreFile& operator=(const ValueStoreFile&) = delete;
  ValueStoreFile(ValueStoreFile&& other) = delete;
  ValueStoreFile& operator=(ValueStoreFile&&) = delete;

  ~ValueStoreFile() {
    std::error_code error;
    std::filesystem::remove(filename_, error);
  }

  [[nodiscard]] const std::string& GetFileName() const { return filename_; }

  [[nodiscard]] const dictionary::fsa::internal::ValueStoreProperties& GetProperties() const { return properties_; }

  std::unique_ptr<ReaderT> OpenReader() {
    return std::make_unique<ReaderT>(&file_mapping_, properties_, dictionary::loading_strategy_types::lazy);
  }

 private:
  std::string filename_;
  boost::interprocess::file_mapping file_mapping_;
  dictionary::fsa::internal::ValueStoreProperties properties_;

  static dictionary::fsa::internal::ValueStoreProperties ReadProperties(const std::string& filename) {
    std::ifstream in_stream(filename, std::ios::binary);
    return dictionary::fsa::internal::ValueStoreProperties::FromJson(in_stream);
  }
};

}  // namespace keyvi::testing

#endif  // KEYVI_TESTING_VALUE_STORE_FILE_H_
