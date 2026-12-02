#include <gtest/gtest.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

#include "index/index_key.h"
#include "index/index_key_comparator.h"
#include "storage/page_utils.h"

using namespace letty;

TEST(IndexKeyTest, RidRoundTripAndOrdering) {
  RID rid{42, 7};
  Byte buf[RID::SERIALIZED_SIZE];
  store_rid_to_bytes(buf, rid);

  RID loaded = load_rid_from_bytes(buf);
  EXPECT_EQ(loaded, rid);
  EXPECT_TRUE(loaded.is_valid());
  EXPECT_FALSE(RID{}.is_valid());

  EXPECT_TRUE((RID{1, 5} < RID{2, 0}));
  EXPECT_TRUE((RID{2, 1} < RID{2, 3}));
  EXPECT_FALSE((RID{2, 3} < RID{2, 3}));
}

TEST(IndexKeyTest, RoundTripAllDataTypes) {
  IndexKeySchema schema{
      {
          {0, DataType::TINYINT, true},
          {1, DataType::SMALLINT, true},
          {2, DataType::INTEGER, true},
          {3, DataType::BIGINT, true},
          {4, DataType::DOUBLE, true},
          {5, DataType::BOOLEAN, true},
          {6, DataType::DATE, true},
          {7, DataType::TIMESTAMP, true},
          {8, DataType::VARCHAR, true},
      },
      false,
  };

  std::vector<Value> values = {
      static_cast<int8_t>(-42),
      static_cast<int16_t>(-12345),
      static_cast<int32_t>(1000000),
      static_cast<int64_t>(-9000000000000LL),
      3.1415926535,
      true,
      std::string("2026-11-30"),
      std::string("2026-11-30 19:20:00"),
      std::string("hello world"),
  };

  auto key = IndexKey::from_values(values, schema);
  ASSERT_TRUE(key.has_value());
  EXPECT_EQ(key->column_count(), 9);

  auto decoded_values = key->deserialize(schema);
  ASSERT_TRUE(decoded_values.has_value());
  ASSERT_EQ(decoded_values->size(), values.size());

  EXPECT_EQ(std::get<int8_t>((*decoded_values)[0]), -42);
  EXPECT_EQ(std::get<int16_t>((*decoded_values)[1]), -12345);
  EXPECT_EQ(std::get<int32_t>((*decoded_values)[2]), 1000000);
  EXPECT_EQ(std::get<int64_t>((*decoded_values)[3]), -9000000000000LL);
  EXPECT_DOUBLE_EQ(std::get<double>((*decoded_values)[4]), 3.1415926535);
  EXPECT_EQ(std::get<bool>((*decoded_values)[5]), true);
  EXPECT_EQ(std::get<std::string>((*decoded_values)[6]), "2026-11-30");
  EXPECT_EQ(std::get<std::string>((*decoded_values)[7]), "2026-11-30 19:20:00");
  EXPECT_EQ(std::get<std::string>((*decoded_values)[8]), "hello world");
}

TEST(IndexKeyTest, FromTupleExtractsIndexedColumns) {
  Tuple row({
      static_cast<int32_t>(101),
      std::string("Alice"),
      static_cast<int32_t>(5),
      95000.0,
      static_cast<int32_t>(32),
  });

  IndexKeySchema schema{
      {
          {2, DataType::INTEGER, true},
          {4, DataType::INTEGER, false},
      },
      false,
  };

  auto key = IndexKey::from_tuple(row, schema);
  ASSERT_TRUE(key.has_value());
  EXPECT_EQ(key->column_count(), 2);

  auto decoded = key->deserialize(schema);
  ASSERT_TRUE(decoded.has_value());
  ASSERT_EQ(decoded->size(), 2);
  EXPECT_EQ(std::get<int32_t>((*decoded)[0]), 5);
  EXPECT_EQ(std::get<int32_t>((*decoded)[1]), 32);
}

