/* keyvi - A key value store.
 *
 * Copyright 2025 Hendrik Muhs<hendrik.muhs@gmail.com>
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

#include <zdict.h>
#include <zstd.h>

#include <string>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "keyvi/compression/zstd_dict_compression_strategy.h"

namespace keyvi {
namespace compression {

BOOST_AUTO_TEST_SUITE(ZstdDictCompressionStrategyTests)

namespace {

/** a zstd dictionary trained on "the quick brown fox jumps over the lazy dog <i>" */
std::string TrainDictionary() {
  std::string samples;
  std::vector<size_t> sample_sizes;
  for (int i = 0; i < 200; ++i) {
    const std::string sample = "the quick brown fox jumps over the lazy dog " + std::to_string(i);
    samples.append(sample);
    sample_sizes.push_back(sample.size());
  }

  std::string dictionary(4096, '\0');
  const size_t size = ZDICT_trainFromBuffer(dictionary.data(), dictionary.size(), samples.data(), sample_sizes.data(),
                                            static_cast<unsigned>(sample_sizes.size()));
  BOOST_REQUIRE(ZSTD_isError(size) == 0U);
  dictionary.resize(size);
  return dictionary;
}

}  // namespace

BOOST_AUTO_TEST_CASE(CompressAndDecompress) {
  const std::string dict = TrainDictionary();

  ZstdDictCompressionStrategy strategy(dict);

  const std::string input = "the quick brown fox jumps over the lazy dog 42";
  auto compressed = strategy.CompressWithCode(input);

  BOOST_CHECK_EQUAL(static_cast<unsigned char>(compressed[0]), ZSTD_DICT_COMPRESSION);

  auto decompressed = strategy.DecompressWithCode(compressed.data(), compressed.size());
  BOOST_CHECK_EQUAL(input, decompressed);
}

BOOST_AUTO_TEST_CASE(DecompressionOnly) {
  const std::string dict = TrainDictionary();

  ZstdDictCompressionStrategy strategy(dict);
  const std::string input = "the quick brown fox jumps over the lazy dog 42";
  const std::string compressed = strategy.CompressWithCode(input);

  // references the dictionary
  ZstdDictCompressionStrategy decompressor(dict.data(), dict.size());
  BOOST_CHECK_EQUAL(input, decompressor.DecompressWithCode(compressed.data(), compressed.size()));
  BOOST_CHECK_THROW(decompressor.CompressWithCode(input), std::logic_error);
}

BOOST_AUTO_TEST_CASE(CompressedSmallerThanPlainZstd) {
  const std::string dict = TrainDictionary();

  ZstdDictCompressionStrategy dict_strategy(dict);

  const std::string input = "the quick brown fox jumps over the lazy dog 99";

  buffer_t dict_buf;
  dict_strategy.CompressWithCode(&dict_buf, input.data(), input.size());

  buffer_t plain_buf;
  plain_buf.resize(ZSTD_compressBound(input.size()) + 1);
  const size_t plain_size =
      ZSTD_compress(plain_buf.data(), plain_buf.size(), input.data(), input.size(), DEFAULT_ZSTD_COMPRESSION_LEVEL);

  BOOST_CHECK(dict_buf.size() <= plain_size + 1);
}

BOOST_AUTO_TEST_CASE(EmptyInput) {
  const std::string dict = TrainDictionary();

  ZstdDictCompressionStrategy strategy(dict);

  const std::string input;
  auto compressed = strategy.CompressWithCode(input);
  auto decompressed = strategy.DecompressWithCode(compressed.data(), compressed.size());
  BOOST_CHECK_EQUAL(input, decompressed);
}

BOOST_AUTO_TEST_CASE(Name) {
  const std::string dict = TrainDictionary();

  const ZstdDictCompressionStrategy strategy(dict);
  BOOST_CHECK_EQUAL("zstd_dict", strategy.name());
  BOOST_CHECK_EQUAL(4, strategy.GetFileVersionMin());
  // frames are stored without the zstd magic number
  BOOST_CHECK_EQUAL(std::string("\x28\xb5\x2f\xfd"), strategy.GetFramePrefix());
}

BOOST_AUTO_TEST_CASE(CompressWithAndWithoutCode) {
  const std::string dict = TrainDictionary();

  ZstdDictCompressionStrategy strategy(dict);

  const std::string input = "the quick brown fox jumps over the lazy dog 42";
  const std::string with_code = strategy.CompressWithCode(input);
  const std::string plain = strategy.Compress(input);

  BOOST_CHECK_EQUAL(with_code.substr(1), plain);
  BOOST_CHECK_EQUAL(input, strategy.DecompressWithCode(with_code.data(), with_code.size()));
  BOOST_CHECK_EQUAL(input, strategy.Decompress(plain.data(), plain.size()));
}

BOOST_AUTO_TEST_CASE(DecompressInvalidInput) {
  const std::string dict = TrainDictionary();

  ZstdDictCompressionStrategy strategy(dict);

  const std::string input = "the quick brown fox jumps over the lazy dog 42";

  // empty buffer
  BOOST_CHECK_THROW(strategy.DecompressWithCode(input.data(), 0), std::invalid_argument);

  // other compression code
  std::string wrong_code = strategy.CompressWithCode(input);
  wrong_code[0] = static_cast<char>(ZSTD_COMPRESSION);
  BOOST_CHECK_THROW(strategy.DecompressWithCode(wrong_code.data(), wrong_code.size()), std::invalid_argument);

  // compression code only, no frame
  const std::string code_only(1, static_cast<char>(ZSTD_DICT_COMPRESSION));
  BOOST_CHECK_THROW(strategy.DecompressWithCode(code_only.data(), code_only.size()), std::runtime_error);

  // garbage
  BOOST_CHECK_THROW(strategy.Decompress(input.data(), input.size()), std::runtime_error);
}

BOOST_AUTO_TEST_SUITE_END()

}  // namespace compression
}  // namespace keyvi
