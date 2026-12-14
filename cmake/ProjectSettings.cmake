
# Shared compiler settings. Keep warnings useful without making third-party
# toolchain differences fail the build.

add_library(cfdworkbench_core STATIC
    ${PROJECT_SOURCE_DIR}/src/backends/common/process_backend.h
    ${PROJECT_SOURCE_DIR}/src/core/app_info.cpp
    ${PROJECT_SOURCE_DIR}/src/core/app_info.h
    ${PROJECT_SOURCE_DIR}/src/core/project_store.cpp
    ${PROJECT_SOURCE_DIR}/src/core/project_store.h
    ${PROJECT_SOURCE_DIR}/src/core/project_simulation_setup.cpp
    ${PROJECT_SOURCE_DIR}/src/core/project_simulation_setup.h
    ${PROJECT_SOURCE_DIR}/src/core/workspace_assets.cpp
    ${PROJECT_SOURCE_DIR}/src/core/workspace_assets.h
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/wsl_utils.cpp
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/wsl_utils.h
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/case_generator.cpp
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/case_generator.h
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/case_scaffold_generator.cpp
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/case_scaffold_generator.h
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/lid_driven_cavity_case_generator.cpp
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/lid_driven_cavity_case_generator.h
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/three_d_case_generator.cpp
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/three_d_case_generator.h
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/case_generation_workflow.cpp
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/case_generation_workflow.h
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/two_d_mesh_extruder.cpp
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/two_d_mesh_extruder.h
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/physics_configuration.cpp
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/physics_configuration.h
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/solver_execution.cpp
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/solver_execution.h
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/solver_monitoring.cpp
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/solver_monitoring.h
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/visualization_case.cpp
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/visualization_case.h
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/post_processing.cpp
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/post_processing.h
    ${PROJECT_SOURCE_DIR}/src/mesh/mesh_io.cpp
    ${PROJECT_SOURCE_DIR}/src/mesh/mesh_io.h
    ${PROJECT_SOURCE_DIR}/src/mesh/gmsh_meshing.cpp
    ${PROJECT_SOURCE_DIR}/src/mesh/gmsh_meshing.h
    ${PROJECT_SOURCE_DIR}/src/physics/engineering_model_setup.cpp
    ${PROJECT_SOURCE_DIR}/src/physics/multiphase_model.cpp
    ${PROJECT_SOURCE_DIR}/src/physics/multiphase_model.h
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/vof_case_generator.cpp
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/vof_case_generator.h
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/eulerian_case_generator.cpp
    ${PROJECT_SOURCE_DIR}/src/backends/openfoam/eulerian_case_generator.h
    ${PROJECT_SOURCE_DIR}/src/physics/engineering_model_setup.h
    ${PROJECT_SOURCE_DIR}/src/geometry/cad_geometry.cpp
    ${PROJECT_SOURCE_DIR}/src/geometry/cad_geometry.h
)

target_include_directories(cfdworkbench_core
    PUBLIC
        ${PROJECT_SOURCE_DIR}/src
)

target_compile_features(cfdworkbench_core PUBLIC cxx_std_17)

target_compile_definitions(cfdworkbench_core
    PUBLIC CFDWORKBENCH_VERSION="${PROJECT_VERSION}"
)

# ---------------------------------------------------------------------------
# OpenCASCADE CAD kernel
# ---------------------------------------------------------------------------

option(
    CFDWORKBENCH_ENABLE_OCCT
    "Enable native STEP/IGES/BREP/STL import through OpenCASCADE"
    ON
)

set(
    CFDWORKBENCH_OCCT_BIN_DIR
    ""
    CACHE PATH
    "Directory containing OpenCASCADE runtime DLLs on Windows"
)

if(CFDWORKBENCH_ENABLE_OCCT)

    # The Windows development workstation used for this project installs
    # OCCT 7.9.3 in the standard path below.  A fresh extraction has no
    # CMakeCache.txt, so discover that existing installation automatically
    # instead of silently compiling with native CAD disabled.  An explicitly
    # supplied OpenCASCADE_DIR always takes precedence.
    if(WIN32 AND (NOT OpenCASCADE_DIR OR
                  NOT EXISTS "${OpenCASCADE_DIR}/OpenCASCADEConfig.cmake"))
        set(_cfdw_default_occt_config_dir
            "C:/opencascade-7.9.3-vc14-64/opencascade-7.9.3-vc14-64/cmake")
        if(EXISTS "${_cfdw_default_occt_config_dir}/OpenCASCADEConfig.cmake")
            set(OpenCASCADE_DIR "${_cfdw_default_occt_config_dir}" CACHE PATH
                "Directory containing OpenCASCADEConfig.cmake" FORCE)
        endif()
    endif()

    # Import only the core geometry modules.
    # Do not import DataExchange, Visualization or Draw target sets:
    # OCCT 7.9.3 DataExchange targets reference Visualization targets
    # including TKV3d, which can introduce optional VTK dependencies.
    find_package(OpenCASCADE CONFIG QUIET COMPONENTS
        FoundationClasses
        ModelingData
        ModelingAlgorithms
    )

endif()

