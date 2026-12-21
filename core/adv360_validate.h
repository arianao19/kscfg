// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef KINESIS_ADV360_VALIDATE_H
#define KINESIS_ADV360_VALIDATE_H

#include <string>
#include <vector>

#include "adv360_layout.h"
#include "adv360_led.h"
#include "adv360_settings.h"

namespace kinesis {

enum ValidationSeverity {
    SEV_INFO = 0,
    SEV_WARNING,
    SEV_ERROR
};

struct ValidationIssue {
    ValidationSeverity severity;
    std::string code;
    int line; // 1-based, 0 if file-level
    std::string message;

    ValidationIssue() : severity(SEV_INFO), line(0) {}
};

struct ValidationReport {
    std::vector<ValidationIssue> issues;

    bool has_errors() const;
    bool has_warnings() const;
    int count(ValidationSeverity severity) const;
    void add(ValidationSeverity severity, const std::string &code, int line,
             const std::string &message);
};

void validate_adv360_layout(const Adv360Layout &layout, ValidationReport *report);
void validate_adv360_led(const Adv360LedFile &led, ValidationReport *report);
void validate_adv360_settings(const Adv360Settings &settings, ValidationReport *report);

} // namespace kinesis

#endif
