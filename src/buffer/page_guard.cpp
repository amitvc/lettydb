#include "buffer/page_guard.h"
#include <utility>
#include "buffer/buffer_pool_manager.h"
#include "storage/page.h"

namespace letty {

PageGuard::PageGuard() = default;

PageGuard::PageGuard(BufferPoolManager* bpm, Page* page)
    : bpm_(bpm), page_(page) {}

PageGuard::~PageGuard() {
  drop();
}

PageGuard::PageGuard(PageGuard&& other) noexcept
    : bpm_(other.bpm_), page_(other.page_) {
  other.bpm_ = nullptr;
  other.page_ = nullptr;
}

PageGuard& PageGuard::operator=(PageGuard&& other) noexcept {
  if (this != &other) {
    drop();
    bpm_ = other.bpm_;
    page_ = other.page_;
    other.bpm_ = nullptr;
    other.page_ = nullptr;
  }
  return *this;
}

void PageGuard::drop() {
  if (bpm_ != nullptr && page_ != nullptr) {
    bpm_->unpin_page(page_->get_page_id(), false);
    bpm_ = nullptr;
    page_ = nullptr;
  }
}

bool PageGuard::is_valid() const {
  return page_ != nullptr && bpm_ != nullptr;
}

PageGuard::operator bool() const {
  return is_valid();
}

page_id_t PageGuard::get_page_id() const {
  assert(page_ != nullptr);
  return page_->get_page_id();
}

char* PageGuard::get_data() {
  assert(page_ != nullptr);
  return page_->get_data();
}

const char* PageGuard::get_data() const {
  assert(page_ != nullptr);
  return page_->get_data();
}

char* PageGuard::get_body() {
  assert(page_ != nullptr);
  return page_->get_body();
}

const char* PageGuard::get_body() const {
  assert(page_ != nullptr);
  return page_->get_body();
}

void PageGuard::mark_dirty() {
  if (bpm_ != nullptr && page_ != nullptr) {
    bpm_->mark_page_dirty(page_->get_page_id());
  }
}

bool PageGuard::is_dirty() const {
  if (bpm_ == nullptr || page_ == nullptr) {
    return false;
  }
  return bpm_->is_page_dirty(page_->get_page_id());
}

Page* PageGuard::get_page() {
  return page_;
}

const Page* PageGuard::get_page() const {
  return page_;
}

SharedPageGuard::SharedPageGuard() = default;

SharedPageGuard::SharedPageGuard(BufferPoolManager* bpm, Page* page)
    : guard_(bpm, page) {
  if (guard_.is_valid()) {
    guard_.get_page()->lock_shared();
  }
}

SharedPageGuard::~SharedPageGuard() {
  drop();
}

SharedPageGuard::SharedPageGuard(SharedPageGuard&& other) noexcept
    : guard_(std::move(other.guard_)) {}

SharedPageGuard& SharedPageGuard::operator=(SharedPageGuard&& other) noexcept {
  if (this != &other) {
    drop();
    guard_ = std::move(other.guard_);
  }
  return *this;
}

void SharedPageGuard::drop() {
  if (guard_.is_valid()) {
    guard_.get_page()->unlock_shared();
    guard_.drop();
  }
}

bool SharedPageGuard::is_valid() const {
  return guard_.is_valid();
}

SharedPageGuard::operator bool() const {
  return is_valid();
}

page_id_t SharedPageGuard::get_page_id() const {
  return guard_.get_page_id();
}

const char* SharedPageGuard::get_data() const {
  return guard_.get_data();
}

const char* SharedPageGuard::get_body() const {
  return guard_.get_body();
}

const Page* SharedPageGuard::get_page() const {
  return guard_.get_page();
}

ExclusivePageGuard::ExclusivePageGuard() = default;

ExclusivePageGuard::ExclusivePageGuard(BufferPoolManager* bpm, Page* page)
    : guard_(bpm, page) {
  if (guard_.is_valid()) {
    guard_.get_page()->lock_exclusive();
  }
}

ExclusivePageGuard::~ExclusivePageGuard() {
  drop();
}

ExclusivePageGuard::ExclusivePageGuard(ExclusivePageGuard&& other) noexcept
    : guard_(std::move(other.guard_)) {}

ExclusivePageGuard& ExclusivePageGuard::operator=(ExclusivePageGuard&& other) noexcept {
  if (this != &other) {
    drop();
    guard_ = std::move(other.guard_);
  }
  return *this;
}

void ExclusivePageGuard::drop() {
  if (guard_.is_valid()) {
    guard_.get_page()->unlock_exclusive();
    guard_.drop();
  }
}

bool ExclusivePageGuard::is_valid() const {
  return guard_.is_valid();
}

ExclusivePageGuard::operator bool() const {
  return is_valid();
}

page_id_t ExclusivePageGuard::get_page_id() const {
  return guard_.get_page_id();
}

char* ExclusivePageGuard::get_data() {
  return guard_.get_data();
}

const char* ExclusivePageGuard::get_data() const {
  return guard_.get_data();
}

char* ExclusivePageGuard::get_body() {
  return guard_.get_body();
}

const char* ExclusivePageGuard::get_body() const {
  return guard_.get_body();
}

void ExclusivePageGuard::mark_dirty() {
  guard_.mark_dirty();
}

bool ExclusivePageGuard::is_dirty() const {
  return guard_.is_dirty();
}

Page* ExclusivePageGuard::get_page() {
  return guard_.get_page();
}

const Page* ExclusivePageGuard::get_page() const {
  return guard_.get_page();
}

}
