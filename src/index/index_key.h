//
// Created by Amit Chavan on 11/29/26.
//
#pragma once

#include <cstdint>
#include <optional>
#include <vector>
#include "catalog/catalog_defs.h"
#include "storage/config.h"
#include "storage/tuple.h"

namespace letty {

struct IndexKeyColumn {
  uint16_t column_idx = 0;
  DataType type = DataType::INTEGER;
  bool ascending = true;
};

struct IndexKeySchema {
  std::vector<IndexKeyColumn> columns;
  bool is_unique = false;
};

/**
 * @class IndexKey
 * @brief Serialized byte representation of an index key.
 *
 * @verbatim
 * Binary Layout:
 *   [num_cols (1 byte)] [col 0: marker (1 byte) + payload] [col 1: marker (1 byte) + payload] ...
 *
 *   marker:  0x00 = NULL (0 payload bytes), 0x01 = NOT NULL
 *   payload: little-endian fixed-width bytes, or [uint16_t len (2 bytes, LE) | chars] for VARCHAR
 *
 * Example — (dept_id INTEGER, name VARCHAR):
 *   Full (10, "hi"):  [02] [01 | 0A 00 00 00] [01 | 02 00 | "hi"]
 *   NULL (10, NULL):  [02] [01 | 0A 00 00 00] [00]
 *   Prefix (10):      [01] [01 | 0A 00 00 00]
 * @endverbatim
 */
class IndexKey {
 public:
  static constexpr Byte NULL_MARKER = 0x00;
  static constexpr Byte NOT_NULL_MARKER = 0x01;

  IndexKey() = default;
  explicit IndexKey(ByteBuffer data) : data_(std::move(data)) {}

  static std::optional<IndexKey> from_tuple(const Tuple& tuple, const IndexKeySchema& schema);
  static std::optional<IndexKey> from_values(const std::vector<Value>& values,
                                             const IndexKeySchema& schema);

  std::optional<std::vector<Value>> deserialize(const IndexKeySchema& schema) const;

  const Byte* data() const { return data_.data(); }
  size_t size() const { return data_.size(); }
  bool empty() const { return data_.empty(); }
  uint8_t column_count() const { return data_.empty() ? 0 : data_[0]; }
  const ByteBuffer& buffer() const { return data_; }

 private:
  ByteBuffer data_;
};

}
