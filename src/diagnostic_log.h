#pragma once

#include <QString>

namespace jule {

class DiagnosticLog final
{
public:
    static void initialize(const QString &appDataDirectory);
    static void recordStartupFailure();
};

} // namespace jule
