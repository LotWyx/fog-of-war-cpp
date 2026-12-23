// Модель ошибок библиотеки: std::expected<T, Error> вместо исключений.
#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>
#include <utility>

namespace fow {

enum class ErrorCode : std::uint8_t {
  Ok = 0,
  OutOfBounds,
  InvalidTeam,
  InvalidRadius,
  UnknownEntity,
  InvalidArgument,
  IoError,
  CorruptData,
};

[[nodiscard]] constexpr std::string_view to_string(ErrorCode code) noexcept {
  switch (code) {
    case ErrorCode::Ok: return "ok";
    case ErrorCode::OutOfBounds: return "out of bounds";
    case ErrorCode::InvalidTeam: return "invalid team";
    case ErrorCode::InvalidRadius: return "invalid radius";
    case ErrorCode::UnknownEntity: return "unknown entity";
    case ErrorCode::InvalidArgument: return "invalid argument";
    case ErrorCode::IoError: return "i/o error";
    case ErrorCode::CorruptData: return "corrupt data";
  }
  return "unknown";
}

struct Error {
  ErrorCode code = ErrorCode::Ok;
  std::string message;

  friend bool operator==(const Error&, const Error&) = default;
};

template <typename T>
using Result = std::expected<T, Error>;

[[nodiscard]] inline std::unexpected<Error> make_error(ErrorCode code, std::string message = {}) {
  if (message.empty()) {
    message = std::string(to_string(code));
  }
  return std::unexpected<Error>(Error{code, std::move(message)});
}

}  // namespace fow
