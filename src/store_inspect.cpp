#include "load_shedding/store.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "detail/crc32c.hpp"
#include "detail/durable_store.hpp"
#include "detail/platform_io.hpp"
#include "load_shedding/limits.hpp"

namespace load_shedding {
namespace {

bool is_known_name(std::string_view name) {
  if (name == store_format::kCommitMarkerName || name == store_format::kWatermarkName ||
      name == store_format::kLockName) {
    return true;
  }
  return name == std::string(store_format::kLockName) + ".owner" ||
         detail::is_staging_file_name(name) || detail::parse_state_file_name(name).ok();
}

}  // namespace

Result<StoreAudit> inspect_store(const std::string& directory) {
  StoreAudit audit;
  audit.directory = directory;
  audit.format_version = store_format::kFormatVersion;
  audit.unsynchronized = true;

  const Status path_valid = detail::validate_store_path(directory);
  if (!path_valid.ok()) {
    if (directory.empty() || directory.size() > 4096 || directory.find('\0') != std::string::npos ||
        !is_valid_utf8(directory)) {
      return path_valid;  // no path to look at
    }
    audit.findings.push_back("path: " + path_valid.message());
  }
  const std::filesystem::path root = detail::path_from_utf8(directory);
  if (!detail::file_exists(root)) {
    return Status::error(StatusCode::NotFound, "store directory '" + directory + "' does not exist");
  }
  auto entries = detail::list_directory(root);
  if (!entries.ok()) {
    return entries.status();
  }

  for (const detail::DirectoryEntry& entry : entries.value()) {
    if (!is_known_name(entry.name)) {
      audit.stray_files.push_back(entry.name);
      audit.findings.push_back("stray file '" + entry.name + "' is not part of the store format");
    } else if (detail::is_staging_file_name(entry.name)) {
      audit.findings.push_back("staging residue '" + entry.name +
                               "' is present, which means a publication did not finish");
    }
  }

  const std::filesystem::path marker_path = root / std::string(store_format::kCommitMarkerName);
  if (!detail::file_exists(marker_path)) {
    audit.commit_marker_present = false;
    audit.findings.push_back("the store has no commit marker");
  } else {
    audit.commit_marker_present = true;
    auto content = detail::read_file_bounded(marker_path, 4096);
    if (!content.ok()) {
      audit.findings.push_back("commit marker: " + content.message());
    } else {
      auto marker = detail::parse_commit_marker(content.value());
      if (marker.ok()) {
        audit.commit_marker_valid = true;
        audit.commit = marker.value();
      } else {
        audit.findings.push_back(marker.message());
      }
    }
  }

  const std::filesystem::path watermark_path = root / std::string(store_format::kWatermarkName);
  if (detail::file_exists(watermark_path)) {
    auto content = detail::read_file_bounded(watermark_path, 4096);
    if (!content.ok()) {
      audit.findings.push_back("rollback watermark: " + content.message());
    } else if (auto watermark = detail::parse_rollback_watermark(content.value()); !watermark.ok()) {
      audit.findings.push_back(watermark.message());
    } else {
      const std::uint64_t generation = watermark.value();
      audit.watermark_present = true;
      audit.watermark_generation = generation;
      if (audit.commit_marker_valid && audit.commit.generation < generation) {
        audit.rollback_detected = true;
        audit.findings.push_back("commit marker names generation " +
                                 std::to_string(audit.commit.generation) +
                                 " but the rollback watermark records " +
                                 std::to_string(generation));
      }
    }
  }

  for (const detail::DirectoryEntry& entry : entries.value()) {
    if (!entry.regular_file) {
      continue;
    }
    auto generation = detail::parse_state_file_name(entry.name);
    if (!generation.ok()) {
      continue;
    }
    StoreGenerationInfo info;
    info.generation = generation.value();
    info.file_name = entry.name;
    info.bytes = entry.bytes;
    info.committed = audit.commit_marker_valid && info.generation == audit.commit.generation;
    auto content = detail::read_file_bounded(root / entry.name, limits::kMaxStateBytes + 4096);
    if (!content.ok()) {
      info.note = content.message();
      audit.findings.push_back("generation " + std::to_string(info.generation) + ": " + info.note);
      audit.generations.push_back(std::move(info));
      continue;
    }
    info.digest = Digest::of(content.value());
    const auto decoded = detail::decode_generation_file(content.value());
    info.verified = decoded.ok();
    info.decodable = decoded.ok();
    if (!decoded.ok()) {
      info.note = decoded.message();
    }
    if (info.committed && !(info.digest == audit.commit.state_digest)) {
      info.verified = false;
      info.note = "digest does not match the commit marker";
      audit.findings.push_back("committed generation does not match the commit marker digest");
    }
    if (info.committed) {
      // The audit runs beside a writer at work: it reads and removes nothing.
      if (decoded.ok() && info.verified) {
        audit.state_readable = true;
        audit.load_count = decoded.value().snapshot.loads.size();
        audit.plan_count = decoded.value().plans.size();
        audit.effect_count = decoded.value().effects.size();
        audit.audit_count = decoded.value().audit.size();
        audit.recovery_count = decoded.value().recoveries.size();
      } else if (!decoded.ok()) {
        audit.findings.push_back("committed generation does not decode: " + decoded.message());
      }
    } else if (audit.commit_marker_valid && info.generation > audit.commit.generation) {
      audit.findings.push_back("generation " + std::to_string(info.generation) +
                               " was published but never committed");
    } else if (!decoded.ok()) {
      audit.findings.push_back("retained generation " + std::to_string(info.generation) +
                               " is damaged: " + decoded.message());
    }
    audit.generations.push_back(std::move(info));
  }
  std::sort(audit.generations.begin(), audit.generations.end(),
            [](const StoreGenerationInfo& left, const StoreGenerationInfo& right) {
              return left.generation < right.generation;
            });
  if (audit.commit_marker_valid) {
    const bool present = std::any_of(audit.generations.begin(), audit.generations.end(),
                                     [&audit](const StoreGenerationInfo& info) {
                                       return info.generation == audit.commit.generation;
                                     });
    if (!present) {
      audit.findings.push_back("the committed generation file is missing");
    }
  }
  audit.clean = audit.findings.empty() && audit.commit_marker_valid;
  return audit;
}

}  // namespace load_shedding