TEST(IndexKeyTest, NullAndEmptyVarcharRoundTrip) {
  IndexKeySchema schema{
      {
          {0, DataType::INTEGER, true},
          {1, DataType::VARCHAR, true},
      },
      false,
  };

  auto null_key = IndexKey::from_values({Value{std::monostate{}}, std::string("")}, schema);
  ASSERT_TRUE(null_key.has_value());

  auto decoded = null_key->deserialize(schema);
  ASSERT_TRUE(decoded.has_value());
  EXPECT_TRUE(std::holds_alternative<std::monostate>((*decoded)[0]));
  EXPECT_EQ(std::get<std::string>((*decoded)[1]), "");
}

TEST(IndexKeyTest, RejectsInvalidInputs) {
  IndexKeySchema schema{
      {
          {0, DataType::INTEGER, true},
          {1, DataType::DATE, true},
      },
      false,
  };

  EXPECT_FALSE(IndexKey::from_values({}, schema).has_value());
  EXPECT_FALSE(IndexKey::from_values({std::string("wrong_type")}, schema).has_value());
  EXPECT_FALSE(IndexKey::from_values({static_cast<int32_t>(1), std::string("2026-11")}, schema).has_value());

  Tuple short_row({static_cast<int32_t>(1)});
  EXPECT_FALSE(IndexKey::from_tuple(short_row, schema).has_value());

  IndexKey truncated(ByteBuffer{1, IndexKey::NOT_NULL_MARKER, 0x01});
  EXPECT_FALSE(truncated.deserialize(schema).has_value());
}

TEST(IndexKeyComparatorTest, IntegerExtremeOrderingNoOverflow) {
  IndexKeySchema schema{{{0, DataType::INTEGER, true}}, false};
  IndexKeyComparator cmp(schema);

  auto k_min = IndexKey::from_values({std::numeric_limits<int32_t>::min()}, schema);
  auto k_neg = IndexKey::from_values({static_cast<int32_t>(-1)}, schema);
  auto k_one = IndexKey::from_values({static_cast<int32_t>(1)}, schema);
  auto k_256 = IndexKey::from_values({static_cast<int32_t>(256)}, schema);
  auto k_max = IndexKey::from_values({std::numeric_limits<int32_t>::max()}, schema);

  EXPECT_LT(cmp.compare(*k_min, *k_max), 0);
  EXPECT_GT(cmp.compare(*k_max, *k_min), 0);
  EXPECT_LT(cmp.compare(*k_neg, *k_one), 0);
  EXPECT_LT(cmp.compare(*k_one, *k_256), 0);
  EXPECT_EQ(cmp.compare(*k_256, *k_256), 0);
}

TEST(IndexKeyComparatorTest, DoubleOrderingIncludingNan) {
  IndexKeySchema schema{{{0, DataType::DOUBLE, true}}, false};
  IndexKeyComparator cmp(schema);

  auto k_neg = IndexKey::from_values({-10.5}, schema);
  auto k_zero = IndexKey::from_values({0.0}, schema);
  auto k_pos = IndexKey::from_values({42.25}, schema);
  auto k_nan = IndexKey::from_values({std::numeric_limits<double>::quiet_NaN()}, schema);

  EXPECT_LT(cmp.compare(*k_neg, *k_zero), 0);
  EXPECT_LT(cmp.compare(*k_zero, *k_pos), 0);
  EXPECT_LT(cmp.compare(*k_pos, *k_nan), 0);
  EXPECT_GT(cmp.compare(*k_nan, *k_pos), 0);
  EXPECT_EQ(cmp.compare(*k_nan, *k_nan), 0);
}

