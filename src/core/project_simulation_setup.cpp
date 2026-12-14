#include "core/project_simulation_setup.h"

#include <cmath>
#include <cctype>
#include <iomanip>
#include <initializer_list>
#include <locale>
#include <map>
#include <regex>
#include <sstream>
#include <stdexcept>

namespace cfdworkbench::core {
namespace {

std::string number(double value)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(17) << value;
    return out.str();
}

bool parseBool(const std::string& value, const std::string& key)
{
    if (value == "true") return true;
    if (value == "false") return false;
    throw std::runtime_error("Invalid boolean in project simulation setup: " + key);
}

double parseDouble(const std::map<std::string, std::string>& values, const char* key)
{
    const auto found = values.find(key);
    if (found == values.end()) throw std::runtime_error(std::string("Missing project simulation setup key: ") + key);
    try {
        std::size_t consumed = 0;
        const double result = std::stod(found->second, &consumed);
        if (consumed != found->second.size() || !std::isfinite(result)) throw std::invalid_argument("number");
        return result;
    } catch (...) {
        throw std::runtime_error(std::string("Invalid finite number in project simulation setup: ") + key);
    }
}

bool parseVector3(const std::string& source, double (&values)[3])
{
    std::istringstream input(source);
    input.imbue(std::locale::classic());
    if (!(input >> values[0] >> values[1] >> values[2])) return false;
    input >> std::ws;
    return input.eof() && std::isfinite(values[0])
        && std::isfinite(values[1]) && std::isfinite(values[2]);
}

std::string encodeValue(const std::string& value)
{
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string encoded;
    encoded.reserve(value.size());
    for (unsigned char ch : value) {
        if (ch == '%' || ch == '\n' || ch == '\r' || ch == '=') {
            encoded.push_back('%');
            encoded.push_back(hex[(ch >> 4U) & 0x0FU]);
            encoded.push_back(hex[ch & 0x0FU]);
        } else {
            encoded.push_back(static_cast<char>(ch));
        }
    }
    return encoded;
}

std::string decodeValue(const std::string& value)
{
    const auto hexValue = [](char ch) -> int {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
        if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
        return -1;
    };
    std::string decoded;
    decoded.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '%') {
            decoded.push_back(value[i]);
            continue;
        }
        if (i + 2U >= value.size()) throw std::runtime_error("Malformed percent-escape in project simulation setup.");
        const int hi = hexValue(value[i + 1U]);
        const int lo = hexValue(value[i + 2U]);
        if (hi < 0 || lo < 0) throw std::runtime_error("Malformed percent-escape in project simulation setup.");
        decoded.push_back(static_cast<char>((hi << 4) | lo));
        i += 2U;
    }
    return decoded;
}

bool balancedDictionarySnippet(const std::string& source)
{
    if (source.size() > 64U * 1024U) return false;
    std::vector<char> stack;
    bool quoted = false;
    bool escaped = false;
    bool lineComment = false;
    bool blockComment = false;
    for (std::size_t i = 0; i < source.size(); ++i) {
        const char ch = source[i];
        const char next = i + 1U < source.size() ? source[i + 1U] : '\0';
        if (lineComment) { if (ch == '\n') lineComment = false; continue; }
        if (blockComment) { if (ch == '*' && next == '/') { blockComment = false; ++i; } continue; }
        if (quoted) {
            if (escaped) { escaped = false; continue; }
            if (ch == '\\') { escaped = true; continue; }
            if (ch == '"') quoted = false;
            continue;
        }
        if (ch == '/' && next == '/') { lineComment = true; ++i; continue; }
        if (ch == '/' && next == '*') { blockComment = true; ++i; continue; }
        if (ch == '"') { quoted = true; continue; }
        if (ch == '{' || ch == '(' || ch == '[') stack.push_back(ch);
        else if (ch == '}' || ch == ')' || ch == ']') {
            if (stack.empty()) return false;
            const char open = stack.back();
            if ((ch == '}' && open != '{') || (ch == ')' && open != '(') || (ch == ']' && open != '[')) return false;
            stack.pop_back();
        }
    }
    if (quoted || blockComment || !stack.empty()) return false;
    // The user supplies entries inside the generated functions dictionary, not its wrapper.
    static const std::regex wrapper(R"((^|\n)\s*functions\s*\{)", std::regex::icase);
    return !std::regex_search(source, wrapper);
}

