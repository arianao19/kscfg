// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_ERROR_H
#define KINESIS_ERROR_H

#include <string>

namespace kinesis {

enum ErrorCode {
    ERR_OK = 0,
    ERR_IO,
    ERR_PARSE,
    ERR_INVALID_ARGUMENT,
    ERR_VALIDATION,
    ERR_CONFLICT,
    ERR_NOT_FOUND,
    ERR_BUSY,
    ERR_PERMISSION,
    ERR_UNSUPPORTED,
    ERR_INTERNAL,
    ERR_CANCELLED
};

struct Error {
    ErrorCode code;
    std::string message;
    std::string detail;
    int line; // 1-based when relevant, 0 otherwise

    Error() : code(ERR_OK), line(0) {}
    bool ok() const { return code == ERR_OK; }
    void clear() {
        code = ERR_OK;
        message.clear();
        detail.clear();
        line = 0;
    }
};

inline Error make_error(ErrorCode code, const std::string &message,
                        int line = 0, const std::string &detail = std::string()) {
    Error e;
    e.code = code;
    e.message = message;
    e.line = line;
    e.detail = detail;
    return e;
}

} // namespace kinesis

#endif
