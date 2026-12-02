//
// Created by Amit Chavan on 11/30/26.
//

#include "index/index_key_comparator.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstring>
#include "catalog/column.h"
#include "storage/page_utils.h"

namespace letty {

struct ByteCursor {
  const Byte* begin;
  const Byte* end;

  Byte read_byte() {
    assert(begin < end);
    return *begin++;
  }

  const Byte* advance(size_t n) {
    assert(begin + n <= end);
    const Byte* start = begin;
	begin += n;
    return start;
  }
};

template <typename T>
int compare_scalars(T a, T b) {
  if (a < b) return -1;
  if (a > b) return 1;
  return 0;
}

int compare_doubles(double a, double b) {
  bool a_nan = std::isnan(a);
  bool b_nan = std::isnan(b);
  if (a_nan && b_nan) return 0;
  if (a_nan) return 1;
  if (b_nan) return -1;
  return compare_scalars(a, b);
}

int compare_bytes(const Byte* lhs, size_t lhs_len, const Byte* rhs, size_t rhs_len) {
  size_t min_len = std::min(lhs_len, rhs_len);
  if (min_len > 0) {
    int cmp = std::memcmp(lhs, rhs, min_len);
    if (cmp != 0) {
      return cmp < 0 ? -1 : 1;
    }
  }
  return compare_scalars(lhs_len, rhs_len);
}

int compare_non_null_column(ByteCursor& lhs, ByteCursor& rhs, DataType type) {
  switch (type) {
    case DataType::TINYINT:
      return compare_scalars(static_cast<int8_t>(lhs.read_byte()),
                             static_cast<int8_t>(rhs.read_byte()));
    case DataType::SMALLINT:
      return compare_scalars(static_cast<int16_t>(read_le16(lhs.advance(2))),
                             static_cast<int16_t>(read_le16(rhs.advance(2))));
    case DataType::INTEGER:
      return compare_scalars(static_cast<int32_t>(read_le32(lhs.advance(4))),
                             static_cast<int32_t>(read_le32(rhs.advance(4))));
    case DataType::BIGINT:
      return compare_scalars(static_cast<int64_t>(read_le64(lhs.advance(8))),
                             static_cast<int64_t>(read_le64(rhs.advance(8))));
    case DataType::DOUBLE: {
      uint64_t a_bits = read_le64(lhs.advance(8));
      uint64_t b_bits = read_le64(rhs.advance(8));
      double a = 0.0;
      double b = 0.0;
      std::memcpy(&a, &a_bits, sizeof(double));
      std::memcpy(&b, &b_bits, sizeof(double));
      return compare_doubles(a, b);
    }
    case DataType::BOOLEAN:
      return compare_scalars(lhs.read_byte() != 0, rhs.read_byte() != 0);
    case DataType::DATE:
    case DataType::TIMESTAMP: {
      uint16_t len = Column::fixed_length_of(type);
      return compare_bytes(lhs.advance(len), len, rhs.advance(len), len);
    }
    case DataType::VARCHAR: {
      uint16_t a_len = read_le16(lhs.advance(2));
      uint16_t b_len = read_le16(rhs.advance(2));
      return compare_bytes(lhs.advance(a_len), a_len, rhs.advance(b_len), b_len);
    }
  }
  assert(false && "Unknown DataType in IndexKeyComparator");
  return 0;
}

int compare_column(ByteCursor& lhs, ByteCursor& rhs, DataType type) {
  Byte lhs_marker = lhs.read_byte();
  Byte rhs_marker = rhs.read_byte();

  if (lhs_marker == IndexKey::NULL_MARKER && rhs_marker == IndexKey::NULL_MARKER) {
    return 0;
  }
  if (lhs_marker == IndexKey::NULL_MARKER) {
    return -1;
  }
  if (rhs_marker == IndexKey::NULL_MARKER) {
    return 1;
  }
  return compare_non_null_column(lhs, rhs, type);
}


IndexKeyComparator::IndexKeyComparator(IndexKeySchema schema)
    : schema_(std::move(schema)) {}

int IndexKeyComparator::compare_shared_columns(const Byte* lhs, size_t lhs_len,
                                               const Byte* rhs, size_t rhs_len,
                                               uint8_t& lhs_cols, uint8_t& rhs_cols) const {
  assert(lhs != nullptr && lhs_len >= 1);
  assert(rhs != nullptr && rhs_len >= 1);

  ByteCursor lhs_cursor{lhs, lhs + lhs_len};
  ByteCursor rhs_cursor{rhs, rhs + rhs_len};

  lhs_cols = lhs_cursor.read_byte();
  rhs_cols = rhs_cursor.read_byte();
  assert(lhs_cols <= schema_.columns.size() && rhs_cols <= schema_.columns.size());

  uint8_t shared_cols = std::min(lhs_cols, rhs_cols);
  for (uint8_t i = 0; i < shared_cols; ++i) {
    const auto& col = schema_.columns[i];
    int cmp = compare_column(lhs_cursor, rhs_cursor, col.type);
    if (cmp != 0) {
      return col.ascending ? cmp : -cmp;
    }
  }
  return 0;
}

int IndexKeyComparator::compare(const Byte* lhs, size_t lhs_len,
                                const Byte* rhs, size_t rhs_len) const {
  uint8_t lhs_cols = 0;
  uint8_t rhs_cols = 0;
  int cmp = compare_shared_columns(lhs, lhs_len, rhs, rhs_len, lhs_cols, rhs_cols);
  if (cmp != 0) {
    return cmp;
  }
  return compare_scalars(lhs_cols, rhs_cols);
}

int IndexKeyComparator::compare(const IndexKey& lhs, const IndexKey& rhs) const {
  return compare(lhs.data(), lhs.size(), rhs.data(), rhs.size());
}

int IndexKeyComparator::compare_prefix(const Byte* lhs, size_t lhs_len,
                                       const Byte* rhs, size_t rhs_len) const {
  uint8_t lhs_cols = 0;
  uint8_t rhs_cols = 0;
  return compare_shared_columns(lhs, lhs_len, rhs, rhs_len, lhs_cols, rhs_cols);
}

int IndexKeyComparator::compare_prefix(const IndexKey& lhs, const IndexKey& rhs) const {
  return compare_prefix(lhs.data(), lhs.size(), rhs.data(), rhs.size());
}

int IndexKeyComparator::compare_with_rid(const Byte* lhs, size_t lhs_len, const RID& lhs_rid,
                                         const Byte* rhs, size_t rhs_len, const RID& rhs_rid) const {
  int cmp = compare(lhs, lhs_len, rhs, rhs_len);
  if (cmp != 0 || schema_.is_unique) {
    return cmp;
  }
  int page_cmp = compare_scalars(lhs_rid.page_id, rhs_rid.page_id);
  if (page_cmp != 0) {
    return page_cmp;
  }
  return compare_scalars(lhs_rid.slot_id, rhs_rid.slot_id);
}

int IndexKeyComparator::compare_with_rid(const IndexKey& lhs, const RID& lhs_rid,
                                         const IndexKey& rhs, const RID& rhs_rid) const {
  return compare_with_rid(lhs.data(), lhs.size(), lhs_rid, rhs.data(), rhs.size(), rhs_rid);
}

}
