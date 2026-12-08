//
// keyvi - A key value store.
//
// Copyright 2015 Hendrik Muhs<hendrik.muhs@gmail.com>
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

/*
 * bit_vector_test.cpp
 *
 *  Created on: May 2, 2014
 *      Author: hendrik
 */

#define BITVECTOR_UNIT_TEST

#include <cstdint>
#include <random>
#include <vector>

#include <boost/test/unit_test.hpp>

#include "keyvi/dictionary/fsa/internal/bit_vector.h"

namespace keyvi {
namespace dictionary {
namespace fsa {
namespace internal {

// The name of the suite must be a different name to your class
BOOST_AUTO_TEST_SUITE(BitVectorTests)

BOOST_AUTO_TEST_CASE(size) {
  BitVector<1> a;

  BOOST_CHECK(a.bits_.size() == 1);
  auto number_of_bits = sizeof(a.bits_[0]) * 8;
  if (number_of_bits == 32) {
    BitVector<32> b;
    BOOST_CHECK(b.bits_.size() == 2);
  } else {
    BitVector<64> b;
    BOOST_CHECK(b.bits_.size() == 2);
  }
}

BOOST_AUTO_TEST_CASE(reset) {
  BitVector<100> a;

  a.Set(42);
  BOOST_CHECK(!a.Get(41));
  BOOST_CHECK(a.Get(42));
  BOOST_CHECK(!a.Get(43));

  a.Clear();
  BOOST_CHECK(!a.Get(42));
  BOOST_CHECK(a.bits_[1] == 0);
}

BOOST_AUTO_TEST_CASE(getByte) {
  BitVector<16> origin;

  // 0000 0010 1010 0100
  origin.Set(6);
  origin.Set(8);
  origin.Set(13);
  origin.Set(10);

  // 0101 0100
  BitVector<32> a;
  a.Set(6);
  a.Set(8);
  a.Set(13);
  a.Set(10);

  // 0101 0100 1000 0000
  BitVector<32> b;
  b.Set(1);
  b.Set(3);
  b.Set(5);
  b.Set(8);

  // 1010 1000
  BitVector<32> c;
  c.Set(0);
  c.Set(2);
  c.Set(4);
  c.Set(7);

  // 1001 0000
  BitVector<32> d;
  d.Set(0);
  d.Set(3);

  // 0000 0000
  BitVector<15> e;

  BOOST_CHECK_EQUAL(a.bits_[0], origin.GetUnderlyingIntegerAtPosition(0, 0));
  BOOST_CHECK_EQUAL(b.bits_[0], origin.GetUnderlyingIntegerAtPosition(0, 5));
  BOOST_CHECK_EQUAL(c.bits_[0], origin.GetUnderlyingIntegerAtPosition(0, 6));
  BOOST_CHECK_EQUAL(d.bits_[0], origin.GetUnderlyingIntegerAtPosition(0, 10));
  BOOST_CHECK_EQUAL(e.bits_[0], origin.GetUnderlyingIntegerAtPosition(0, 15));
}

BOOST_AUTO_TEST_CASE(disjoint) {
  BitVector<16> origin;

  // 0000 0010 1010 0100
  origin.Set(6);
  origin.Set(8);
  origin.Set(13);
  origin.Set(10);

  // 0000 0100
  BitVector<32> a;
  a.Set(5);

  // 0000 0010
  BitVector<16> b;
  b.Set(6);

  // 0010 0000
  BitVector<16> c;
  c.Set(2);

  // 1001 0000
  BitVector<16> d;
  d.Set(0);
  d.Set(3);

  // 0000 0010
  // 0000 0100
  BOOST_CHECK(origin.Disjoint(a, 0));

  // 0000 0010 1010
  //  000 0010 0
  BOOST_CHECK(!origin.Disjoint(a, 1));

  // 0000 0010 1010
  //   00 0001 00
  BOOST_CHECK(origin.Disjoint(a, 2));

  // 0000 0010 1010 0100
  //           0000 0100
  BOOST_CHECK(!origin.Disjoint(a, 8));

  // 0000 0010 1010 0100
  //             00 0001 00
  BOOST_CHECK(origin.Disjoint(a, 10));

  // 0000 0010 1010 0100
  //                  00 0001 00
  BOOST_CHECK(origin.Disjoint(a, 14));

  // 0000 0010 1010
  // 0000 0010
  BOOST_CHECK(!origin.Disjoint(b, 0));

  // 0000 0010 1010
  //      0010 0000
  BOOST_CHECK(!origin.Disjoint(c, 4));
}

BOOST_AUTO_TEST_CASE(unsignedBitShiftConsistency) {
  // tests that bit shifting works for bit usually used for signed/unsigned (fails if underlying buffer uses a signed
  // type)

  // 0000 0000 0000 0000 0000 0000 0000 0001
  BitVector<32> f;
  f.Set(31);
  BOOST_CHECK(f.Get(31));
  BOOST_CHECK(!f.Disjoint(f, 0));
  f.bits_[0] = f.GetUnderlyingIntegerAtPosition(0, 1);
  BOOST_CHECK(!f.Get(31));
  BOOST_CHECK(f.Get(30));

  BitVector<8> g;
  g.Set(7);
  BOOST_CHECK(g.Get(7));
  BOOST_CHECK(!g.Disjoint(g, 0));
  g.bits_[0] = g.GetUnderlyingIntegerAtPosition(0, 1);
  BOOST_CHECK(!g.Get(7));
  BOOST_CHECK(g.Get(6));
}

BOOST_AUTO_TEST_CASE(nextZeroBit) {
  // 1010 0000
  BitVector<32> a;
  BOOST_CHECK_EQUAL(0, a.GetNextNonSetBit(0));
  a.Set(0);
  a.Set(2);

  BOOST_CHECK_EQUAL(1, a.GetNextNonSetBit(0));
  BOOST_CHECK_EQUAL(1, a.GetNextNonSetBit(1));

  // 1110 0000
  a.Set(1);
  BOOST_CHECK_EQUAL(3, a.GetNextNonSetBit(0));
  BOOST_CHECK_EQUAL(3, a.GetNextNonSetBit(1));
  BOOST_CHECK_EQUAL(3, a.GetNextNonSetBit(2));
  BOOST_CHECK_EQUAL(3, a.GetNextNonSetBit(3));

  // 1110 0000
  a.Set(4);
  BOOST_CHECK_EQUAL(3, a.GetNextNonSetBit(0));
  BOOST_CHECK_EQUAL(3, a.GetNextNonSetBit(1));
  BOOST_CHECK_EQUAL(3, a.GetNextNonSetBit(2));
  BOOST_CHECK_EQUAL(3, a.GetNextNonSetBit(3));
  BOOST_CHECK_EQUAL(5, a.GetNextNonSetBit(4));

  for (int i = 0; i < 32; ++i) {
    a.Set(i);
  }

  BOOST_CHECK_EQUAL(32, a.GetNextNonSetBit(0));

  BitVector<64> b;

  for (int i = 32; i < 39; ++i) {
    b.Set(i);
  }

  for (int i = 40; i < 52; ++i) {
    b.Set(i);
  }

  BOOST_CHECK_EQUAL(0, b.GetNextNonSetBit(0));
  BOOST_CHECK_EQUAL(39, b.GetNextNonSetBit(32));
}

BOOST_AUTO_TEST_CASE(setVector) {
  BitVector<64> origin;

  // 0000 0010 1010 0000 0000 0000 0000 0000 0000 0000 0000 0000
  origin.Set(6);
  origin.Set(8);
  origin.Set(10);

  // 1100 0000
  BitVector<8> a;
  a.Set(0);
  a.Set(1);

  // should result in 0011 0010 1010 0000
  origin.SetVector(a, 2);

  BOOST_CHECK(origin.Get(2));
  BOOST_CHECK(origin.Get(3));

  // 0000 0000 0000 0000 0100 0011
  BitVector<32> b;
  b.Set(30);
  b.Set(31);
  b.Set(25);

  // should result in
  //         0 0000 0000 0000 0000 0000 0000 1000 011
  // 0011 0010 1010 0000 0000 0000 0000 0000 1000 0110 0000
  origin.SetVector(b, 7);

  BOOST_CHECK(origin.Get(32));
  BOOST_CHECK(origin.Get(37));
  BOOST_CHECK(origin.Get(38));

  origin.Clear();
  // 0000 0010 1010 0000 0000 0000 0000 0000 1000 0000 0000 0000
  origin.Set(6);
  origin.Set(8);
  origin.Set(10);
  origin.Set(32);

  // 0110 0000 0000 0000 0100 0011
  BitVector<32> c;
  c.Set(1);
  c.Set(2);
  c.Set(25);
  c.Set(30);
  c.Set(31);

  // should result in
  //                                         0110 0000 0000 0000 0000 0000 1000 011
  // 0000 0010 1010 0000 0000 0000 0000 0000 1110 0000 0000 0000 0000 0000 1000 011
  origin.SetVector(c, 32);

  BOOST_CHECK(!origin.Get(0));
  BOOST_CHECK(!origin.Get(1));
  BOOST_CHECK(origin.Get(32));
  BOOST_CHECK(origin.Get(33));
  BOOST_CHECK(origin.Get(34));
  BOOST_CHECK(origin.Get(57));
  BOOST_CHECK(origin.Get(62));
  BOOST_CHECK(origin.Get(63));

  origin.SetVector(c, 50);
  BOOST_CHECK(origin.Get(52));
}

BOOST_AUTO_TEST_CASE(setVector_overlap) {
  BitVector<64> origin;
  origin.Set(6);
  origin.Set(8);
  origin.Set(10);
  origin.Set(32);

  BitVector<64> c;
  c.Set(1);
  c.Set(2);
  c.Set(25);
  c.Set(30);
  c.Set(31);
  c.Set(45);
  c.Set(57);

  origin.SetVector(c, 50);
  BOOST_CHECK(origin.Get(6));
  BOOST_CHECK(origin.Get(32));
  BOOST_CHECK(origin.Get(51));
  BOOST_CHECK(origin.Get(52));
}

BOOST_AUTO_TEST_CASE(SetVectorAndShiftOther) {
  BitVector<64> origin;
  origin.Set(6);
  origin.Set(8);
  origin.Set(10);
  origin.Set(32);

  BitVector<64> c;
  c.Set(1);
  c.Set(2);
  c.Set(25);
  c.Set(30);
  c.Set(31);
  c.Set(45);
  c.Set(57);

  origin.SetVectorAndShiftOther(c, 14);
  BOOST_CHECK(origin.Get(6));
  BOOST_CHECK(origin.Get(8));
  BOOST_CHECK(origin.Get(11));
  BOOST_CHECK(origin.Get(16));
  BOOST_CHECK(origin.Get(17));
  BOOST_CHECK(origin.Get(31));
  BOOST_CHECK(origin.Get(32));
  BOOST_CHECK(origin.Get(43));
}

namespace {
BitVector<64> FromInteger(uint64_t value) {
  BitVector<64> vector;
  for (size_t i = 0; i < 64; ++i) {
    if (((value >> i) & 1U) != 0) {
      vector.Set(i);
    }
  }
  return vector;
}

// smallest shift of shifted that makes it disjoint with fixed, 0 if already disjoint
size_t ReferenceShifts(uint64_t fixed, uint64_t shifted) {
  size_t shifts = 0;
  while (shifts < 64 && ((shifted >> shifts) & fixed) != 0) {
    ++shifts;
  }
  return shifts;
}
}  // namespace

BOOST_AUTO_TEST_CASE(DisjointAndShiftMinimumShifts) {
  std::vector<std::pair<uint64_t, uint64_t>> cases = {
      {1, 1},
      {~0ULL, 1},
      {~0ULL, 1ULL << 63U},
      {~0ULL, ~0ULL},
      {1ULL << 63U, 1ULL << 63U},
      {0x5555555555555555ULL, 0x5555555555555555ULL},
      {0x5555555555555555ULL, 0xAAAAAAAAAAAAAAAAULL},
      {0x00FF00FF00FF00FFULL, 0x0101010101010101ULL},
      {0x7FFFFFFFFFFFFFFFULL, 1},
      {0xFFFFFFFFFFFFFFFEULL, 3},
  };

  // a fixed seed keeps the test reproducible
  std::mt19937_64 random(42);  // NOLINT(cert-msc32-c,cert-msc51-cpp)
  // and-ing random words gives words with 1/2^n of the bits set
  const auto random_word = [&random](int n) {
    uint64_t word = random();
    for (int i = 1; i < n; ++i) {
      word &= random();
    }
    return word;
  };
  for (int i = 0; i < 20000; ++i) {
    // sparse and dense words
    const uint64_t a = random_word((i % 2 == 0) ? 2 : 3);
    const uint64_t b = random_word(3);
    cases.emplace_back(a, b);
    cases.emplace_back(b, a);
  }

  for (const auto& [occupied, requested] : cases) {
    const BitVector<64> occupied_vector = FromInteger(occupied);
    const BitVector<64> requested_vector = FromInteger(requested);

    // shifts this (occupied) until it is disjoint with other (requested)
    BOOST_CHECK_EQUAL(ReferenceShifts(requested, occupied), occupied_vector.DisjointAndShiftThis(requested_vector, 0));
    // shifts other (requested) until it is disjoint with this (occupied)
    BOOST_CHECK_EQUAL(ReferenceShifts(occupied, requested), occupied_vector.DisjointAndShiftOther(requested_vector, 0));
  }
}

BOOST_AUTO_TEST_SUITE_END()

} /* namespace internal */
} /* namespace fsa */
} /* namespace dictionary */
} /* namespace keyvi */
