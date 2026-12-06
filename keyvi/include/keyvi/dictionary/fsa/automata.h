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
 * automata.h
 *
 *  Created on: May 12, 2014
 *      Author: hendrik
 */

#ifndef KEYVI_DICTIONARY_FSA_AUTOMATA_H_
#define KEYVI_DICTIONARY_FSA_AUTOMATA_H_

#include <memory>
#include <string>

#include <boost/filesystem.hpp>
#include <boost/interprocess/file_mapping.hpp>
#include <boost/interprocess/mapped_region.hpp>

#include "keyvi/dictionary/dictionary_merger_fwd.h"
#include "keyvi/dictionary/dictionary_properties.h"
#include "keyvi/dictionary/fsa/internal/constants.h"
#include "keyvi/dictionary/fsa/internal/intrinsics.h"
#include "keyvi/dictionary/fsa/internal/memory_map_flags.h"
#include "keyvi/dictionary/fsa/internal/outgoing_transitions.h"
#include "keyvi/dictionary/fsa/internal/value_store_factory.h"
#include "keyvi/dictionary/fsa/traversal/traversal_base.h"
#include "keyvi/dictionary/fsa/traversal/weighted_traversal.h"
#include "keyvi/dictionary/loading_strategy.h"

// #define ENABLE_TRACING
#include "keyvi/dictionary/util/trace.h"

namespace keyvi {
namespace dictionary {

// for friending
class SecondaryKeyDictionary;

namespace fsa {

/// TODO: refactor (split) class Automata, so there is no need for param "loadVS" and friend classes
class Automata final {
 public:
  explicit Automata(const std::string& file_name,
                    loading_strategy_types loading_strategy = loading_strategy_types::lazy)
      : Automata(std::make_shared<DictionaryProperties>(DictionaryProperties::FromFile(file_name)), loading_strategy,
                 true) {}

  explicit Automata(const std::string& file_name, const size_t offset,
                    loading_strategy_types loading_strategy = loading_strategy_types::lazy)
      : Automata(std::make_shared<DictionaryProperties>(DictionaryProperties::FromFile(file_name, offset)),
                 loading_strategy, true) {}

 private:
  explicit Automata(const dictionary_properties_t& dictionary_properties, loading_strategy_types loading_strategy,
                    const bool load_value_store)
      : dictionary_properties_(dictionary_properties) {
    boost::interprocess::file_mapping file_mapping = boost::interprocess::file_mapping(
        dictionary_properties_->GetFileName().c_str(), boost::interprocess::read_only);

    const boost::interprocess::map_options_t map_options =
        internal::MemoryMapFlags::FSAGetMemoryMapOptions(loading_strategy);

    TRACE("labels start offset: %d", dictionary_properties_->GetPersistenceOffset());
    labels_region_ = boost::interprocess::mapped_region(
        file_mapping, boost::interprocess::read_only,
        static_cast<boost::interprocess::offset_t>(dictionary_properties_->GetPersistenceOffset()),
        dictionary_properties_->GetSparseArraySize(), nullptr, map_options);

    TRACE("transitions start offset: %d", dictionary_properties_->GetTransitionsOffset());
    transitions_region_ = boost::interprocess::mapped_region(
        file_mapping, boost::interprocess::read_only,
        static_cast<boost::interprocess::offset_t>(dictionary_properties_->GetTransitionsOffset()),
        dictionary_properties_->GetTransitionsSize(), nullptr, map_options);

    const auto advise = internal::MemoryMapFlags::FSAGetMemoryMapAdvices(loading_strategy);

    labels_region_.advise(advise);
    transitions_region_.advise(advise);

    labels_ = static_cast<unsigned char*>(labels_region_.get_address());
    transitions_compact_ = static_cast<uint16_t*>(transitions_region_.get_address());

    if (load_value_store) {
      value_store_reader_.reset(
          internal::ValueStoreFactory::MakeReader(dictionary_properties_->GetValueStoreType(), &file_mapping,
                                                  dictionary_properties_->GetValueStoreProperties(), loading_strategy));
    }
  }

 public:
  Automata& operator=(Automata const&) = delete;
  Automata(const Automata& that) = delete;

