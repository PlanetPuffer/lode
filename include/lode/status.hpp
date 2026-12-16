#pragma once

#include <cassert>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace lode {

/// Error category. `Corruption` (the data is bad) and `Internal` (the code is
/// wrong) are kept distinct: the difference tells an operator whom to call.
enum class Code : std::uint8_t {
    kOk,
    kNotFound,
    kAlreadyExists,
    kInvalidArgument,
    kCorruption,
    kIoError,
    kNoSpace,
    kUnimplemented,
    kInternal,
};

/// Outcome of an operation that returns no value. Default-constructed means
/// success. Shaped like the error half of `std::expected` so a later migration
/// is mechanical.
class [[nodiscard]] Status {
  public:
    Status() = default;

    static Status error(Code code, std::string detail) {
        assert(code != Code::kOk && "an error Status needs an error code");
        return Status(code, std::move(detail));
    }

    [[nodiscard]] bool ok() const noexcept { return code_ == Code::kOk; }

    [[nodiscard]] Code code() const noexcept { return code_; }

    /// Human-readable explanation. For people, never parsed.
    [[nodiscard]] std::string_view detail() const noexcept { return detail_; }

    explicit operator bool() const noexcept { return ok(); }

  private:
    Status(Code code, std::string detail) : code_(code), detail_(std::move(detail)) {}

    Code code_ = Code::kOk;
    std::string detail_;
};

/// Either a `T` or an error `Status`. Shaped like `std::expected<T, Status>`.
template<typename T>
class [[nodiscard]] Result {
  public:
    // Implicit by design, so `return value;` and `return status;` both work.
    Result(T value) : state_(std::move(value)) {}  // NOLINT(*-explicit-constructor)

    Result(Status status) : state_(std::move(status)) {  // NOLINT(*-explicit-constructor)
        assert(!std::get<Status>(state_).ok() && "Result built from an ok Status has no value");
    }

    [[nodiscard]] bool ok() const noexcept { return std::holds_alternative<T>(state_); }

    explicit operator bool() const noexcept { return ok(); }

    [[nodiscard]] T& value() & {
        assert(ok());
        return std::get<T>(state_);
    }

    [[nodiscard]] const T& value() const& {
        assert(ok());
        return std::get<T>(state_);
    }

    [[nodiscard]] T&& value() && {
        assert(ok());
        return std::get<T>(std::move(state_));
    }

    T& operator*() & { return value(); }

    const T& operator*() const& { return value(); }

    T* operator->() { return &value(); }

    const T* operator->() const { return &value(); }

    /// The error. Only meaningful when `!ok()`.
    [[nodiscard]] const Status& status() const {
        assert(!ok());
        return std::get<Status>(state_);
    }

  private:
    std::variant<T, Status> state_;
};

}  // namespace lode
