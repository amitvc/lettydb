//
// Created by Amit Chavan on 11/17/26.
//

#include "rollback_manager.h"
#include <functional>
#include <optional>
#include <queue>
#include <utility>

#include "buffer/buffer_pool_manager.h"
#include "storage/log_manager.h"
#include "storage/log_record.h"
#include "storage/log_apply.h"
#include "common/logger.h"

namespace letty {

RollbackManager::RollbackManager(LogManager& log_manager, BufferPoolManager& buffer_pool, std::string db_path)
    : log_manager_(log_manager),
      bpm_(buffer_pool),
      db_path_(std::move(db_path)) {}

bool RollbackManager::build_undo_clr(const LogRecord& record, CompensationPatch& clr) const {
  switch (record.header.type) {
    case LogRecordType::PAGE_UPDATE: {
      PagePatch patch{};
      if (!deserialize_page_patch(record.payload, patch)) {
        LOG_RECOVERY_MGR_ERROR("Failed to deserialize PAGE_UPDATE patch during undo_transactions");
        return false;
      }
      clr.page_id = patch.page_id;
      clr.kind = CompensationKind::BytePatch;
      clr.offset = patch.offset;
      clr.payload = patch.before_payload;
      break;
    }
    case LogRecordType::DB_METADATA_UPDATE: {
      DbMetadataPatch patch{};
      if (!deserialize_db_metadata_patch(record.payload, patch)) {
        LOG_RECOVERY_MGR_ERROR("Failed to deserialize DbMetadataPatch during undo_transactions");
        return false;
      }
      clr.page_id = DATABASE_HEADER_PAGE_ID; // DatabaseMetadata page is always page 0.
      clr.kind = CompensationKind::DbMetadataRestore;
	  serialize_db_metadata_state(patch.before, clr.payload);
      break;
    }

    case LogRecordType::PAGE_HEADER_UPDATE: {
      PageHeaderPatch patch{};
      if (!deserialize_page_header_patch(record.payload, patch)) {
        LOG_RECOVERY_MGR_ERROR("Failed to deserialize PageHeaderPatch during undo_transactions");
        return false;
      }
      clr.page_id = patch.page_id;
      clr.kind = CompensationKind::PageHeaderRestore;
	  serialize_page_header(patch.before, clr.payload);
	  break;
    }
    default:
      return false;
  }
  // undo_next_lsn is where this transaction's undo resumes next: the prev_lsn
  // of the record being compensated.
  clr.undo_next_lsn = record.header.prev_lsn;
  return true;
}

bool RollbackManager::undo_record(txn_id tran_id, const LogRecord& record, lsn_t& last_written_lsn) {
  CompensationPatch clr{};
  if (!build_undo_clr(record, clr)) {
    return false;
  }

  LogRecord clr_record{};
  if (!build_compensation_patch_record(tran_id, clr, clr_record)) {
    LOG_RECOVERY_MGR_ERROR("Failed to build CLR for txn {} page {}", tran_id, clr.page_id);
    return false;
  }
  clr_record.header.prev_lsn = last_written_lsn;

  lsn_t clr_lsn = log_manager_.append_record(clr_record);
  if (clr_lsn == INVALID_LSN) {
    LOG_RECOVERY_MGR_ERROR("Failed to append CLR for txn {} page {}", tran_id, clr.page_id);
    return false;
  }

  // Only mutate the page once the CLR justifying that mutation is durably
  // logged. Otherwise a crash between the write and this point would leave
  // the page undone but its page_lsn still pointing at the original
  // (now-undone) record, which a later redo pass would re-apply.
  PageGuard page_guard = bpm_.fetch_page_guard(clr.page_id);
  if (!page_guard) {
    page_guard = bpm_.allocate_page_guard(clr.page_id);
  }
  Page* page = page_guard.get_page();
  if (!page) {
    LOG_RECOVERY_MGR_ERROR("Undo could not fetch page {} for txn {}", clr.page_id, tran_id);
    return false;
  }

  if (!apply_compensation(page, clr)) {
    return false;
  }

  bpm_.update_dirtied_page_lsn(clr.page_id, clr_lsn);
  page->set_page_lsn(clr_lsn);
  page_guard.mark_dirty();
  last_written_lsn = clr_lsn;
  return true;
}

void RollbackManager::write_end_record(txn_id tran_id, lsn_t last_written_lsn) {
  LogRecord end_record{};
  if (!build_transaction_record(LogRecordType::END, tran_id, end_record)) {
    LOG_RECOVERY_MGR_ERROR("Failed to build END record for txn {}", tran_id);
    return;
  }
  end_record.header.prev_lsn = last_written_lsn;
  log_manager_.append_record(end_record);
}

void RollbackManager::rollback_transaction(txn_id tran_id, lsn_t last_lsn) {
  // Aborting one transaction is undoing a loser set of size one: the sweep
  // walks its chain to BEGIN, writing CLRs and a terminal END.
  undo_transactions({{tran_id, last_lsn}});
}

int RollbackManager::undo_transactions(const std::unordered_map<txn_id, lsn_t>& active_transactions) {
  if (active_transactions.empty()) {
    LOG_RECOVERY_MGR_INFO("Skipping Undo phase: no loser transactions in ATT");
    return 0;
  }

  LOG_RECOVERY_MGR_INFO("Starting Undo phase for {} loser transaction(s)", active_transactions.size());
  using UndoItem = std::pair<lsn_t, txn_id>;  // {next_undo_lsn, txn_id}
  std::priority_queue<UndoItem, std::vector<UndoItem>, std::less<UndoItem>> undo_heap;
  for (const auto& [txn, lsn] : active_transactions) {
    if (lsn != INVALID_LSN) {
      undo_heap.emplace(lsn, txn);
    }
  }
  std::unordered_map<txn_id, lsn_t> last_written_lsn = active_transactions;
  int pages_undone = 0;
  int clrs_skipped = 0;
  int txns_resolved = 0;

  while (!undo_heap.empty()) {
    auto [current_lsn, current_txn] = undo_heap.top();
    undo_heap.pop();

    std::optional<LogRecord> record_opt = log_manager_.read_record_at(current_lsn);
    if (!record_opt.has_value()) {
      LOG_RECOVERY_MGR_ERROR("Undo could not find log record for LSN {} (txn {})", current_lsn, current_txn);
      continue;
    }
    const LogRecord& record = record_opt.value();

    if (record.header.type == LogRecordType::BEGIN) {
      write_end_record(current_txn, last_written_lsn[current_txn]);
      txns_resolved++;
      LOG_RECOVERY_MGR_INFO("Undo completed rollback of txn {} at BEGIN LSN {}", current_txn, current_lsn);
      continue;
    }

    // A CLR is redo-only — never undone. Skip straight to the record it says to
    // undo next, so work already compensated in a prior crashed recovery isn't redone.
    if (record.header.type == LogRecordType::COMPENSATION) {
      CompensationPatch clr_patch{};
      lsn_t next_lsn = record.header.prev_lsn;
      if (deserialize_compensation_patch(record.payload, clr_patch)) {
        clrs_skipped++;
        next_lsn = clr_patch.undo_next_lsn;
        LOG_RECOVERY_MGR_DEBUG("Undo skipping CLR at LSN {} for txn {} -> jumping to undo_next_lsn {}",
                               current_lsn, current_txn, next_lsn);
      } else {
        LOG_RECOVERY_MGR_ERROR("Failed to deserialize COMPENSATION patch during undo_transactions");
      }
      if (next_lsn != INVALID_LSN) {
        undo_heap.emplace(next_lsn, current_txn);
      }
      continue;
    }

    // Any page-modifying record is reversed by applying its inverse and logging
    // a CLR. undo_record returns false for records it can't undo (which never
    // appear in a loser's chain), leaving the chain to advance normally.
    if (undo_record(current_txn, record, last_written_lsn[current_txn])) {
      pages_undone++;
    }
    if (record.header.prev_lsn != INVALID_LSN) {
      undo_heap.emplace(record.header.prev_lsn, current_txn);
    }
  }

  LOG_RECOVERY_MGR_INFO(
      "Undo phase complete: reversed={} updates, skipped_clrs={}, resolved_txns={}",
      pages_undone, clrs_skipped, txns_resolved);
  return pages_undone;
}

}
