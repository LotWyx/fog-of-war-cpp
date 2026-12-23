// Минимальный разбор аргументов командной строки: позиционные аргументы
// и опции вида --key value / --flag. Ошибки — через std::expected.
#pragma once

#include <charconv>
#include <cstddef>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <vector>

#include "fow/error.hpp"

namespace fow::cli {

class Args {
 public:
  Args(int argc, char** argv) {
    const std::span<char*> all(argv, static_cast<std::size_t>(argc));
    for (std::size_t i = 1; i < all.size(); ++i) {
      std::string_view a = all[i];
      if (a.starts_with("--")) {
        a.remove_prefix(2);
        const bool has_value =
            i + 1 < all.size() && !std::string_view(all[i + 1]).starts_with("--");
        options_[std::string(a)] = has_value ? std::string(all[++i]) : std::string();
      } else {
        positional_.emplace_back(a);
      }
    }
  }

  [[nodiscard]] const std::vector<std::string>& positional() const noexcept { return positional_; }
  [[nodiscard]] bool has(const std::string& key) const { return options_.contains(key); }

  [[nodiscard]] std::optional<std::string> option(const std::string& key) const {
    if (auto it = options_.find(key); it != options_.end()) {
      return it->second;
    }
    return std::nullopt;
  }

  template <typename T>
  [[nodiscard]] Result<T> get(const std::string& key, T fallback) const {
    const auto raw = option(key);
    if (!raw) {
      return fallback;
    }
    if constexpr (std::is_same_v<T, std::string>) {
      return *raw;
    } else {
      return parse<T>(*raw, "--" + key);
    }
  }

  template <typename T>
  [[nodiscard]] static Result<T> parse(std::string_view text, const std::string& what) {
    T value{};
    const char* first = text.data();
    const char* last = text.data() + text.size();
    const auto [ptr, ec] = std::from_chars(first, last, value);
    if (ec != std::errc{} || ptr != last) {
      return make_error(ErrorCode::InvalidArgument,
                        "cannot parse " + what + " = '" + std::string(text) + "'");
    }
    return value;
  }

 private:
  std::vector<std::string> positional_;
  std::map<std::string, std::string, std::less<>> options_;
};

}  // namespace fow::cli
