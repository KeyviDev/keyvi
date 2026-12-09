/* * keyvi - A key value store.
 *
 * Copyright 2015 Hendrik Muhs<hendrik.muhs@gmail.com>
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
 * weighted_traversal.h
 *
 *  Created on: Nov 17, 2015
 *      Author: hendrik
 */

#ifndef KEYVI_DICTIONARY_FSA_TRAVERSAL_WEIGHTED_TRAVERSAL_H_
#define KEYVI_DICTIONARY_FSA_TRAVERSAL_WEIGHTED_TRAVERSAL_H_

#include <cstdint>
#include <iterator>
#include <utility>

#include <boost/sort/spinsort/spinsort.hpp>

#include "keyvi/dictionary/fsa/traversal/traversal_base.h"

// #define ENABLE_TRACING
#include "keyvi/dictionary/util/trace.h"

namespace keyvi {
namespace dictionary {
namespace fsa {
namespace traversal {

struct WeightedTransition {
  WeightedTransition(uint64_t s, uint32_t w, unsigned char l) : state(s), weight(w), label(l) {}

  uint64_t state;
  uint32_t weight;
  unsigned char label;
};

static bool WeightedTransitionCompare(const WeightedTransition& a, const WeightedTransition& b) {
  TRACE("compare %d %d", a.weight, b.weight);

  return a.weight > b.weight;
}

template <>
struct TraversalPayload<WeightedTransition> {
  size_t current_depth;
  uint32_t min_weight = 0;
};

template <>
inline void TraversalState<WeightedTransition>::Add(uint64_t s, uint32_t weight, unsigned char l,
                                                    TraversalPayload<WeightedTransition>* payload) {
  if (weight >= payload->min_weight) {
    traversal_state_payload.transitions.push_back(WeightedTransition(s, weight, l));
  }
}

// a replay of real query tokens over five vocabulary dictionaries, with the edit distances of a
// spelling correction, holds 39 percent of the calls at 2 transitions, 78 percent at 6 or less and
// 96 percent at 16 or less.
// over those weight sequences the insertion sort stays cheaper than boost::sort::spinsort up to 48
// transitions, and the mean cost is flat from 16 upwards, so 16 keeps the quadratic part short
static constexpr size_t INSERTION_SORT_LIMIT = 16;

// a stable insertion sort of the transitions by weight, descending.
// it sorts in place and skips the entry cost of boost::sort::spinsort, which an input of this size
// pays on every call.
// on a range that already descends it does one comparison per transition and no move
template <typename iterator_t>
inline void InsertionSortTransitionsByWeight(const iterator_t first, const iterator_t last) {
  if (first == last) {
    return;
  }

  for (iterator_t i = std::next(first); i != last; ++i) {
    const auto transition = *i;
    iterator_t position = i;
    while (position != first && std::prev(position)->weight < transition.weight) {
      *position = *std::prev(position);
      --position;
    }
    *position = transition;
  }
}

template <>
inline void TraversalState<WeightedTransition>::PostProcess(TraversalPayload<WeightedTransition>* payload) {
  auto& transitions = traversal_state_payload.transitions;

  // sort by weight, stable: transitions with equal weight keep their order (ascending label). Most states have only a
  // few transitions, 0 to 2 are handled directly, spinsort sorts small ranges in place without allocating memory
  if (transitions.size() < 2) {
    return;
  }
  if (transitions.size() == 2) {
    if (WeightedTransitionCompare(transitions[1], transitions[0])) {
      std::swap(transitions[0], transitions[1]);
    }
    return;
  }
  if (transitions.size() <= INSERTION_SORT_LIMIT) {
    InsertionSortTransitionsByWeight(transitions.begin(), transitions.end());
    return;
  }
  boost::sort::spinsort(transitions.begin(), transitions.end(), WeightedTransitionCompare);
}

template <>
inline uint32_t TraversalState<WeightedTransition>::GetNextInnerWeight() const {
  return traversal_state_payload.transitions[traversal_state_payload.position].weight;
}

} /* namespace traversal */
} /* namespace fsa */
} /* namespace dictionary */
} /* namespace keyvi */

#endif  // KEYVI_DICTIONARY_FSA_TRAVERSAL_WEIGHTED_TRAVERSAL_H_
