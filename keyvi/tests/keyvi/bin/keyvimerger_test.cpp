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
#include <filesystem>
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

#include "keyvi/dictionary/dictionary.h"
#include "keyvi/dictionary/dictionary_properties.h"
#include "keyvi/dictionary/dictionary_types.h"
#include "keyvi/dictionary/fsa/internal/json_dictionary_compiler_version_wrapper.h"
#include "keyvi/index/constants.h"
#include "keyvi/testing/temp_dictionary.h"

namespace keyvi::bin {

namespace {

using dictionary::fsa::internal::value_store_t;

/** a path in the temp directory that does not exist */
std::string UniquePath() {
  return (boost::filesystem::temp_directory_path() / boost::filesystem::unique_path("keyvimerger-test-%%%%-%%%%-%%%%"))
      .string();
}

/** runs keyvimerger with the given arguments, returns the exit code and the error output */
std::pair<int, std::string> RunKeyviMerger(const std::vector<std::string>& args) {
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

  return {exit_code, errors};
}

/** runs keyvimerger, checks that it fails with an error message that contains all of expected */
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void CheckKeyviMergerFails(const std::vector<std::string>& args, const std::vector<std::string>& expected) {
  const auto [exit_code, errors] = RunKeyviMerger(args);
  BOOST_CHECK_EQUAL(1, exit_code);
  BOOST_CHECK_MESSAGE(errors.starts_with("ERROR: "), "expected 'ERROR: ...', got: " << errors);
  for (const auto& message : expected) {
    BOOST_CHECK_MESSAGE(errors.find(message) != std::string::npos, "missing '" << message << "' in: " << errors);
  }
}

/** compiles a JSON dictionary in the given format */
testing::TempDictionary Compile(const value_store_t type, std::vector<std::pair<std::string, std::string>> data) {
  return testing::TempDictionary::makeTempDictionaryFromJson(
      &data, {{"value_store_version", dictionary::fsa::internal::JsonFormatVersion(type)}});
}

}  // namespace

BOOST_AUTO_TEST_SUITE(KeyviMergerTests)

BOOST_AUTO_TEST_CASE(MergeKeepsFormat) {
  for (const value_store_t type : {value_store_t::JSON, value_store_t::JSON_V2}) {
    const testing::TempDictionary input_1 = Compile(type, {{"a", R"({"x":1})"}, {"b", R"({"x":2})"}});
    const testing::TempDictionary input_2 = Compile(type, {{"b", R"({"x":3})"}, {"c", "[1,2]"}});
    const std::string output = UniquePath();

    BOOST_CHECK_EQUAL(0,
                      RunKeyviMerger({"-i", input_1.GetFileName(), "-i", input_2.GetFileName(), "-o", output}).first);
    BOOST_CHECK(dictionary::DictionaryProperties::FromFile(output).GetValueStoreType() == type);

    {
      const dictionary::Dictionary d(output);
      BOOST_CHECK_EQUAL(R"({"x":1})", d["a"]->GetValueAsString());
      BOOST_CHECK_EQUAL(R"({"x":3})", d["b"]->GetValueAsString());
      BOOST_CHECK_EQUAL("[1,2]", d["c"]->GetValueAsString());
    }
    std::filesystem::remove(output);
  }
}

BOOST_AUTO_TEST_CASE(MergeMixedFormatsFails) {
  const testing::TempDictionary json_dictionary = Compile(value_store_t::JSON, {{"a", "1"}});
  const testing::TempDictionary json2_dictionary = Compile(value_store_t::JSON_V2, {{"b", "2"}});
  const std::string& json = json_dictionary.GetFileName();
  const std::string& json2 = json2_dictionary.GetFileName();

  // the error names the format of every input
  const std::vector<std::string> expected = {"same format", json + ": JSON value_store_version 1",
                                             json2 + ": JSON value_store_version 2"};
  CheckKeyviMergerFails({"-i", json, "-i", json2, "-o", UniquePath()}, expected);
  CheckKeyviMergerFails({"-i", json2, "-i", json, "-o", UniquePath()}, expected);
}

BOOST_AUTO_TEST_CASE(MergeOtherTypesFails) {
  std::vector<std::pair<std::string, std::string>> input = {{"a", "b"}};
  const testing::TempDictionary strings(&input);
  CheckKeyviMergerFails({"-i", strings.GetFileName(), "-o", UniquePath()},
                        {strings.GetFileName() + ": not a JSON dictionary"});
}

BOOST_AUTO_TEST_CASE(MissingInputFails) {
  CheckKeyviMergerFails({"-i", UniquePath(), "-o", UniquePath()}, {"not found"});
}

BOOST_AUTO_TEST_SUITE_END()

}  // namespace keyvi::bin