unsigned parseUnsigned(const std::map<std::string, std::string>& values, const char* key)
{
    const auto found = values.find(key);
    if (found == values.end()) throw std::runtime_error(std::string("Missing project simulation setup key: ") + key);
    try {
        std::size_t consumed = 0;
        const auto result = std::stoul(found->second, &consumed);
        if (consumed != found->second.size() || result > 100000000UL) throw std::invalid_argument("integer");
        return static_cast<unsigned>(result);
    } catch (...) {
        throw std::runtime_error(std::string("Invalid non-negative integer in project simulation setup: ") + key);
    }
}

} // namespace

std::vector<std::string> validateProjectSimulationSetup(const ProjectSimulationSetup& s)
{
    std::vector<std::string> errors;
    if (s.time_mode != "steady" && s.time_mode != "transient")
        errors.emplace_back("Simulation mode must be steady or transient.");
    if (s.pressure_velocity_coupling != "SIMPLE" && s.pressure_velocity_coupling != "PISO"
        && s.pressure_velocity_coupling != "PIMPLE")
        errors.emplace_back("Pressure-velocity coupling must be SIMPLE, PISO or PIMPLE.");
    // Dictionaries are edited independently. A temporary cross-dictionary
    // mismatch (for example changing ddtSchemes before changing SIMPLE/PIMPLE)
    // is allowed while configuring the project. ThreeDCaseGenerator validates
    // the combined fvSchemes/fvSolution configuration before writing a case.
    static const std::regex safeDdt(R"(^[A-Za-z0-9_(). +*/=-]+$)");
    if (s.ddt_scheme.empty() || !std::regex_match(s.ddt_scheme, safeDdt))
        errors.emplace_back("Time discretisation must be a single safe Foundation 14 scheme expression.");
    if (s.d2dt2_scheme != "Euler")
        errors.emplace_back("Foundation 14 supports only Euler for d2dt2Schemes/default.");
    const auto validSchemeExpression = [&](const std::string& value, const char* label) {
        if (!value.empty() && !std::regex_match(value, safeDdt))
            errors.emplace_back(std::string(label) + " must be a single safe Foundation 14 scheme expression.");
    };
    validSchemeExpression(s.gradient_scheme, "Gradient scheme");
    validSchemeExpression(s.convection_scheme, "Momentum convection scheme");
    validSchemeExpression(s.turbulence_convection_scheme, "Turbulence convection scheme");
    validSchemeExpression(s.laplacian_scheme, "Laplacian scheme");
    validSchemeExpression(s.interpolation_scheme, "Interpolation scheme");
    validSchemeExpression(s.surface_normal_gradient_scheme, "Surface-normal gradient scheme");
    validSchemeExpression(s.wall_distance_method, "Wall-distance method");
    if (!std::isfinite(s.end_time) || s.end_time <= 0.0)
        errors.emplace_back("End time / iteration limit must be finite and greater than zero.");
    if (!std::isfinite(s.delta_t) || s.delta_t <= 0.0)
        errors.emplace_back("Time step deltaT must be finite and greater than zero.");
    if (s.write_interval == 0 || s.write_interval > 100000000U)
        errors.emplace_back("Write interval must be between 1 and 100000000.");
    if (!std::isfinite(s.write_interval_value) || s.write_interval_value <= 0.0)
        errors.emplace_back("controlDict writeInterval must be positive and finite.");
    if (s.n_correctors == 0 || s.n_correctors > 100U || s.n_outer_correctors == 0 || s.n_outer_correctors > 100U)
        errors.emplace_back("Pressure and outer corrector counts must be between 1 and 100.");
    if (s.n_non_orthogonal_correctors > 20U)
        errors.emplace_back("Non-orthogonal correctors must be between 0 and 20.");
    // Validate native controlDict values independently from fvSolution/fvSchemes.
    const auto oneOf = [](const std::string& value, std::initializer_list<const char*> allowed) {
        for (const char* candidate : allowed) if (value == candidate) return true;
        return false;
    };
    if (!oneOf(s.start_from, {"firstTime", "startTime", "latestTime"}))
        errors.emplace_back("controlDict startFrom must be firstTime, startTime or latestTime.");
    if (!oneOf(s.stop_at, {"endTime", "noWriteNow", "writeNow", "nextWrite"}))
        errors.emplace_back("controlDict stopAt must be endTime, noWriteNow or writeNow.");
    if (!oneOf(s.write_control, {"timeStep", "runTime", "adjustableRunTime", "cpuTime", "clockTime"}))
        errors.emplace_back("controlDict writeControl must use a supported native OpenFOAM write control.");
    if (!oneOf(s.write_format, {"ascii", "binary"}))
        errors.emplace_back("controlDict writeFormat must be ascii or binary.");
    if (!oneOf(s.time_format, {"fixed", "scientific", "general"}))
        errors.emplace_back("controlDict timeFormat must be fixed, scientific or general.");
    if (s.start_time < 0.0 || !std::isfinite(s.start_time)) errors.emplace_back("controlDict startTime must be finite and non-negative.");
    if (s.purge_write > 1000000U || s.write_precision < 1U || s.write_precision > 16U
        || s.time_precision < 1U || s.time_precision > 16U)
        errors.emplace_back("controlDict purgeWrite/writePrecision/timePrecision is outside the supported range.");
    if (!std::isfinite(s.max_co) || s.max_co <= 0.0)
        errors.emplace_back("controlDict maxCo must be positive and finite.");

    // Validate common native fvSolution linear-solver controls.
    static const std::regex safeWord(R"(^[A-Za-z][A-Za-z0-9_]*$)");
    const auto solverNameValid = [&](const std::string& value, const char* label) {
        if (!std::regex_match(value, safeWord)) errors.emplace_back(std::string(label) + " must be a native identifier.");
    };
    solverNameValid(s.p_solver, "fvSolution p solver");
    solverNameValid(s.p_smoother, "fvSolution p smoother");
    solverNameValid(s.u_solver, "fvSolution U solver");
    solverNameValid(s.u_smoother, "fvSolution U smoother");
    const auto positiveFinite = [&](double value, const char* label) {
        if (!std::isfinite(value) || value <= 0.0) errors.emplace_back(std::string(label) + " must be positive and finite.");
    };
    positiveFinite(s.p_tolerance, "fvSolution p tolerance");
    positiveFinite(s.u_tolerance, "fvSolution U tolerance");
    positiveFinite(s.p_final_tolerance, "fvSolution pFinal tolerance");
    positiveFinite(s.u_final_tolerance, "fvSolution UFinal tolerance");
    positiveFinite(s.p_residual_control, "fvSolution p residualControl");
    positiveFinite(s.u_residual_control, "fvSolution U residualControl");
    if (!std::isfinite(s.p_rel_tol) || s.p_rel_tol < 0.0 || !std::isfinite(s.u_rel_tol) || s.u_rel_tol < 0.0
        || !std::isfinite(s.p_final_rel_tol) || s.p_final_rel_tol < 0.0
        || !std::isfinite(s.u_final_rel_tol) || s.u_final_rel_tol < 0.0)
        errors.emplace_back("fvSolution relTol values must be finite and non-negative.");
    if (s.p_max_iter == 0 || s.p_max_iter > 10000000U || s.u_max_iter == 0 || s.u_max_iter > 10000000U)
        errors.emplace_back("fvSolution maxIter values must be between 1 and 10000000.");
    if (!std::isfinite(s.p_relaxation) || s.p_relaxation <= 0.0 || s.p_relaxation > 1.0
        || !std::isfinite(s.u_relaxation) || s.u_relaxation <= 0.0 || s.u_relaxation > 1.0)
        errors.emplace_back("fvSolution relaxation factors must be in the interval (0, 1].");

    static const std::regex phaseMassFlux(R"(^alphaRhoPhi\.[A-Za-z_][A-Za-z0-9_.-]*$)");
    if (s.flow_field != "U" && s.flow_field != "phi" && s.flow_field != "rhoPhi"
        && !std::regex_match(s.flow_field, phaseMassFlux))
        errors.emplace_back("Flow field must be U, phi, rhoPhi or alphaRhoPhi.<phase>.");
    if (s.pressure_field != "p" && s.pressure_field != "p_rgh")
        errors.emplace_back("Pressure sampling field must be p or p_rgh.");
    if (s.force_coefficients) {
        if (s.force_patches.empty()) errors.emplace_back("Force coefficient monitoring requires at least one force patch.");
        if (!std::isfinite(s.reference_density) || s.reference_density <= 0.0
            || !std::isfinite(s.reference_velocity) || s.reference_velocity <= 0.0
            || !std::isfinite(s.reference_length) || s.reference_length <= 0.0
            || !std::isfinite(s.reference_area) || s.reference_area <= 0.0)
            errors.emplace_back("Force coefficient reference density, velocity, length and area must be positive and finite.");
    }
    if ((s.mass_balance || s.flow_rates || s.pressure_drop)
        && (s.inlet_patch.empty() || s.outlet_patch.empty()))
        errors.emplace_back("Mass-balance, paired flow-rate and pressure-drop monitoring require both inlet and outlet patch names.");
    const auto validWords = [](const std::string& words) {
        if (words.empty()) return true;
        static const std::regex token(R"(^[A-Za-z_][A-Za-z0-9_]*(\s+[A-Za-z_][A-Za-z0-9_]*)*$)");
        return std::regex_match(words, token);
    };
    if (!validWords(s.force_patches)) errors.emplace_back("Force patches must be space-separated OpenFOAM patch names.");
    const auto validWord = [](const std::string& word) {
        return word.empty() || std::regex_match(word, std::regex(R"(^[A-Za-z_][A-Za-z0-9_]*$)"));
    };
    if (!validWord(s.inlet_patch) || !validWord(s.outlet_patch))
        errors.emplace_back("Inlet and outlet must be valid OpenFOAM patch names.");
    double drag[3] = {}, lift[3] = {}, pitch[3] = {}, centre[3] = {};
    if (!parseVector3(s.drag_direction, drag) || !parseVector3(s.lift_direction, lift)
        || !parseVector3(s.pitch_axis, pitch) || !parseVector3(s.centre_of_rotation, centre)) {
        errors.emplace_back("Drag direction, lift direction, pitch axis and centre of rotation must each contain exactly three finite numbers.");
    } else {
        const auto nonzero = [](const double (&v)[3]) {
            return std::abs(v[0]) + std::abs(v[1]) + std::abs(v[2]) > 1.0e-14;
        };
        if (s.force_coefficients && (!nonzero(drag) || !nonzero(lift) || !nonzero(pitch)))
            errors.emplace_back("Force coefficient drag, lift and pitch-axis vectors must be non-zero.");
    }
    if (!s.custom_function_objects.empty() && !balancedDictionarySnippet(s.custom_function_objects))
        errors.emplace_back("User-defined function objects must be balanced OpenFOAM dictionary entries (maximum 64 KiB), without a functions{} wrapper.");
    if (s.parallel_processing_enabled
        && (s.decompose_par_dictionary.empty() || !balancedDictionarySnippet(s.decompose_par_dictionary)))
        errors.emplace_back("Enabled parallel processing requires a balanced native system/decomposeParDict (maximum 64 KiB).");
    return errors;
}

