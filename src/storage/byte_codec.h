#pragma once

#include <cstdint>
#include "storage/config.h"
#include "storage/storage_def.h"

namespace letty {

/** @brief Writes a 16-bit value in little-endian byte order. */
inline void write_le16(Byte* dest, uint16_t value) {
  dest[0] = static_cast<Byte>(value & 0xFF);
  dest[1] = static_cast<Byte>((value >> 8) & 0xFF);
}

/** @brief Reads a 16-bit little-endian value. */
inline uint16_t read_le16(const Byte* src) {
  return static_cast<uint16_t>(src[0]) |
      (static_cast<uint16_t>(src[1]) << 8);
}

/** @brief Writes a 32-bit value in little-endian byte order. */
inline void write_le32(Byte* dest, uint32_t value) {
  dest[0] = static_cast<Byte>(value & 0xFF);
  dest[1] = static_cast<Byte>((value >> 8) & 0xFF);
  dest[2] = static_cast<Byte>((value >> 16) & 0xFF);
  dest[3] = static_cast<Byte>((value >> 24) & 0xFF);
}

/** @brief Reads a 32-bit little-endian value. */
inline uint32_t read_le32(const Byte* src) {
  return static_cast<uint32_t>(src[0]) |
      (static_cast<uint32_t>(src[1]) << 8) |
      (static_cast<uint32_t>(src[2]) << 16) |
      (static_cast<uint32_t>(src[3]) << 24);
}

/** @brief Writes a 64-bit value in little-endian byte order. */
inline void write_le64(Byte* dest, uint64_t value) {
  dest[0] = static_cast<Byte>(value & 0xFF);
  dest[1] = static_cast<Byte>((value >> 8) & 0xFF);
  dest[2] = static_cast<Byte>((value >> 16) & 0xFF);
  dest[3] = static_cast<Byte>((value >> 24) & 0xFF);
  dest[4] = static_cast<Byte>((value >> 32) & 0xFF);
  dest[5] = static_cast<Byte>((value >> 40) & 0xFF);
  dest[6] = static_cast<Byte>((value >> 48) & 0xFF);
  dest[7] = static_cast<Byte>((value >> 56) & 0xFF);
}

/** @brief Reads a 64-bit little-endian value. */
inline uint64_t read_le64(const Byte* src) {
  return static_cast<uint64_t>(src[0]) |
      (static_cast<uint64_t>(src[1]) << 8) |
      (static_cast<uint64_t>(src[2]) << 16) |
      (static_cast<uint64_t>(src[3]) << 24) |
      (static_cast<uint64_t>(src[4]) << 32) |
      (static_cast<uint64_t>(src[5]) << 40) |
      (static_cast<uint64_t>(src[6]) << 48) |
      (static_cast<uint64_t>(src[7]) << 56);
}

/**
 * @brief Decodes a PageHeader from its little-endian on-disk bytes.
 * @param data Pointer to the first byte of the header.
 * @return The decoded header in host byte order.
 */
inline PageHeader load_page_header_from_bytes(const Byte* data) {
  const Byte* cursor = data;
  PageHeader value{};
  value.page_lsn = static_cast<lsn_t>(read_le64(cursor));
  cursor += sizeof(uint64_t);

  value.next_page_id = static_cast<page_id_t>(read_le32(cursor));
  cursor += sizeof(uint32_t);

  value.prev_page_id = static_cast<page_id_t>(read_le32(cursor));
  cursor += sizeof(uint32_t);

  value.table_id = read_le16(cursor);
  cursor += sizeof(uint16_t);

  value.page_type = static_cast<PageType>(*cursor);
  cursor += sizeof(uint8_t);

  value.reserved = static_cast<uint8_t>(*cursor);
  return value;
}

/**
 * @brief Encodes a PageHeader into its little-endian on-disk bytes.
 * @param data Pointer to the first byte of the header.
 * @param value The header to encode.
 */
inline void store_page_header_to_bytes(Byte* data, const PageHeader& value) {
  Byte* cursor = data;
  write_le64(cursor, static_cast<uint64_t>(value.page_lsn));
  cursor += sizeof(uint64_t);

  write_le32(cursor, static_cast<uint32_t>(value.next_page_id));
  cursor += sizeof(uint32_t);

  write_le32(cursor, static_cast<uint32_t>(value.prev_page_id));
  cursor += sizeof(uint32_t);

  write_le16(cursor, value.table_id);
  cursor += sizeof(uint16_t);

  *cursor = static_cast<Byte>(value.page_type);
  cursor += sizeof(uint8_t);

  *cursor = static_cast<Byte>(value.reserved);
}

}
