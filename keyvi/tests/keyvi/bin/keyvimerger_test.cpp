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

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include <boost/asio/io_context.hpp>
#include <boost/filesystem.hpp>
#include <boost/process/v2/process.hpp>
#include <boost/process/v2/stdio.hpp>
#include <boost/test/unit_test.hpp>

#include "keyvi/index/constants.h"
#include "keyvi/testing/temp_dictionary.h"

namespace keyvi::bin {

namespace {

/** a path in the temp directory that does not exist */
std::string UniquePath() {
  return (boost::filesystem::temp_directory_path() / boost::filesystem::unique_path("keyvimerger-test-%%%%-%%%%-%%%%"))
      .string();
}

/** runs keyvimerger, checks that it fails with an error message that contains expected */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void CheckKeyviMergerFails(const std::vector<std::string>& args, const std::string& expected) {
  boost::filesystem::path path{std::getenv("KEYVI_UNITTEST_BASEPATH")};  // NOLINT(concurrency-mt-unsafe)
  path /= DEFAULT_KEYVIMERGER_BIN;  // NOLINT(cppcoreguidelines-pro-bounds-array-to-pointer-decay,hicpp-no-array-decay)
  BOOST_REQUIRE(boost::filesystem::is_regular_file(path));

  // the error output goes to a file, read after the process exited: reading from a pipe is not reliable on macOS
  const std::string errors_file = UniquePath();
  boost::asio::io_context ctx;
  boost::process::v2::process process(
      ctx, path.string(), args,
      boost::process::v2::process_stdio{
          .in = nullptr, .out = nullptr, .err = boost::process::v2::filesystem::path(errors_file)});
  const int exit_code = process.wait();

  std::ifstream errors_stream(errors_file);
  const std::string errors{std::istreambuf_iterator<char>(errors_stream), std::istreambuf_iterator<char>()};
  errors_stream.close();
  boost::filesystem::remove(errors_file);

  BOOST_CHECK_EQUAL(1, exit_code);
  BOOST_CHECK_MESSAGE(errors.rfind("ERROR: ", 0) == 0 && errors.find(expected) != std::string::npos,
                      "expected 'ERROR: ..." << expected << "...', got: " << errors);
}

}  // namespace

BOOST_AUTO_TEST_SUITE(KeyviMergerTests)

BOOST_AUTO_TEST_CASE(MergeOtherTypesFails) {
  std::vector<std::pair<std::string, std::string>> input = {{"a", "b"}};
  const testing::TempDictionary strings(&input);
  CheckKeyviMergerFails({"-i", strings.GetFileName(), "-o", UniquePath()}, "same type");
}

BOOST_AUTO_TEST_CASE(MissingInputFails) {
  CheckKeyviMergerFails({"-i", UniquePath(), "-o", UniquePath()}, "not found");
}

BOOST_AUTO_TEST_SUITE_END()

}  // namespace keyvi::bin
