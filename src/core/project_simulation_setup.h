#pragma once

#include <string>
#include <vector>

namespace cfdworkbench::core {

// Project-level simulation intent. This is independent of a generated OpenFOAM
// case so settings can be prepared and persisted before a mesh/case exists.
// `engineering_model` remains the authoritative saved Physics configuration.
struct ProjectSimulationSetup {
    std::string time_mode = "steady";              // steady | transient
    std::string pressure_velocity_coupling = "SIMPLE"; // SIMPLE | PISO | PIMPLE
    std::string ddt_scheme = "steadyState";
    // Foundation 14 provides Euler as the supported second-time-derivative scheme.
    std::string d2dt2_scheme = "Euler";
    // Project-level fvSchemes selections. Empty means retain the Foundation 14
    // generator's mode/model-specific default; non-empty values are emitted verbatim
    // after conservative token validation.
    std::string gradient_scheme;
    std::string convection_scheme;
    std::string turbulence_convection_scheme;
    std::string laplacian_scheme;
    std::string interpolation_scheme;
    std::string surface_normal_gradient_scheme;
    std::string wall_distance_method;
    // system/controlDict (native OpenFOAM names)
    std::string start_from = "startTime";
    double start_time = 0.0;
    std::string stop_at = "endTime";
    double end_time = 1000.0;
    double delta_t = 1.0e-3;
    std::string write_control = "timeStep";
    unsigned write_interval = 50; // legacy integral interval retained for schema compatibility
    double write_interval_value = 50.0;
    unsigned purge_write = 0;
    std::string write_format = "ascii";
    unsigned write_precision = 8;
    bool write_compression = false;
    std::string time_format = "general";
    unsigned time_precision = 8;
    bool run_time_modifiable = true;
    bool adjust_time_step = false;
    double max_co = 0.8;

    // system/fvSolution (native OpenFOAM solver controls)
    unsigned n_correctors = 2;
    unsigned n_outer_correctors = 2;
    unsigned n_non_orthogonal_correctors = 0;
    std::string p_solver = "GAMG";
    std::string p_smoother = "GaussSeidel";
    double p_tolerance = 1.0e-8;
    double p_rel_tol = 0.05;
    unsigned p_max_iter = 1000;
    double p_final_tolerance = 1.0e-8;
    double p_final_rel_tol = 0.0;
    std::string u_solver = "smoothSolver";
    std::string u_smoother = "symGaussSeidel";
    double u_tolerance = 1.0e-8;
    double u_rel_tol = 0.1;
    unsigned u_max_iter = 1000;
    double u_final_tolerance = 1.0e-8;
    double u_final_rel_tol = 0.0;
    double p_residual_control = 1.0e-4;
    double u_residual_control = 1.0e-5;
    double p_relaxation = 0.3;
    double u_relaxation = 0.7;

    // Optional system/decomposeParDict configuration. Kept as native dictionary
    // text so Foundation-specific decomposition methods remain fully accessible.
    bool parallel_processing_enabled = false;
    std::string decompose_par_dictionary =
        "numberOfSubdomains 4;\nmethod scotch;\n";

    bool residual_monitor = true;
    bool force_coefficients = false;
    bool mass_balance = false;
    bool flow_rates = false;
    bool pressure_drop = false;
    std::string force_patches;
    std::string inlet_patch;
    std::string outlet_patch;
    std::string flow_field = "phi"; // U | phi | rhoPhi | alphaRhoPhi.<phase>
    std::string pressure_field = "p"; // p | p_rgh
    double reference_density = 1.0;
    double reference_velocity = 1.0;
    double reference_length = 1.0;
    double reference_area = 1.0;
    std::string drag_direction = "1 0 0";
    std::string lift_direction = "0 1 0";
    std::string pitch_axis = "0 0 1";
    std::string centre_of_rotation = "0 0 0";
    // Raw Foundation 14 function-object dictionary entries (without a functions{} wrapper).
    // Persisted with escaping so multi-line custom monitors survive project save/load.
    std::string custom_function_objects;
};

[[nodiscard]] std::vector<std::string> validateProjectSimulationSetup(
    const ProjectSimulationSetup& setup);
[[nodiscard]] std::string serializeProjectSimulationSetup(
    const ProjectSimulationSetup& setup);
[[nodiscard]] ProjectSimulationSetup deserializeProjectSimulationSetup(
    const std::string& serialized);

} // namespace cfdworkbench::core
