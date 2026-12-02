//
// Created by Amit Chavan on 11/30/26.
//

#pragma once
#include "index/index_key.h"
#include "storage/config.h"

namespace letty {
  class IndexKeyComparator {
   public:
	explicit IndexKeyComparator(IndexKeySchema schema);

	int compare(const Byte* lhs, size_t lhs_len,
				const Byte* rhs, size_t rhs_len) const;
	int compare(const IndexKey& lhs, const IndexKey& rhs) const;

	int compare_prefix(const Byte* lhs, size_t lhs_len,
					   const Byte* rhs, size_t rhs_len) const;
	int compare_prefix(const IndexKey& lhs, const IndexKey& rhs) const;

	int compare_with_rid(const Byte* lhs, size_t lhs_len, const RID& lhs_rid,
						 const Byte* rhs, size_t rhs_len, const RID& rhs_rid) const;
	int compare_with_rid(const IndexKey& lhs, const RID& lhs_rid,
						 const IndexKey& rhs, const RID& rhs_rid) const;

	const IndexKeySchema& get_schema() const { return schema_; }

   private:
	int compare_shared_columns(const Byte* lhs, size_t lhs_len,
							   const Byte* rhs, size_t rhs_len,
							   uint8_t& lhs_cols, uint8_t& rhs_cols) const;

	IndexKeySchema schema_;

  };
}
