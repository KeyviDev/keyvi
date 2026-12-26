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
 * temp_path.h
 *
 * Utility for unit tests: unique paths in the temp directory.
 */

#ifndef KEYVI_TESTING_TEMP_PATH_H_
#define KEYVI_TESTING_TEMP_PATH_H_

#include <filesystem>
#include <string>

#include <boost/filesystem/operations.hpp>

namespace keyvi::testing {

/** a path in the temp directory that does not exist */
inline std::string UniqueTempPath() {
  return (std::filesystem::temp_directory_path() /
          boost::filesystem::unique_path("keyvi-unit-test-%%%%-%%%%-%%%%-%%%%").string())
      .string();
}

}  // namespace keyvi::testing

#endif  // KEYVI_TESTING_TEMP_PATH_H_
