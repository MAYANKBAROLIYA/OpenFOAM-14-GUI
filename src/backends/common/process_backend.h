#pragma once

#include <string>
#include <vector>

namespace cfdworkbench::backends {

// Backend-neutral description of a process to be executed by a solver backend.
// Paths are backend-native: Windows paths for a native backend, Linux paths
// for the WSL/OpenFOAM adapter.
struct BackendCommand {
    std::string executable;
    std::vector<std::string> arguments;
    std::string working_directory;
};

class IProcessBackend {
public:
    virtual ~IProcessBackend() = default;

    [[nodiscard]] virtual std::string backendName() const = 0;
    [[nodiscard]] virtual bool isRunning() const noexcept = 0;
    virtual void launch(const BackendCommand& command) = 0;
    virtual void terminate() = 0;
};

} // namespace cfdworkbench::backends
