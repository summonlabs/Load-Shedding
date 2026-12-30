#pragma once

// The folder an example or the benchmark keeps its store in.

#include <filesystem>
#include <iostream>
#include <string>
#include <system_error>

#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace example {

inline std::filesystem::path path_of(const std::string& store) {
  return std::filesystem::path(std::u8string(store.begin(), store.end()));
}

/// Picks a folder that nobody else uses: one named after this process in the temporary
/// directory, or the one given on the command line, which must not exist yet because it is
/// removed at the end. Returns an empty string, after saying why, when there is none.
inline std::string choose_store(const char* given, const std::string& label) {
  std::error_code error;
  if (given != nullptr) {
    const std::filesystem::path chosen(given);
    if (std::filesystem::exists(chosen, error) || error) {
      std::cerr << "'" << given << "' exists already; name a folder that does not\n";
      return std::string();
    }
    const std::u8string text = chosen.u8string();
    return std::string(text.begin(), text.end());
  }
#if defined(_WIN32)
  const auto process = ::_getpid();
#else
  const auto process = ::getpid();
#endif
  const std::filesystem::path root = std::filesystem::temp_directory_path(error);
  if (error) {
    std::cerr << "there is no temporary directory: " << error.message() << "\n";
    return std::string();
  }
  const std::filesystem::path chosen = root / (label + "-" + std::to_string(process));
  std::filesystem::remove_all(chosen, error);  // left by an ended process of the same number
  const std::u8string text = chosen.u8string();
  return std::string(text.begin(), text.end());
}

inline void remove_store(const std::string& store) {
  std::error_code error;
  std::filesystem::remove_all(path_of(store), error);
}

}  // namespace example