  /**
   * Get the start(root) stage of the FSA
   *
   * In case of an empty FSA, returns 0.
   *
   * @return index of root state.
   */
  uint64_t GetStartState() const {
    return dictionary_properties_->GetNumberOfKeys() != 0 ? dictionary_properties_->GetStartState() : 0;
  }

  uint64_t GetNumberOfKeys() const { return dictionary_properties_->GetNumberOfKeys(); }

  bool Empty() const { return 0 == GetNumberOfKeys(); }

  size_t SparseArraySize() const { return dictionary_properties_->GetSparseArraySize(); }

  internal::value_store_t GetValueStoreType() const { return dictionary_properties_->GetValueStoreType(); }

  uint64_t TryWalkTransition(uint64_t starting_state, unsigned char c) const {
    if (labels_[starting_state + c] == c) {
      return ResolvePointer(starting_state, c);
    }
    return 0;
  }

  /**
   * Get the outgoing transitions of a state and put them into the traversal state.
   *
   * @param starting_state The state
   * @param traversal_state the traversal state to put the outgoing transitions in
   * @param payload the traversal payload
   * @param parent_weight unused for unweighted transitions
   *
   * Note: transitions are appended with push_back, Clear() keeps the capacity, so traversals do not reallocate in
   * steady state. Reserving the exact number of transitions (known from the bitmap) was measured and did not help.
   */
  template <class TransitionT, typename std::enable_if<std::is_base_of<traversal::Transition, TransitionT>::value,
                                                       traversal::Transition>::type* = nullptr>
  void GetOutGoingTransitions(uint64_t starting_state, traversal::TraversalState<TransitionT>* traversal_state,
                              traversal::TraversalPayload<TransitionT>* payload,
                              [[maybe_unused]] uint32_t parent_weight = 0) const {
    // reset the state
    traversal_state->Clear();

    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    const auto bitmap = internal::OutgoingTransitionsBitmap(labels_ + starting_state);

    uint32_t first_symbol_of_word = 0;
    for (uint64_t bits : bitmap) {
      for (; bits != 0; bits &= bits - 1) {
        const auto symbol = static_cast<unsigned char>(first_symbol_of_word + internal::CountTrailingZeros64(bits));
        traversal_state->Add(ResolvePointer(starting_state, symbol), symbol, payload);
      }
      first_symbol_of_word += 64;
    }

    // post, e.g. sort transitions
    TRACE("postprocess transitions");
    traversal_state->PostProcess(payload);
  }

  /**
   * Get the outgoing transitions of a state including their inner weights and put them into the traversal state.
   *
   * @param starting_state The state
   * @param traversal_state the traversal state to put the outgoing transitions in
   * @param payload the traversal payload
   * @param parent_weight the weight to use for transitions without an inner weight
   */
  template <class TransitionT,
            typename std::enable_if<std::is_base_of<traversal::WeightedTransition, TransitionT>::value,
                                    traversal::WeightedTransition>::type* = nullptr>
  void GetOutGoingTransitions(uint64_t starting_state, traversal::TraversalState<TransitionT>* traversal_state,
                              traversal::TraversalPayload<TransitionT>* payload, uint32_t parent_weight) const {
    // reset the state
    traversal_state->Clear();

    // NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic)
    const auto bitmap = internal::OutgoingTransitionsBitmap(labels_ + starting_state);

    uint32_t first_symbol_of_word = 0;
    for (uint64_t bits : bitmap) {
      for (; bits != 0; bits &= bits - 1) {
        const auto symbol = static_cast<unsigned char>(first_symbol_of_word + internal::CountTrailingZeros64(bits));
        const uint64_t child_state = ResolvePointer(starting_state, symbol);
        const uint32_t weight = GetInnerWeight(child_state);
        traversal_state->Add(child_state, weight != 0 ? weight : parent_weight, symbol, payload);
      }
      first_symbol_of_word += 64;
    }

    // post, e.g. sort transitions
    TRACE("postprocess transitions");
    traversal_state->PostProcess(payload);
  }

  bool IsFinalState(uint64_t state_to_check) const {
    if (labels_[state_to_check + FINAL_OFFSET_TRANSITION] == FINAL_OFFSET_CODE) {
      return true;
    }
    return false;
  }

  uint64_t GetStateValue(uint64_t state) const {
    return keyvi::util::decodeVarShort(transitions_compact_ + state + FINAL_OFFSET_TRANSITION);
  }

