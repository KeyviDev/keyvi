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
