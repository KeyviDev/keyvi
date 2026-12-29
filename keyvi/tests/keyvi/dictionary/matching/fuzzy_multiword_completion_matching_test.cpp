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

#include "keyvi/dictionary/matching/fuzzy_multiword_completion_matching.h"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "keyvi/dictionary/dictionary.h"
#include "keyvi/dictionary/fsa/codepoint_state_traverser.h"
#include "keyvi/dictionary/fsa/traverser_types.h"
#include "keyvi/dictionary/fsa/zip_state_traverser.h"
#include "keyvi/testing/temp_dictionary.h"

namespace keyvi::dictionary::matching {

namespace {

using matcher_t = FuzzyMultiwordCompletionMatching<>;
using multi_matcher_t =
    FuzzyMultiwordCompletionMatching<fsa::CodePointStateTraverser<fsa::ZipStateTraverser<fsa::WeightedStateTraverser>>>;
using test_data_t = std::vector<std::pair<std::string, uint32_t>>;

template <class MatcherT>
std::vector<std::string> CollectMatches(MatcherT matcher) {
  std::vector<std::string> matches;
  if (matcher.FirstMatch()) {
    matches.push_back(matcher.FirstMatch()->GetMatchedString());
  }
  for (match_t m = matcher.NextMatch(); m; m = matcher.NextMatch()) {
    matches.push_back(m->GetMatchedString());
  }
  return matches;
}

void CheckMatches(test_data_t test_data, const std::string& query, const int32_t max_edit_distance,
                  const size_t minimum_exact_prefix, const std::vector<std::string>& expected) {
  BOOST_TEST_CONTEXT("query: [" << query << "] exact prefix: " << minimum_exact_prefix) {
    const testing::TempDictionary dictionary(&test_data);

    const auto single =
        CollectMatches(matcher_t::FromSingleFsa(dictionary.GetFsa(), query, max_edit_distance, minimum_exact_prefix));
    BOOST_TEST(single == expected, boost::test_tools::per_element());

    // a 2nd dictionary without matches
    test_data_t other_data = {{"zzzzzzzzzzzz", 1}};
    const testing::TempDictionary other_dictionary(&other_data);
    const auto multiple = CollectMatches(multi_matcher_t::FromMulipleFsas(
        {dictionary.GetFsa(), other_dictionary.GetFsa()}, query, max_edit_distance, minimum_exact_prefix));
    BOOST_TEST(multiple == expected, boost::test_tools::per_element());
  }
}

}  // namespace

BOOST_AUTO_TEST_SUITE(FuzzyMultiwordCompletionMatchingTests)

BOOST_AUTO_TEST_CASE(exact_prefix_reordered_tokens) {
  // the lookup key has the tokens in bag-of-words order
  const test_data_t test_data = {{"80s action heros\x1b"
                                  "action heros 80s",
                                  72},
                                 {"80s back", 1}};

  for (const size_t minimum_exact_prefix : {0, 1, 2, 3}) {
    CheckMatches(test_data, "80s action he", 1, minimum_exact_prefix, {"action heros 80s"});
    CheckMatches(test_data, "action 80s he", 1, minimum_exact_prefix, {"action heros 80s"});
    CheckMatches(test_data, "acton 80s he", 1, minimum_exact_prefix, {"action heros 80s"});
  }
}

BOOST_AUTO_TEST_CASE(exact_prefix_multiple_tokens) {
  // the exact prefix contains 1 or more token boundaries
  const test_data_t test_data = {{"80s action heros\x1b"
                                  "action heros 80s",
                                  72},
                                 {"80s action\x1b"
                                  "action 80s",
                                  5}};

  for (const size_t minimum_exact_prefix : {4, 6, 11, 13}) {
    CheckMatches(test_data, "action 80s he", 1, minimum_exact_prefix, {"action heros 80s"});
  }
}

BOOST_AUTO_TEST_CASE(exact_prefix_returns_only_keys) {
  // the 2 spaces create an empty token, which is sorted to the front: " 80 action "
  const test_data_t test_data = {{"80s action heros", 72}, {"80s action film", 43}};

  CheckMatches(test_data, "80  action ", 3, 2, {});
}

BOOST_AUTO_TEST_CASE(exact_prefix_non_ascii) {
  const test_data_t test_data = {{"öl über alles", 10}};

  for (const size_t minimum_exact_prefix : {0, 1, 2, 4}) {
    CheckMatches(test_data, "über öl al", 0, minimum_exact_prefix, {"öl über alles"});
  }
}

BOOST_AUTO_TEST_CASE(exact_prefix_full_query) {
  const test_data_t test_data = {{"a b c", 10}, {"a b cd", 20}};

  CheckMatches(test_data, "b a c", 0, 5, {"a b c", "a b cd"});
  // longer than the query
  CheckMatches(test_data, "b a c", 0, 6, {});
}

BOOST_AUTO_TEST_CASE(exact_prefix_is_a_key) {
  // "ab" is a key, but not a match for the longer query
  const test_data_t test_data = {{"ab", 10}, {"abcdef", 20}};

  CheckMatches(test_data, "abcdef", 1, 2, {"abcdef"});
}

BOOST_AUTO_TEST_CASE(key_shorter_than_query) {
  // completion adds to the query, a shorter key must be within the edit distance
  const test_data_t test_data = {{"80s", 10}, {"80s bbq", 20}};

  for (const size_t minimum_exact_prefix : {0, 2}) {
    CheckMatches(test_data, "80s", 0, minimum_exact_prefix, {"80s", "80s bbq"});
    CheckMatches(test_data, "80s bb", 0, minimum_exact_prefix, {"80s bbq"});
    CheckMatches(test_data, "80s bb", 2, minimum_exact_prefix, {"80s bbq"});
    CheckMatches(test_data, "80s bb", 3, minimum_exact_prefix, {"80s", "80s bbq"});
  }
}

BOOST_AUTO_TEST_CASE(key_shorter_than_query_multiword_separator) {
  const test_data_t test_data = {{"a\x1b"
                                  "a",
                                  10},
                                 {"action\x1b"
                                  "action",
                                  20}};

  CheckMatches(test_data, "action", 2, 0, {"action"});
}

BOOST_AUTO_TEST_CASE(empty_query) {
  test_data_t test_data = {{"a", 10}, {"action", 20}};
  const testing::TempDictionary dictionary(&test_data);

  for (const int32_t max_edit_distance : {0, 2}) {
    auto matcher = matcher_t::FromSingleFsa(dictionary.GetFsa(), "", max_edit_distance);
    for (const std::string expected : {"a", "action"}) {
      const match_t m = matcher.NextMatch();
      BOOST_REQUIRE(m);
      BOOST_TEST(m->GetMatchedString() == expected);
      BOOST_TEST(m->GetScore() == 0);
    }
    BOOST_TEST(!matcher.NextMatch());
  }
}

BOOST_AUTO_TEST_SUITE_END()

}  // namespace keyvi::dictionary::matching
