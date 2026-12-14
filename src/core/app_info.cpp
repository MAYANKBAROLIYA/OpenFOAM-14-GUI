#include "core/app_info.h"

#ifndef CFDWORKBENCH_VERSION
#error "CFDWORKBENCH_VERSION must be supplied by the CMake project."
#endif

namespace cfdworkbench::core {

std::string_view application_name() noexcept
{
    return "CFD Workbench";
}

std::string_view application_version() noexcept
{
    return CFDWORKBENCH_VERSION;
}

} // namespace cfdworkbench::core