  uint32_t GetInnerWeight(uint64_t state) const {
    if (labels_[state + INNER_WEIGHT_TRANSITION_COMPACT] != 0) {
      return 0;
    }

    return (transitions_compact_[state + INNER_WEIGHT_TRANSITION_COMPACT]);
  }

  uint32_t GetWeight(uint64_t state) const {
    assert(value_store_reader_);
    return value_store_reader_->GetWeight(state);
  }

  internal::IValueStoreReader::attributes_t GetValueAsAttributeVector(uint64_t state_value) const {
    assert(value_store_reader_);
    return value_store_reader_->GetValueAsAttributeVector(state_value);
  }

  std::string GetValueAsString(uint64_t state_value) const {
    assert(value_store_reader_);
    return value_store_reader_->GetValueAsString(state_value);
  }

  std::string GetRawValueAsString(uint64_t state_value) const {
    assert(value_store_reader_);
    return value_store_reader_->GetRawValueAsString(state_value);
  }

  std::string GetMsgPackedValueAsString(uint64_t state_value,
                                        const compression::CompressionAlgorithm compression_algorithm =
                                            compression::CompressionAlgorithm::NO_COMPRESSION) const {
    assert(value_store_reader_);
    return value_store_reader_->GetMsgPackedValueAsString(state_value, compression_algorithm);
  }

  [[nodiscard]] std::string GetStatistics() const { return dictionary_properties_->GetStatistics(); }

  [[nodiscard]] const std::string& GetManifest() const { return dictionary_properties_->GetManifest(); }

  [[nodiscard]] uint64_t GetVersion() const { return dictionary_properties_->GetVersion(); }

 private:
  dictionary_properties_t dictionary_properties_;
  std::unique_ptr<internal::IValueStoreReader> value_store_reader_;
  boost::interprocess::mapped_region labels_region_;
  boost::interprocess::mapped_region transitions_region_;
  unsigned char* labels_;
  uint16_t* transitions_compact_;

  template <keyvi::dictionary::fsa::internal::value_store_t>
  friend class keyvi::dictionary::DictionaryMerger;

  internal::IValueStoreReader* GetValueStore() const {
    assert(value_store_reader_);
    return value_store_reader_.get();
  }

  inline uint64_t ResolvePointer(uint64_t starting_state, unsigned char c) const {
    uint16_t pt = le16toh(transitions_compact_[starting_state + c]);
    uint64_t resolved_ptr;

    if ((pt & 0xC000) == 0xC000) {
      TRACE("Compact Transition uint16 absolute");

      resolved_ptr = pt & 0x3FFF;
      TRACE("Compact Transition after resolve %d", resolved_ptr);
      return resolved_ptr;
    }

    if (pt & 0x8000) {
      TRACE("Compact Transition overflow %d (from %d) starting from %d", pt, starting_state + c, starting_state);

      // clear the first bit
      pt &= 0x7FFF;
      size_t overflow_bucket;
      TRACE("Compact Transition overflow bucket %d", pt);

      overflow_bucket = (pt >> 4) + starting_state + c - COMPACT_SIZE_WINDOW;

      TRACE("Compact Transition found overflow bucket %d", overflow_bucket);

      resolved_ptr = keyvi::util::decodeVarShort(transitions_compact_ + overflow_bucket);
      resolved_ptr = (resolved_ptr << 3) + (pt & 0x7);

      if (pt & 0x8) {
        // relative coding
        resolved_ptr = (starting_state + c) - resolved_ptr + COMPACT_SIZE_WINDOW;
      }

    } else {
      TRACE("Compact Transition uint16 transition %d", pt);
      resolved_ptr = (starting_state + c) - pt + COMPACT_SIZE_WINDOW;
    }

    TRACE("Compact Transition after resolve %d", resolved_ptr);
    return resolved_ptr;
  }

  friend class keyvi::dictionary::SecondaryKeyDictionary;

  [[nodiscard]] const dictionary_properties_t& GetDictionaryProperties() const { return dictionary_properties_; }
};

// shared pointer
typedef std::shared_ptr<const Automata> automata_t;

} /* namespace fsa */
} /* namespace dictionary */
} /* namespace keyvi */

#endif  // KEYVI_DICTIONARY_FSA_AUTOMATA_H_
