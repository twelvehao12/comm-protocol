#pragma once
#include <string>
#include <utility>
#include <variant>

namespace commcodec {
enum class ErrorCode {
    None = 0,
    InvalidArgument,
    OutOfRange,
    BufferTooSmall,
    InvalidFrame,
    InvalidEscape,
    ChecksumMismatch,
    InvalidConfiguration,
    UnknownCommand,
    TypeMismatch,
    MissingField,
    LengthMismatch,
    Unsupported,
    IoError,
    ParseError,
    InternalError
};

struct Error {
    ErrorCode code{ErrorCode::None};
    std::string message;
};

template <typename T>
class Result {
public:
    Result(T value) : data_(std::move(value)) {}
    Result(Error error) : data_(std::move(error)) {}
    static Result success(T value) { return Result(std::move(value)); }
    static Result failure(ErrorCode code, std::string message) {
        return Result(Error{code, std::move(message)});
    }
    bool ok() const { return std::holds_alternative<T>(data_); }
    explicit operator bool() const { return ok(); }
    T& value() { return std::get<T>(data_); }
    const T& value() const { return std::get<T>(data_); }
    T&& take() { return std::move(std::get<T>(data_)); }
    const Error& error() const { return std::get<Error>(data_); }
private:
    std::variant<T, Error> data_;
};

template <>
class Result<void> {
public:
    Result() = default;
    Result(Error error) : error_(std::move(error)), ok_(false) {}
    static Result success() { return Result(); }
    static Result failure(ErrorCode code, std::string message) {
        return Result(Error{code, std::move(message)});
    }
    bool ok() const { return ok_; }
    explicit operator bool() const { return ok_; }
    const Error& error() const { return error_; }
private:
    Error error_{};
    bool ok_{true};
};
}
