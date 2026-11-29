#pragma once

#include "storage/config.h"

namespace letty {

class Page;
class BufferPoolManager;

/**
 * @class PageGuard
 * @brief Move-only RAII guard for pages pinned in the BufferPoolManager.
 *
 * Ensures that a pinned Page is automatically unpinned via
 * `BufferPoolManager::unpin_page()` when the guard goes out of scope or when
 * `drop()` is called explicitly.
 *
 * Starts with `is_dirty = false`. Accessing page data via `get_data()` does not
 * mark the page dirty; callers that modify the page must call `mark_dirty()`
 * after the modification succeeds.
 */
class PageGuard {
 public:

  PageGuard();

  PageGuard(BufferPoolManager* bpm, Page* page);

  /**
   * Unpins the managed page (if valid) with its current dirty status.
   **/
  ~PageGuard();

  PageGuard(const PageGuard&) = delete;
  PageGuard& operator=(const PageGuard&) = delete;
  PageGuard(PageGuard&& other) noexcept;
  PageGuard& operator=(PageGuard&& other) noexcept;

  /**
   * @brief Explicitly unpins the managed page and resets the guard to invalid.
   *
   * Safe to call multiple times (idempotent).
   */
  void drop();

  bool is_valid() const;

  explicit operator bool() const;

  page_id_t get_page_id() const;

  /** @brief
   * Returns a mutable pointer to the 4 KB page buffer without marking dirty.
   **/
  char* get_data();

  /** @brief
   * Returns a read-only pointer to the 4 KB page buffer.
   **/
  const char* get_data() const;

  /** @brief
   * Returns a mutable pointer to the page body (after PageHeader).
   **/
  char* get_body();

  /** @brief
   * Returns a read-only pointer to the page body (after PageHeader).
   **/
  const char* get_body() const;

  /** @brief
   * Marks the managed page as dirty in the BufferPoolManager immediately.
   **/
  void mark_dirty();

  /** @brief
   * Returns true if the managed page is currently marked dirty in the BufferPoolManager.
   **/
  bool is_dirty() const;

  /** @brief
   * Returns the underlying mutable Page pointer.
   **/
  Page* get_page();

  const Page* get_page() const;

 private:
  BufferPoolManager* bpm_{nullptr};
  Page* page_{nullptr};
};


/**
 * @class SharedPageGuard
 * Move-only guard holding a pin and a shared (read) latch on a Page.
 * Releases the latch first, then unpins on drop/destruction.
 */
class SharedPageGuard {
 public:
  SharedPageGuard();
  SharedPageGuard(BufferPoolManager* bpm, Page* page);
  ~SharedPageGuard();

  SharedPageGuard(const SharedPageGuard&) = delete;
  SharedPageGuard& operator=(const SharedPageGuard&) = delete;

  SharedPageGuard(SharedPageGuard&& other) noexcept;
  SharedPageGuard& operator=(SharedPageGuard&& other) noexcept;

  void drop();
  bool is_valid() const;
  explicit operator bool() const;

  page_id_t get_page_id() const;
  const char* get_data() const;
  const char* get_body() const;
  const Page* get_page() const;

 private:
  PageGuard guard_;
};

/**
 * @class ExclusivePageGuard
 * Move-only guard holding a pin and an exclusive (write) latch on a Page.
 * Releases the latch first, then unpins on drop/destruction.
 */
class ExclusivePageGuard {
 public:
  ExclusivePageGuard();
  ExclusivePageGuard(BufferPoolManager* bpm, Page* page);
  ~ExclusivePageGuard();

  ExclusivePageGuard(const ExclusivePageGuard&) = delete;
  ExclusivePageGuard& operator=(const ExclusivePageGuard&) = delete;

  ExclusivePageGuard(ExclusivePageGuard&& other) noexcept;
  ExclusivePageGuard& operator=(ExclusivePageGuard&& other) noexcept;

  void drop();
  bool is_valid() const;
  explicit operator bool() const;

  page_id_t get_page_id() const;
  char* get_data();
  const char* get_data() const;
  char* get_body();
  const char* get_body() const;
  void mark_dirty();
  bool is_dirty() const;
  Page* get_page();
  const Page* get_page() const;

 private:
  PageGuard guard_;
};

}