std::string serializeProjectSimulationSetup(const ProjectSimulationSetup& s)
{
    const auto errors = validateProjectSimulationSetup(s);
    if (!errors.empty()) throw std::runtime_error(errors.front());
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "schema=8\n"
        << "time_mode=" << s.time_mode << '\n'
        << "pressure_velocity_coupling=" << s.pressure_velocity_coupling << '\n'
        << "ddt_scheme=" << s.ddt_scheme << '\n'
        << "d2dt2_scheme=" << s.d2dt2_scheme << '\n'
        << "gradient_scheme=" << s.gradient_scheme << '\n'
        << "convection_scheme=" << s.convection_scheme << '\n'
        << "turbulence_convection_scheme=" << s.turbulence_convection_scheme << '\n'
        << "laplacian_scheme=" << s.laplacian_scheme << '\n'
        << "interpolation_scheme=" << s.interpolation_scheme << '\n'
        << "surface_normal_gradient_scheme=" << s.surface_normal_gradient_scheme << '\n'
        << "wall_distance_method=" << s.wall_distance_method << '\n'
        << "start_from=" << s.start_from << '\n'
        << "start_time=" << number(s.start_time) << '\n'
        << "stop_at=" << s.stop_at << '\n'
        << "end_time=" << number(s.end_time) << '\n'
        << "delta_t=" << number(s.delta_t) << '\n'
        << "write_control=" << s.write_control << '\n'
        << "write_interval=" << s.write_interval << '\n'
        << "write_interval_value=" << number(s.write_interval_value) << '\n'
        << "purge_write=" << s.purge_write << '\n'
        << "write_format=" << s.write_format << '\n'
        << "write_precision=" << s.write_precision << '\n'
        << "write_compression=" << (s.write_compression ? "true" : "false") << '\n'
        << "time_format=" << s.time_format << '\n'
        << "time_precision=" << s.time_precision << '\n'
        << "run_time_modifiable=" << (s.run_time_modifiable ? "true" : "false") << '\n'
        << "adjust_time_step=" << (s.adjust_time_step ? "true" : "false") << '\n'
        << "max_co=" << number(s.max_co) << '\n'
        << "n_correctors=" << s.n_correctors << '\n'
        << "n_outer_correctors=" << s.n_outer_correctors << '\n'
        << "n_non_orthogonal_correctors=" << s.n_non_orthogonal_correctors << '\n'
        << "p_solver=" << s.p_solver << '\n'
        << "p_smoother=" << s.p_smoother << '\n'
        << "p_tolerance=" << number(s.p_tolerance) << '\n'
        << "p_rel_tol=" << number(s.p_rel_tol) << '\n'
        << "p_max_iter=" << s.p_max_iter << '\n'
        << "p_final_tolerance=" << number(s.p_final_tolerance) << '\n'
        << "p_final_rel_tol=" << number(s.p_final_rel_tol) << '\n'
        << "u_solver=" << s.u_solver << '\n'
        << "u_smoother=" << s.u_smoother << '\n'
        << "u_tolerance=" << number(s.u_tolerance) << '\n'
        << "u_rel_tol=" << number(s.u_rel_tol) << '\n'
        << "u_max_iter=" << s.u_max_iter << '\n'
        << "u_final_tolerance=" << number(s.u_final_tolerance) << '\n'
        << "u_final_rel_tol=" << number(s.u_final_rel_tol) << '\n'
        << "p_residual_control=" << number(s.p_residual_control) << '\n'
        << "u_residual_control=" << number(s.u_residual_control) << '\n'
        << "p_relaxation=" << number(s.p_relaxation) << '\n'
        << "u_relaxation=" << number(s.u_relaxation) << '\n'
        << "parallel_processing_enabled=" << (s.parallel_processing_enabled ? "true" : "false") << '\n'
        << "decompose_par_dictionary=" << encodeValue(s.decompose_par_dictionary) << '\n'
        << "residual_monitor=" << (s.residual_monitor ? "true" : "false") << '\n'
        << "force_coefficients=" << (s.force_coefficients ? "true" : "false") << '\n'
        << "mass_balance=" << (s.mass_balance ? "true" : "false") << '\n'
        << "flow_rates=" << (s.flow_rates ? "true" : "false") << '\n'
        << "pressure_drop=" << (s.pressure_drop ? "true" : "false") << '\n'
        << "force_patches=" << s.force_patches << '\n'
        << "inlet_patch=" << s.inlet_patch << '\n'
        << "outlet_patch=" << s.outlet_patch << '\n'
        << "flow_field=" << s.flow_field << '\n'
        << "pressure_field=" << s.pressure_field << '\n'
        << "reference_density=" << number(s.reference_density) << '\n'
        << "reference_velocity=" << number(s.reference_velocity) << '\n'
        << "reference_length=" << number(s.reference_length) << '\n'
        << "reference_area=" << number(s.reference_area) << '\n'
        << "drag_direction=" << s.drag_direction << '\n'
        << "lift_direction=" << s.lift_direction << '\n'
        << "pitch_axis=" << s.pitch_axis << '\n'
        << "centre_of_rotation=" << s.centre_of_rotation << '\n'
        << "custom_function_objects=" << encodeValue(s.custom_function_objects) << '\n';
    return out.str();
}

