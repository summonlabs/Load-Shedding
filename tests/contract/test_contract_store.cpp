// The store directory: what is removed, what is refused, and what a failed commit leaves.
#include <filesystem>
#include <string>

#include "contract/plant.hpp"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

using namespace ls_test;

namespace {

void read_only(const std::string& path, bool on) {
  const auto write = static_cast<std::filesystem::perms>(0222);
  std::filesystem::permissions(from_utf8(path), write,
                               on ? std::filesystem::perm_options::remove
                                  : std::filesystem::perm_options::add);
}

}  // namespace

LS_TEST(store, files_of_somebody_else_are_left_alone) {
  Plant plant;
  plant.ready();
  LS_REQUIRE_OK_STATUS(plant.engine.close());
  const char* names[] = {"notes.staging", "state-7.lsg", "state-0000000000000000000x.lsg", "backup.lsg",
                         "state-1.lsg.staging"};
  for (const char* name : names) {
    LS_CHECK(put_bytes(plant.file(name), "mine"));
  }
  const std::string residue = Plant::generation_name(999) + ".staging";
  LS_CHECK(put_bytes(plant.file(residue), "residue"));
  LS_CHECK(put_bytes(plant.file("HEAD.staging"), "residue"));
  LS_CHECK(put_bytes(plant.file(Plant::generation_name(999)), "never committed"));
  LS_REQUIRE_OK_STATUS(plant.open());
  LS_REQUIRE_OK(plant.plan(1'000, 11));
  for (const char* name : names) {
    LS_CHECK_MSG(plant.exists(name), std::string(name) + " was removed");
  }
  LS_CHECK(!plant.exists(residue));
  LS_CHECK(!plant.exists("HEAD.staging"));
  LS_CHECK(!plant.exists(Plant::generation_name(999)));
}

LS_TEST(store, a_stray_file_does_not_keep_a_new_store_from_beginning) {
  Plant plant;
  std::filesystem::create_directories(from_utf8(plant.options.store_directory));
  LS_CHECK(put_bytes(plant.file("report.lsg"), "mine"));
  LS_REQUIRE_OK_STATUS(plant.open());
  LS_CHECK(plant.exists("report.lsg"));
}

LS_TEST(store, a_store_that_lost_its_state_is_not_begun_again) {
  Plant plant;
  plant.ready();
  const std::uint64_t generation = plant.engine.commit().generation;
  LS_REQUIRE_OK_STATUS(plant.engine.close());
  std::filesystem::remove(from_utf8(plant.file("HEAD")));
  std::filesystem::remove(from_utf8(plant.file(Plant::generation_name(generation))));
  std::filesystem::remove(from_utf8(plant.file(Plant::generation_name(generation - 1))));
  LS_REQUIRE_STATUS(plant.open(), StatusCode::Corrupt);
  LS_CHECK(plant.exists("WATERMARK"));
}

LS_TEST(store, a_first_commit_that_fails_leaves_a_store_that_opens) {
  Plant plant;
  // Something in the place of the staged marker makes the first commit fail before its
  // commit point.
  std::filesystem::create_directories(from_utf8(plant.file("HEAD.staging")) / "blocker");
  LS_CHECK(!plant.open().ok());
  std::filesystem::remove_all(from_utf8(plant.file("HEAD.staging")));
  LS_REQUIRE_OK_STATUS(plant.open());
  LS_CHECK_EQ(plant.engine.commit().generation, std::uint64_t{1});
}

LS_TEST(store, a_commit_whose_marker_cannot_be_replaced_did_not_happen) {
  Plant plant;
  plant.ready();
  const std::uint64_t before = plant.engine.commit().generation;
  read_only(plant.file("HEAD"), true);
  const auto refused = plant.plan(1'000, 11);
  read_only(plant.file("HEAD"), false);
#if defined(_WIN32)
  LS_CHECK(!refused.ok());
  LS_CHECK_EQ(plant.engine.commit().generation, before);
  LS_CHECK_EQ(plant.engine.plan_count(), std::size_t{0});
  LS_CHECK(!plant.exists(Plant::generation_name(before + 1)));
#else
  (void)before;
#endif
  LS_REQUIRE_OK(plant.plan(1'000, 11));
  LS_CHECK(plant.sound());
}

LS_TEST(store, a_writer_publishes_only_on_top_of_what_it_adopted) {
  Plant plant;
  plant.ready();
  const std::string marker = file_bytes(plant.file("HEAD"));
  LS_REQUIRE_OK(plant.plan(1'000, 11));
  const std::string newer = file_bytes(plant.file("HEAD"));
  LS_CHECK(put_bytes(plant.file("HEAD"), marker));
  LS_REQUIRE_STATUS(plant.plan(1'000, 12), StatusCode::StaleAuthority);
  LS_CHECK(put_bytes(plant.file("HEAD"), newer));
  LS_REQUIRE_OK(plant.plan(1'000, 12));
}

LS_TEST(store, a_state_that_cannot_be_read_back_is_not_an_empty_one) {
  Plant plant;
  plant.ready();
  const std::string committed = Plant::generation_name(plant.engine.commit().generation);
  const std::string bytes = file_bytes(plant.file(committed));
  // The generation is gone and the commit fails: neither memory nor disk has a state now.
  std::filesystem::remove(from_utf8(plant.file(committed)));
  std::filesystem::create_directories(from_utf8(plant.file("HEAD.staging")) / "blocker");
  LS_CHECK(!plant.plan(1'000, 11).ok());
  std::filesystem::remove_all(from_utf8(plant.file("HEAD.staging")));
  LS_CHECK(!install_policy(plant.engine, make_default_policy()).ok());
  const AuthorityStatus authority = plant.engine.authority();
  LS_CHECK(!plant.engine
                .take_authority(authority.incarnation,
                                AuthorityEpoch::from_value(authority.epoch.value() + 1))
                .ok());
  LS_REQUIRE_OK_STATUS(plant.engine.close());
  LS_CHECK(put_bytes(plant.file(committed), bytes));
  LS_REQUIRE_OK_STATUS(plant.open());
  LS_CHECK_EQ(plant.engine.snapshot().loads.size(), std::size_t{4});
}

#if defined(_WIN32)
LS_TEST(store, residue_that_somebody_holds_does_not_keep_a_store_closed) {
  Plant plant;
  plant.ready();
  LS_REQUIRE_OK_STATUS(plant.engine.close());
  const std::string residue = plant.file(Plant::generation_name(999) + ".staging");
  LS_CHECK(put_bytes(residue, "residue"));
  const HANDLE held = ::CreateFileW(from_utf8(residue).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  LS_CHECK(held != INVALID_HANDLE_VALUE);
  const Status opened = plant.open();
  ::CloseHandle(held);
  LS_REQUIRE_OK_STATUS(opened);
  LS_REQUIRE_OK(plant.plan(1'000, 11));
  LS_CHECK(!std::filesystem::exists(from_utf8(residue)));
}
#endif
