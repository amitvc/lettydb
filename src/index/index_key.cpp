//
// Created by Amit Chavan on 11/29/26.
//
#include "index/index_key.h"

#include <cstring>
#include <limits>
#include "catalog/column.h"
#include "storage/page_utils.h"

namespace letty {

void append_le16(ByteBuffer& out, uint16_t value) {
  size_t pos = out.size();
  out.resize(pos + sizeof(uint16_t));
  write_le16(out.data() + pos, value);
}

void append_le32(ByteBuffer& out, uint32_t value) {
  size_t pos = out.size();
  out.resize(pos + sizeof(uint32_t));
  write_le32(out.data() + pos, value);
}

void append_le64(ByteBuffer& out, uint64_t value) {
  size_t pos = out.size();
  out.resize(pos + sizeof(uint64_t));
  write_le64(out.data() + pos, value);
}

bool append_string_value(ByteBuffer& out, DataType type, const std::string& str) {
  if (type == DataType::VARCHAR) {
    if (str.size() > std::numeric_limits<uint16_t>::max()) {
      return false;
    }
    append_le16(out, static_cast<uint16_t>(str.size()));
    out.insert(out.end(), str.begin(), str.end());
    return true;
  }

  uint16_t expected_len = Column::fixed_length_of(type);
  if (str.size() != expected_len) {
    return false;
  }
  out.insert(out.end(), str.begin(), str.end());
  return true;
}

bool append_value(ByteBuffer& out, DataType type, const Value& value) {
  if (std::holds_alternative<std::monostate>(value)) {
    out.push_back(IndexKey::NULL_MARKER);
    return true;
  }

  out.push_back(IndexKey::NOT_NULL_MARKER);

  switch (type) {
    case DataType::TINYINT: {
      if (!std::holds_alternative<int8_t>(value)) return false;
      out.push_back(static_cast<Byte>(std::get<int8_t>(value)));
      return true;
    }
    case DataType::SMALLINT: {
      if (!std::holds_alternative<int16_t>(value)) return false;
      append_le16(out, static_cast<uint16_t>(std::get<int16_t>(value)));
      return true;
    }
    case DataType::INTEGER: {
      if (!std::holds_alternative<int32_t>(value)) return false;
      append_le32(out, static_cast<uint32_t>(std::get<int32_t>(value)));
      return true;
    }
    case DataType::BIGINT: {
      if (!std::holds_alternative<int64_t>(value)) return false;
      append_le64(out, static_cast<uint64_t>(std::get<int64_t>(value)));
      return true;
    }
    case DataType::DOUBLE: {
      if (!std::holds_alternative<double>(value)) return false;
      double d = std::get<double>(value);
      uint64_t bits = 0;
      std::memcpy(&bits, &d, sizeof(double));
      append_le64(out, bits);
      return true;
    }
    case DataType::BOOLEAN: {
      if (!std::holds_alternative<bool>(value)) return false;
      out.push_back(std::get<bool>(value) ? 0x01 : 0x00);
      return true;
    }
    case DataType::DATE:
    case DataType::TIMESTAMP:
    case DataType::VARCHAR: {
      if (!std::holds_alternative<std::string>(value)) return false;
      return append_string_value(out, type, std::get<std::string>(value));
    }
  }
  return false;
}

std::optional<Value> read_fixed_value(const Byte*& cursor, const Byte* end, DataType type) {
  size_t remaining = static_cast<size_t>(end - cursor);
  switch (type) {
    case DataType::TINYINT: {
      if (remaining < 1) return std::nullopt;
      int8_t v = static_cast<int8_t>(*cursor++);
      return Value{v};
    }
    case DataType::SMALLINT: {
      if (remaining < 2) return std::nullopt;
      int16_t v = static_cast<int16_t>(read_le16(cursor));
      cursor += 2;
      return Value{v};
    }
    case DataType::INTEGER: {
      if (remaining < 4) return std::nullopt;
      int32_t v = static_cast<int32_t>(read_le32(cursor));
      cursor += 4;
      return Value{v};
    }
    case DataType::BIGINT: {
      if (remaining < 8) return std::nullopt;
      int64_t v = static_cast<int64_t>(read_le64(cursor));
      cursor += 8;
      return Value{v};
    }
    case DataType::DOUBLE: {
      if (remaining < 8) return std::nullopt;
      uint64_t bits = read_le64(cursor);
      cursor += 8;
      double d = 0.0;
      std::memcpy(&d, &bits, sizeof(double));
      return Value{d};
    }
    case DataType::BOOLEAN: {
      if (remaining < 1) return std::nullopt;
      bool v = (*cursor++ != 0);
      return Value{v};
    }
    case DataType::DATE:
    case DataType::TIMESTAMP: {
      uint16_t len = Column::fixed_length_of(type);
      if (remaining < len) return std::nullopt;
      std::string s(reinterpret_cast<const char*>(cursor), len);
      cursor += len;
      return Value{std::move(s)};
    }
    case DataType::VARCHAR:
      return std::nullopt;
  }
  return std::nullopt;
}

std::optional<Value> read_value(const Byte*& cursor, const Byte* end, DataType type) {
  if (cursor >= end) {
    return std::nullopt;
  }
  Byte marker = *cursor++;
  if (marker == IndexKey::NULL_MARKER) {
    return Value{std::monostate{}};
  }
  if (marker != IndexKey::NOT_NULL_MARKER) {
    return std::nullopt;
  }

  if (type == DataType::VARCHAR) {
    if (static_cast<size_t>(end - cursor) < sizeof(uint16_t)) {
      return std::nullopt;
    }
    uint16_t len = read_le16(cursor);
    cursor += sizeof(uint16_t);
    if (static_cast<size_t>(end - cursor) < len) {
      return std::nullopt;
    }
    std::string s(reinterpret_cast<const char*>(cursor), len);
    cursor += len;
    return Value{std::move(s)};
  }

  return read_fixed_value(cursor, end, type);
}

std::optional<IndexKey> IndexKey::from_tuple(const Tuple& tuple, const IndexKeySchema& schema) {
  if (schema.columns.empty() || schema.columns.size() > std::numeric_limits<uint8_t>::max()) {
    return std::nullopt;
  }

  std::vector<Value> values;
  values.reserve(schema.columns.size());
  for (const auto& col : schema.columns) {
    if (col.column_idx >= tuple.size()) {
      return std::nullopt;
    }
    values.push_back(tuple.get_value(col.column_idx));
  }
  return from_values(values, schema);
}

std::optional<IndexKey> IndexKey::from_values(const std::vector<Value>& values,
                                              const IndexKeySchema& schema) {
  if (values.empty() || values.size() > schema.columns.size() ||
      values.size() > std::numeric_limits<uint8_t>::max()) {
    return std::nullopt;
  }

  ByteBuffer out;
  out.push_back(static_cast<Byte>(values.size()));
  for (size_t i = 0; i < values.size(); ++i) {
    if (!append_value(out, schema.columns[i].type, values[i])) {
      return std::nullopt;
    }
  }
  return IndexKey(std::move(out));
}

std::optional<std::vector<Value>> IndexKey::deserialize(const IndexKeySchema& schema) const {
  if (data_.empty()) {
    return std::nullopt;
  }

  uint8_t num_cols = data_[0];
  if (num_cols == 0 || num_cols > schema.columns.size()) {
    return std::nullopt;
  }

  const Byte* cursor = data_.data() + 1;
  const Byte* end = data_.data() + data_.size();
  std::vector<Value> values;
  values.reserve(num_cols);

  for (uint8_t i = 0; i < num_cols; ++i) {
    auto val = read_value(cursor, end, schema.columns[i].type);
    if (!val) {
      return std::nullopt;
    }
    values.push_back(std::move(*val));
  }

  if (cursor != end) {
    return std::nullopt;
  }
  return values;
}

}