ProjectSimulationSetup deserializeProjectSimulationSetup(const std::string& serialized)
{
    std::map<std::string, std::string> values;
    std::istringstream input(serialized);
    std::string line;
    while (std::getline(input, line)) {
        if (line.empty()) continue;
        const auto eq = line.find('=');
        if (eq == std::string::npos || eq == 0 || !values.emplace(line.substr(0, eq), line.substr(eq + 1)).second)
            throw std::runtime_error("Malformed or duplicate project simulation setup entry.");
    }
    const auto get = [&](const char* key) -> const std::string& {
        const auto it = values.find(key);
        if (it == values.end()) throw std::runtime_error(std::string("Missing project simulation setup key: ") + key);
        return it->second;
    };
    const std::string schema = get("schema");
    if (schema != "1" && schema != "2" && schema != "3" && schema != "4"
        && schema != "5" && schema != "6" && schema != "7" && schema != "8")
        throw std::runtime_error("Unsupported project simulation setup schema.");
    ProjectSimulationSetup s;
    s.time_mode = get("time_mode");
    s.pressure_velocity_coupling = get("pressure_velocity_coupling");
    s.ddt_scheme = get("ddt_scheme");
    if (schema == "8") s.d2dt2_scheme = get("d2dt2_scheme");
    if (schema == "5" || schema == "6" || schema == "7" || schema == "8") {
        s.start_from = get("start_from");
        s.start_time = parseDouble(values, "start_time");
        s.stop_at = get("stop_at");
        s.write_control = get("write_control");
        s.write_interval_value = parseDouble(values, "write_interval_value");
        s.purge_write = parseUnsigned(values, "purge_write");
        s.write_format = get("write_format");
        s.write_precision = parseUnsigned(values, "write_precision");
        s.write_compression = parseBool(get("write_compression"), "write_compression");
        s.time_format = get("time_format");
        s.time_precision = parseUnsigned(values, "time_precision");
        s.run_time_modifiable = parseBool(get("run_time_modifiable"), "run_time_modifiable");
        s.adjust_time_step = parseBool(get("adjust_time_step"), "adjust_time_step");
        s.max_co = parseDouble(values, "max_co");
        s.p_solver = get("p_solver");
        s.p_smoother = get("p_smoother");
        s.p_tolerance = parseDouble(values, "p_tolerance");
        s.p_rel_tol = parseDouble(values, "p_rel_tol");
        s.p_max_iter = parseUnsigned(values, "p_max_iter");
        s.p_final_tolerance = parseDouble(values, "p_final_tolerance");
        s.p_final_rel_tol = parseDouble(values, "p_final_rel_tol");
        s.u_solver = get("u_solver");
        s.u_smoother = get("u_smoother");
        s.u_tolerance = parseDouble(values, "u_tolerance");
        s.u_rel_tol = parseDouble(values, "u_rel_tol");
        s.u_max_iter = parseUnsigned(values, "u_max_iter");
        s.u_final_tolerance = parseDouble(values, "u_final_tolerance");
        s.u_final_rel_tol = parseDouble(values, "u_final_rel_tol");
        s.p_residual_control = parseDouble(values, "p_residual_control");
        s.u_residual_control = parseDouble(values, "u_residual_control");
        s.p_relaxation = parseDouble(values, "p_relaxation");
        s.u_relaxation = parseDouble(values, "u_relaxation");
    }
    if (schema == "3" || schema == "4" || schema == "5" || schema == "6" || schema == "7" || schema == "8") {
        s.gradient_scheme = get("gradient_scheme");
        s.convection_scheme = get("convection_scheme");
        s.turbulence_convection_scheme = get("turbulence_convection_scheme");
        s.laplacian_scheme = get("laplacian_scheme");
        s.interpolation_scheme = get("interpolation_scheme");
        s.surface_normal_gradient_scheme = get("surface_normal_gradient_scheme");
        s.wall_distance_method = get("wall_distance_method");
    }
    s.end_time = parseDouble(values, "end_time");
    s.delta_t = parseDouble(values, "delta_t");
    s.write_interval = parseUnsigned(values, "write_interval");
    if (schema != "5" && schema != "6" && schema != "7" && schema != "8") s.write_interval_value = static_cast<double>(s.write_interval);
    s.n_correctors = parseUnsigned(values, "n_correctors");
    s.n_outer_correctors = parseUnsigned(values, "n_outer_correctors");
    s.n_non_orthogonal_correctors = parseUnsigned(values, "n_non_orthogonal_correctors");
    s.residual_monitor = parseBool(get("residual_monitor"), "residual_monitor");
    s.force_coefficients = parseBool(get("force_coefficients"), "force_coefficients");
    s.mass_balance = parseBool(get("mass_balance"), "mass_balance");
    s.flow_rates = parseBool(get("flow_rates"), "flow_rates");
    if (schema == "4" || schema == "5" || schema == "6" || schema == "7" || schema == "8") s.pressure_drop = parseBool(get("pressure_drop"), "pressure_drop");
    s.force_patches = get("force_patches");
    s.inlet_patch = get("inlet_patch");
    s.outlet_patch = get("outlet_patch");
    s.flow_field = get("flow_field");
    if (schema == "7" || schema == "8") s.pressure_field = get("pressure_field");
    s.reference_density = parseDouble(values, "reference_density");
    s.reference_velocity = parseDouble(values, "reference_velocity");
    s.reference_length = parseDouble(values, "reference_length");
    s.reference_area = parseDouble(values, "reference_area");
    s.drag_direction = get("drag_direction");
    s.lift_direction = get("lift_direction");
    s.pitch_axis = get("pitch_axis");
    s.centre_of_rotation = get("centre_of_rotation");
    if (schema == "2" || schema == "3" || schema == "4" || schema == "5" || schema == "6" || schema == "7" || schema == "8") s.custom_function_objects = decodeValue(get("custom_function_objects"));
    if (schema == "6" || schema == "7" || schema == "8") {
        s.parallel_processing_enabled = parseBool(get("parallel_processing_enabled"), "parallel_processing_enabled");
        s.decompose_par_dictionary = decodeValue(get("decompose_par_dictionary"));
    }
    const auto errors = validateProjectSimulationSetup(s);
    if (!errors.empty()) throw std::runtime_error(errors.front());
    return s;
}

} // namespace cfdworkbench::core