TEST(IndexKeyComparatorTest, VarcharOrdering) {
  IndexKeySchema schema{{{0, DataType::VARCHAR, true}}, false};
  IndexKeyComparator cmp(schema);

  auto k_empty = IndexKey::from_values({std::string("")}, schema);
  auto k_aa = IndexKey::from_values({std::string("aa")}, schema);
  auto k_b = IndexKey::from_values({std::string("b")}, schema);
  auto k_cat = IndexKey::from_values({std::string("cat")}, schema);
  auto k_cats = IndexKey::from_values({std::string("cats")}, schema);

  EXPECT_LT(cmp.compare(*k_empty, *k_aa), 0);
  EXPECT_LT(cmp.compare(*k_aa, *k_b), 0);
  EXPECT_LT(cmp.compare(*k_cat, *k_cats), 0);
  EXPECT_EQ(cmp.compare(*k_cat, *k_cat), 0);
}

TEST(IndexKeyComparatorTest, CompositeMixedAscDescAndNulls) {
  IndexKeySchema schema{
      {
          {0, DataType::INTEGER, true},
          {1, DataType::INTEGER, false},
          {2, DataType::VARCHAR, true},
      },
      false,
  };
  IndexKeyComparator cmp(schema);

  auto k_null_dept = IndexKey::from_values(
      {Value{std::monostate{}}, static_cast<int32_t>(30), std::string("Ada")}, schema);
  auto k1 = IndexKey::from_values(
      {static_cast<int32_t>(10), static_cast<int32_t>(45), std::string("Bob")}, schema);
  auto k2 = IndexKey::from_values(
      {static_cast<int32_t>(10), static_cast<int32_t>(30), std::string("Alice")}, schema);
  auto k3 = IndexKey::from_values(
      {static_cast<int32_t>(10), static_cast<int32_t>(30), std::string("Zara")}, schema);
  auto k4 = IndexKey::from_values(
      {static_cast<int32_t>(20), static_cast<int32_t>(50), std::string("Dan")}, schema);

  EXPECT_LT(cmp.compare(*k_null_dept, *k1), 0);
  EXPECT_LT(cmp.compare(*k1, *k2), 0);
  EXPECT_LT(cmp.compare(*k2, *k3), 0);
  EXPECT_LT(cmp.compare(*k3, *k4), 0);
}

TEST(IndexKeyComparatorTest, PrefixMatchingAndLowerBound) {
  IndexKeySchema schema{
      {
          {0, DataType::INTEGER, true},
          {1, DataType::VARCHAR, true},
      },
      false,
  };
  IndexKeyComparator cmp(schema);

  auto prefix_10 = IndexKey::from_values({static_cast<int32_t>(10)}, schema);
  auto full_10_alice = IndexKey::from_values(
      {static_cast<int32_t>(10), std::string("alice")}, schema);
  auto full_11_bob = IndexKey::from_values(
      {static_cast<int32_t>(11), std::string("bob")}, schema);

  EXPECT_LT(cmp.compare(*prefix_10, *full_10_alice), 0);
  EXPECT_GT(cmp.compare(*full_10_alice, *prefix_10), 0);

  EXPECT_EQ(cmp.compare_prefix(*full_10_alice, *prefix_10), 0);
  EXPECT_GT(cmp.compare_prefix(*full_11_bob, *prefix_10), 0);
}

TEST(IndexKeyComparatorTest, NonUniqueTieBreaksOnRidAndUniqueIgnoresRid) {
  IndexKeySchema non_unique_schema{{{0, DataType::INTEGER, true}}, false};
  IndexKeySchema unique_schema{{{0, DataType::INTEGER, true}}, true};

  IndexKeyComparator non_unique_cmp(non_unique_schema);
  IndexKeyComparator unique_cmp(unique_schema);

  auto k1 = IndexKey::from_values({static_cast<int32_t>(42)}, non_unique_schema);
  auto k2 = IndexKey::from_values({static_cast<int32_t>(42)}, non_unique_schema);

  RID r1{2, 0};
  RID r2{2, 5};
  RID r3{5, 0};

  EXPECT_LT(non_unique_cmp.compare_with_rid(*k1, r1, *k2, r2), 0);
  EXPECT_LT(non_unique_cmp.compare_with_rid(*k1, r2, *k2, r3), 0);
  EXPECT_EQ(non_unique_cmp.compare_with_rid(*k1, r1, *k2, r1), 0);

  EXPECT_EQ(unique_cmp.compare_with_rid(*k1, r1, *k2, r3), 0);
}