if(CFDWORKBENCH_ENABLE_OCCT AND OpenCASCADE_FOUND)

    # Automatically locate OCCT runtime DLLs on Windows.
    if(WIN32 AND NOT CFDWORKBENCH_OCCT_BIN_DIR AND OpenCASCADE_BINARY_DIR)
        set(CFDWORKBENCH_OCCT_BIN_DIR "${OpenCASCADE_BINARY_DIR}")
    endif()


    # Collect the OCCT installation's third-party runtime directories. OCCT's
    # own bin directory is not sufficient: its DLLs may depend on TBB,
    # FreeImage, FreeType, jemalloc, FFmpeg, OpenVR, and other bundled DLLs.
    # Keep these as directories (rather than copying arbitrary DLLs) and let
    # CTest prepend them using its native PATH list operation.
    set(CFDWORKBENCH_OCCT_RUNTIME_DIRS "")
    if(WIN32 AND OpenCASCADE_DIR)
        get_filename_component(_cfdw_occt_config_parent
            "${OpenCASCADE_DIR}" DIRECTORY)
        get_filename_component(_cfdw_occt_install_root
            "${_cfdw_occt_config_parent}" DIRECTORY)
        set(_cfdw_occt_thirdparty_root
            "${_cfdw_occt_install_root}/3rdparty-vc14-64")
        if(EXISTS "${_cfdw_occt_thirdparty_root}")
            file(GLOB_RECURSE _cfdw_occt_thirdparty_dlls CONFIGURE_DEPENDS
                LIST_DIRECTORIES FALSE
                "${_cfdw_occt_thirdparty_root}/*.dll")
            foreach(_cfdw_occt_thirdparty_dll IN LISTS _cfdw_occt_thirdparty_dlls)
                get_filename_component(_cfdw_occt_thirdparty_dir
                    "${_cfdw_occt_thirdparty_dll}" DIRECTORY)
                list(APPEND CFDWORKBENCH_OCCT_RUNTIME_DIRS
                    "${_cfdw_occt_thirdparty_dir}")
            endforeach()
            list(REMOVE_DUPLICATES CFDWORKBENCH_OCCT_RUNTIME_DIRS)
        endif()
    endif()

    if(NOT OpenCASCADE_INCLUDE_DIR AND NOT OpenCASCADE_INCLUDE_DIRS)
        message(FATAL_ERROR
            "OpenCASCADE was found but did not publish "
            "OpenCASCADE_INCLUDE_DIR(S). "
            "Check OpenCASCADE_DIR."
        )
    endif()

    if(OpenCASCADE_INCLUDE_DIR)
        target_include_directories(cfdworkbench_core SYSTEM PUBLIC
            "${OpenCASCADE_INCLUDE_DIR}"
        )
    elseif(OpenCASCADE_INCLUDE_DIRS)
        target_include_directories(cfdworkbench_core SYSTEM PUBLIC
            ${OpenCASCADE_INCLUDE_DIRS}
        )
    endif()

    if(OpenCASCADE_LIBRARY_DIR)
        target_link_directories(cfdworkbench_core PUBLIC
            "${OpenCASCADE_LIBRARY_DIR}"
        )
    endif()

    # OCCT 7.9.3 CAD import toolkits.
    # Use direct library names instead of OpenCASCADE_LIBRARIES or
    # DataExchange imported targets to avoid optional VTK dependencies.

    target_link_libraries(cfdworkbench_core PUBLIC
        TKernel
        TKMath
        TKG2d
        TKG3d
        TKGeomBase
        TKBRep
        TKGeomAlgo
        TKTopAlgo
        TKPrim
        TKMesh
        TKXSBase
        TKDE
        TKDESTEP
        TKDEIGES
        TKDESTL
    )

    target_compile_definitions(cfdworkbench_core PUBLIC
        CFDWORKBENCH_WITH_OCCT=1
    )

    message(STATUS
        "OpenCASCADE CAD kernel: enabled "
        "(${OpenCASCADE_MAJOR_VERSION}.${OpenCASCADE_MINOR_VERSION}.${OpenCASCADE_MAINTENANCE_VERSION})"
    )

    message(STATUS
        "OpenCASCADE include directory: ${OpenCASCADE_INCLUDE_DIR}"
    )

    message(STATUS
        "OpenCASCADE library directory: ${OpenCASCADE_LIBRARY_DIR}"
    )

    if(WIN32)
        message(STATUS
            "OpenCASCADE runtime directory: ${CFDWORKBENCH_OCCT_BIN_DIR}"
        )
    endif()

else()

    target_compile_definitions(cfdworkbench_core PUBLIC
        CFDWORKBENCH_WITH_OCCT=0
    )

    if(CFDWORKBENCH_ENABLE_OCCT)
        message(WARNING
            "OpenCASCADE was not found. Native CAD import is disabled. "
            "Check OpenCASCADE_DIR and the installed OCCT components."
        )
    else()
        message(STATUS
            "OpenCASCADE CAD kernel: explicitly disabled"
        )
    endif()

endif()

# ---------------------------------------------------------------------------
# Compiler settings
# ---------------------------------------------------------------------------

function(cfdworkbench_apply_compiler_settings target_name)

    set_target_properties(${target_name} PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED YES
        CXX_EXTENSIONS NO
    )

    if(MSVC)

        target_compile_options(${target_name} PRIVATE
            /W4
            /permissive-
            /Zc:__cplusplus
            /utf-8
            /EHsc
        )

    elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang|AppleClang")

        target_compile_options(${target_name} PRIVATE
            -Wall
            -Wextra
            -Wpedantic
        )

    endif()

endfunction()

cfdworkbench_apply_compiler_settings(cfdworkbench_core)
