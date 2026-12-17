#pragma once

#include <QString>

namespace jule {

class AppPaths final
{
public:
    static QString ensureAppDataDirectory();
};

} // namespace jule