TEST(IndexKeyComparatorTest, DateTimestampAndBooleanOrdering) {
  IndexKeySchema date_schema{{{0, DataType::DATE, true}}, false};
  IndexKeyComparator date_cmp(date_schema);
  auto d1 = IndexKey::from_values({std::string("2025-12-31")}, date_schema);
  auto d2 = IndexKey::from_values({std::string("2026-01-01")}, date_schema);
  EXPECT_LT(date_cmp.compare(*d1, *d2), 0);

  IndexKeySchema ts_schema{{{0, DataType::TIMESTAMP, true}}, false};
  IndexKeyComparator ts_cmp(ts_schema);
  auto t1 = IndexKey::from_values({std::string("2026-01-01 09:00:00")}, ts_schema);
  auto t2 = IndexKey::from_values({std::string("2026-01-01 18:30:00")}, ts_schema);
  EXPECT_LT(ts_cmp.compare(*t1, *t2), 0);

  IndexKeySchema bool_schema{{{0, DataType::BOOLEAN, true}}, false};
  IndexKeyComparator bool_cmp(bool_schema);
  auto b_false = IndexKey::from_values({false}, bool_schema);
  auto b_true = IndexKey::from_values({true}, bool_schema);
  EXPECT_LT(bool_cmp.compare(*b_false, *b_true), 0);
}

TEST(IndexKeyComparatorTest, DescReversesValuesAndNullOrder) {
  IndexKeySchema desc_int{{{0, DataType::INTEGER, false}}, false};
  IndexKeyComparator int_cmp(desc_int);

  auto k_null = IndexKey::from_values({Value{std::monostate{}}}, desc_int);
  auto k_10 = IndexKey::from_values({static_cast<int32_t>(10)}, desc_int);
  auto k_45 = IndexKey::from_values({static_cast<int32_t>(45)}, desc_int);

  EXPECT_LT(int_cmp.compare(*k_45, *k_10), 0);
  EXPECT_GT(int_cmp.compare(*k_10, *k_45), 0);
  EXPECT_GT(int_cmp.compare(*k_null, *k_10), 0);

  IndexKeySchema desc_str{{{0, DataType::VARCHAR, false}}, false};
  IndexKeyComparator str_cmp(desc_str);
  auto s_alice = IndexKey::from_values({std::string("Alice")}, desc_str);
  auto s_zara = IndexKey::from_values({std::string("Zara")}, desc_str);
  EXPECT_LT(str_cmp.compare(*s_zara, *s_alice), 0);
}

TEST(IndexKeyComparatorTest, CompositeFullSortVerifiesStrictWeakOrdering) {
  IndexKeySchema schema{
      {
          {0, DataType::INTEGER, true},
          {1, DataType::INTEGER, false},
          {2, DataType::VARCHAR, true},
      },
      false,
  };
  IndexKeyComparator cmp(schema);

  struct Entry {
    IndexKey key;
    RID rid;
    int expected_rank;
  };

  struct EntryLess {
    const IndexKeyComparator* cmp;
    bool operator()(const Entry& a, const Entry& b) const {
      return cmp->compare_with_rid(a.key, a.rid, b.key, b.rid) < 0;
    }
  };

  std::vector<Entry> entries;
  entries.push_back({*IndexKey::from_values({static_cast<int32_t>(20), static_cast<int32_t>(50), std::string("Dan")}, schema), RID{3, 0}, 6});
  entries.push_back({*IndexKey::from_values({static_cast<int32_t>(10), static_cast<int32_t>(30), std::string("Alice")}, schema), RID{5, 2}, 3});
  entries.push_back({*IndexKey::from_values({static_cast<int32_t>(10), static_cast<int32_t>(45), std::string("Bob")}, schema), RID{4, 1}, 1});
  entries.push_back({*IndexKey::from_values({Value{std::monostate{}}, static_cast<int32_t>(20), std::string("Ada")}, schema), RID{1, 0}, 0});
  entries.push_back({*IndexKey::from_values({static_cast<int32_t>(10), static_cast<int32_t>(30), std::string("Zara")}, schema), RID{2, 1}, 4});
  entries.push_back({*IndexKey::from_values({static_cast<int32_t>(10), static_cast<int32_t>(30), std::string("Alice")}, schema), RID{2, 0}, 2});
  entries.push_back({*IndexKey::from_values({static_cast<int32_t>(10), Value{std::monostate{}}, std::string("Eve")}, schema), RID{6, 0}, 5});

  std::sort(entries.begin(), entries.end(), EntryLess{&cmp});

  for (size_t i = 0; i < entries.size(); ++i) {
    EXPECT_EQ(entries[i].expected_rank, static_cast<int>(i));
  }
}

TEST(IndexKeyComparatorTest, CompositePrefixAndRangeScanSimulation) {
  IndexKeySchema schema{
      {
          {0, DataType::INTEGER, true},
          {1, DataType::INTEGER, true},
      },
      false,
  };
  IndexKeyComparator cmp(schema);

  struct LeafEntry {
    IndexKey key;
    RID rid;
  };

  std::vector<LeafEntry> leaf = {
      {*IndexKey::from_values({static_cast<int32_t>(10), static_cast<int32_t>(22)}, schema), RID{2, 0}},
      {*IndexKey::from_values({static_cast<int32_t>(10), static_cast<int32_t>(30)}, schema), RID{4, 1}},
      {*IndexKey::from_values({static_cast<int32_t>(10), static_cast<int32_t>(30)}, schema), RID{6, 3}},
      {*IndexKey::from_values({static_cast<int32_t>(10), static_cast<int32_t>(45)}, schema), RID{5, 0}},
      {*IndexKey::from_values({static_cast<int32_t>(20), static_cast<int32_t>(30)}, schema), RID{8, 2}},
      {*IndexKey::from_values({static_cast<int32_t>(20), static_cast<int32_t>(50)}, schema), RID{9, 1}},
  };

  auto prefix_10 = *IndexKey::from_values({static_cast<int32_t>(10)}, schema);
  size_t pos = 0;
  while (pos < leaf.size() && cmp.compare(leaf[pos].key, prefix_10) < 0) {
    ++pos;
  }
  std::vector<RID> dept10_rids;
  while (pos < leaf.size() && cmp.compare_prefix(leaf[pos].key, prefix_10) == 0) {
    dept10_rids.push_back(leaf[pos].rid);
    ++pos;
  }
  ASSERT_EQ(dept10_rids.size(), 4);
  EXPECT_EQ(dept10_rids[0], (RID{2, 0}));
  EXPECT_EQ(dept10_rids[3], (RID{5, 0}));

  auto start_10_30 = *IndexKey::from_values({static_cast<int32_t>(10), static_cast<int32_t>(30)}, schema);
  pos = 0;
  while (pos < leaf.size() && cmp.compare(leaf[pos].key, start_10_30) < 0) {
    ++pos;
  }
  std::vector<RID> range_rids;
  while (pos < leaf.size() && cmp.compare_prefix(leaf[pos].key, prefix_10) == 0) {
    range_rids.push_back(leaf[pos].rid);
    ++pos;
  }
  ASSERT_EQ(range_rids.size(), 3);
  EXPECT_EQ(range_rids[0], (RID{4, 1}));
  EXPECT_EQ(range_rids[1], (RID{6, 3}));
  EXPECT_EQ(range_rids[2], (RID{5, 0}));
}
