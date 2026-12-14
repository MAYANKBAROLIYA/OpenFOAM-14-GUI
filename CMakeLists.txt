cmake_minimum_required(VERSION 3.25)

project(CFDWorkbench
    VERSION 0.8.0
    DESCRIPTION "A Windows desktop CFD workbench with an extensible solver backend"
    LANGUAGES CXX
)

include(CTest)

option(CFDWORKBENCH_BUILD_GUI "Build the Qt 6 desktop application" ON)
option(CFDWORKBENCH_ENABLE_VTK "Enable embedded OpenFOAM result visualization when a Qt 6-enabled VTK SDK is available" ON)
# The polished CAD/mesh viewport frontend is the VTK implementation. A
# Widgets-only fallback exists for deliberate portability/testing, but must
# not be selected silently for the normal Windows desktop release.
if(WIN32 AND CFDWORKBENCH_BUILD_GUI)
    set(_CFDWORKBENCH_REQUIRE_VTK_DEFAULT ON)
else()
    set(_CFDWORKBENCH_REQUIRE_VTK_DEFAULT OFF)
endif()
option(CFDWORKBENCH_REQUIRE_VTK "Fail configuration unless the original Qt 6 + VTK viewport frontend can be built" ${_CFDWORKBENCH_REQUIRE_VTK_DEFAULT})
set(CFDWORKBENCH_QT_ROOT "" CACHE PATH "Root directory of the Qt MSVC kit (for example C:/Qt/6.12.0/msvc2022_64)")

include(cmake/ProjectSettings.cmake)

# The handoff identifies the standard Qt Online Installer layout. Use it only
# when it exists; otherwise let CMake's package search paths or the user-supplied
# CFDWORKBENCH_QT_ROOT locate Qt.
if(CFDWORKBENCH_BUILD_GUI AND WIN32 AND NOT CFDWORKBENCH_QT_ROOT)
    set(_cfdw_default_qt_root "C:/Qt/6.12.0/msvc2022_64")
    if(EXISTS "${_cfdw_default_qt_root}/lib/cmake/Qt6/Qt6Config.cmake")
        set(CFDWORKBENCH_QT_ROOT "${_cfdw_default_qt_root}" CACHE PATH
            "Root directory of the Qt MSVC kit" FORCE)
    endif()
endif()

if(CFDWORKBENCH_BUILD_GUI)
    if(NOT WIN32)
        message(FATAL_ERROR
            "The CFD Workbench desktop target is configured for Windows 10/11 with MSVC 2022 x64. "
            "Set CFDWORKBENCH_BUILD_GUI=OFF to build the portable core tests on this platform.")
    endif()

    if(NOT MSVC)
        message(FATAL_ERROR
            "The Windows desktop build requires MSVC 2022 x64. Do not use MinGW.")
    endif()

    if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "CFD Workbench supports 64-bit Windows builds only.")
    endif()

    # MSVC_VERSION 1930-1949 corresponds to the Visual Studio 2022 toolset.
    if(MSVC_VERSION LESS 1930 OR MSVC_VERSION GREATER_EQUAL 1950)
        message(FATAL_ERROR
            "Expected the Visual Studio 2022 (v143) toolset; detected MSVC_VERSION=${MSVC_VERSION}.")
    endif()

    if(CFDWORKBENCH_QT_ROOT)
        list(PREPEND CMAKE_PREFIX_PATH "${CFDWORKBENCH_QT_ROOT}")
    endif()

    # Keep the existing Widgets-only GUI build available when VTK is not
    # installed. QVTK needs the Qt OpenGL modules, so request those only as
    # part of the optional VTK path below.
    find_package(Qt6 6.12 REQUIRED COMPONENTS Widgets)
    set(CMAKE_AUTOMOC ON)

    set(CFDWORKBENCH_WITH_VTK OFF)
    set(CFDWORKBENCH_RESULTS_VIEWPORT_SOURCE src/ui/results_viewport_stub.cpp)
    set(CFDWORKBENCH_GEOMETRY_VIEWPORT_SOURCE src/ui/viewport_placeholder.cpp)
    if(CFDWORKBENCH_ENABLE_VTK)
        find_package(Qt6 6.12 QUIET COMPONENTS OpenGL OpenGLWidgets)
        if(TARGET Qt6::OpenGL AND TARGET Qt6::OpenGLWidgets)
            find_package(VTK 9.2 QUIET COMPONENTS
                CommonCore
                CommonDataModel
                FiltersCore
                FiltersFlowPaths
                FiltersGeneral
                FiltersGeometry
                FiltersModeling
                FiltersSources
                GUISupportQt
                IOGeometry
                InteractionStyle
                InteractionWidgets
                RenderingAnnotation
                RenderingCore
                RenderingFreeType
                RenderingLOD
                RenderingOpenGL2
            )
        endif()
        if(TARGET Qt6::OpenGL AND TARGET Qt6::OpenGLWidgets
           AND VTK_FOUND AND TARGET VTK::GUISupportQt AND TARGET VTK::InteractionWidgets
           AND DEFINED VTK_QT_VERSION AND VTK_QT_VERSION STREQUAL "6")
            set(CFDWORKBENCH_WITH_VTK ON)
            set(CFDWORKBENCH_RESULTS_VIEWPORT_SOURCE src/ui/results_viewport_vtk.cpp)
            set(CFDWORKBENCH_GEOMETRY_VIEWPORT_SOURCE src/ui/viewport_placeholder_vtk.cpp)
            message(STATUS "CFD Workbench embedded OpenFOAM visualization: VTK ${VTK_VERSION} with Qt 6 enabled")
        else()
            message(WARNING
                "A compatible Qt 6-enabled VTK 9.2+ C++ SDK was not found. The application would use the "
                "painter-based fallback viewport, which does NOT reproduce the original VTK lighting, shading, "
                "or orientation widget. Set VTK_DIR to the Qt 6 + MSVC 2022 VTK SDK. "
                "The normal Windows GUI preset requires VTK; pass -DCFDWORKBENCH_REQUIRE_VTK=OFF only "
                "when the fallback appearance is intentional.")
        endif()
    endif()
    if(CFDWORKBENCH_REQUIRE_VTK AND NOT CFDWORKBENCH_WITH_VTK)
        message(FATAL_ERROR "CFDWORKBENCH_REQUIRE_VTK=ON but a VTK 9.2+ SDK built with Qt 6 was not found.")
    endif()

    # Resolve the Qt runtime location once, immediately after package
    # discovery, so it is available to both post-build deployment and tests.
    set(_cfdw_qt_core_location "")
    set(_cfdw_qt_bin_dir "")
    set(_cfdw_qt_root_dir "")
    get_target_property(_cfdw_qt_configs Qt6::Core IMPORTED_CONFIGURATIONS)
    foreach(_cfdw_qt_config IN LISTS _cfdw_qt_configs)
        get_target_property(_cfdw_qt_core_location
            Qt6::Core "IMPORTED_LOCATION_${_cfdw_qt_config}")
        if(_cfdw_qt_core_location)
            break()
        endif()
    endforeach()
    if(NOT _cfdw_qt_core_location)
        get_target_property(_cfdw_qt_core_location Qt6::Core IMPORTED_LOCATION)
    endif()
    if(_cfdw_qt_core_location)
        get_filename_component(_cfdw_qt_bin_dir
            "${_cfdw_qt_core_location}" DIRECTORY)
        get_filename_component(_cfdw_qt_root_dir
            "${_cfdw_qt_bin_dir}" DIRECTORY)
    elseif(CFDWORKBENCH_QT_ROOT)
        set(_cfdw_qt_bin_dir "${CFDWORKBENCH_QT_ROOT}/bin")
        set(_cfdw_qt_root_dir "${CFDWORKBENCH_QT_ROOT}")
    endif()

    qt_add_executable(CFDWorkbench
        src/main.cpp
        src/app/main_window.cpp
        src/app/main_window.h
        src/ui/simulation_tree_widget.cpp
        src/ui/simulation_tree_widget.h
        src/ui/properties_panel.cpp
        src/ui/properties_panel.h
        ${CFDWORKBENCH_GEOMETRY_VIEWPORT_SOURCE}
        src/ui/viewport_placeholder.h
        src/ui/results_viewport.h
        ${CFDWORKBENCH_RESULTS_VIEWPORT_SOURCE}
        src/ui/post_processing_widgets.cpp
        src/ui/post_processing_widgets.h
        src/ui/preferences_dialog.cpp
        src/ui/preferences_dialog.h
        src/ui/project_dialog.cpp
        src/ui/project_dialog.h
        src/backends/openfoam/wsl_process_runner.cpp
        src/backends/openfoam/wsl_process_runner.h
        src/ui/openfoam_panel.cpp
        src/ui/openfoam_panel.h
        src/ui/case_generator_dialog.cpp
        src/ui/case_generator_dialog.h
        src/ui/lid_driven_cavity_dialog.cpp
        src/ui/lid_driven_cavity_dialog.h
        src/ui/three_d_case_generator_dialog.cpp
        src/ui/three_d_case_generator_dialog.h
        src/ui/physics_setup_dialog.cpp
        src/ui/physics_setup_dialog.h
        src/ui/solution_controls_dialog.cpp
        src/ui/solution_controls_dialog.h
        src/ui/control_dict_dialog.cpp
        src/ui/control_dict_dialog.h
        src/ui/openfoam_dictionary_dialog.cpp
        src/ui/openfoam_dictionary_dialog.h
        src/ui/openfoam_case_browser_dialog.cpp
        src/ui/openfoam_case_browser_dialog.h
        src/ui/engineering_model_setup_dialog.cpp
        src/ui/engineering_model_setup_dialog.h
        src/ui/gmsh_meshing_dialog.cpp
        src/ui/gmsh_meshing_dialog.h
        src/ui/ship_mesher_dialog.cpp
        src/ui/ship_mesher_dialog.h
        src/ui/solver_monitoring_widgets.cpp
        src/ui/solver_monitoring_widgets.h
    )

    target_link_libraries(CFDWorkbench PRIVATE
        Qt6::Widgets
        cfdworkbench_core
    )
    if(CFDWORKBENCH_WITH_VTK)
        target_link_libraries(CFDWorkbench PRIVATE Qt6::OpenGL Qt6::OpenGLWidgets)
        set(_cfdw_vtk_modules
            VTK::CommonCore VTK::CommonDataModel VTK::FiltersCore
            VTK::FiltersFlowPaths VTK::FiltersGeneral VTK::FiltersGeometry
            VTK::FiltersModeling VTK::FiltersSources VTK::GUISupportQt VTK::IOGeometry
            VTK::InteractionStyle VTK::InteractionWidgets VTK::RenderingAnnotation VTK::RenderingCore
            VTK::RenderingFreeType VTK::RenderingLOD VTK::RenderingOpenGL2
        )
        target_link_libraries(CFDWorkbench PRIVATE ${_cfdw_vtk_modules})
        target_compile_definitions(CFDWorkbench PRIVATE CFDWORKBENCH_WITH_VTK=1)
        vtk_module_autoinit(TARGETS CFDWorkbench MODULES ${_cfdw_vtk_modules})
    else()
        target_compile_definitions(CFDWorkbench PRIVATE CFDWORKBENCH_WITH_VTK=0)
    endif()

    cfdworkbench_apply_compiler_settings(CFDWorkbench)

    # Deploy the exact VTK runtime DLLs linked by this executable beside the
    # application.  This is required for a clean Windows launch: VTK's Qt
    # support module (for example vtkGUISupportQt-9.4.dll) is not deployed by
    # windeployqt because it is not a Qt module.  TARGET_RUNTIME_DLLS follows
    # the imported-target dependency graph and therefore stays aligned with
    # the configured VTK SDK/version and build configuration.
    if(WIN32 AND CFDWORKBENCH_WITH_VTK)
        add_custom_command(TARGET CFDWorkbench POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_RUNTIME_DLLS:CFDWorkbench>
                "$<TARGET_FILE_DIR:CFDWorkbench>"
            COMMAND_EXPAND_LISTS
            COMMENT "Deploying linked Qt/VTK runtime DLLs beside CFDWorkbench.exe"
            VERBATIM
        )

        # Some VTK packages expose their runtime location only through
        # IMPORTED_LOCATION_<CONFIG>. Copy those concrete DLL locations as a
        # fallback; this also explicitly covers GUISupportQt.
        foreach(_cfdw_vtk_module IN LISTS _cfdw_vtk_modules)
            get_target_property(_cfdw_vtk_runtime_dll
                ${_cfdw_vtk_module} IMPORTED_LOCATION_RELEASE)
            if(NOT _cfdw_vtk_runtime_dll)
                get_target_property(_cfdw_vtk_runtime_dll
                    ${_cfdw_vtk_module} IMPORTED_LOCATION_RELWITHDEBINFO)
            endif()
            if(NOT _cfdw_vtk_runtime_dll)
                get_target_property(_cfdw_vtk_runtime_dll
                    ${_cfdw_vtk_module} IMPORTED_LOCATION)
            endif()
            if(_cfdw_vtk_runtime_dll AND _cfdw_vtk_runtime_dll MATCHES "\\.dll$")
                add_custom_command(TARGET CFDWorkbench POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        "${_cfdw_vtk_runtime_dll}"
                        "$<TARGET_FILE_DIR:CFDWorkbench>"
                    COMMENT "Deploying ${_cfdw_vtk_module} runtime DLL"
                    VERBATIM
                )
            endif()
        endforeach()
    endif()

    if(WIN32 AND CFDWORKBENCH_OCCT_BIN_DIR)
        # Deploy OCCT's own DLLs beside the application.
        file(GLOB _cfdw_occt_runtime_dlls CONFIGURE_DEPENDS
            "${CFDWORKBENCH_OCCT_BIN_DIR}/*.dll")
        foreach(_cfdw_occt_dll IN LISTS _cfdw_occt_runtime_dlls)
            add_custom_command(TARGET CFDWorkbench POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "${_cfdw_occt_dll}" "$<TARGET_FILE_DIR:CFDWorkbench>"
                VERBATIM
            )
        endforeach()

        # OCCT's DLLs also load third-party runtime DLLs (jemalloc, TBB,
        # FreeType, FreeImage, FFmpeg, OpenVR, etc.). CTest receives these
        # directories through its test environment, but a normal double-click
        # launch does not. Copy the release runtime DLLs beside CFDWorkbench.exe
        # so the application is independently launchable without PATH edits.
        set(_cfdw_deployed_runtime_names "")
        foreach(_cfdw_runtime_dir IN LISTS CFDWORKBENCH_OCCT_RUNTIME_DIRS)
            file(GLOB _cfdw_runtime_dlls CONFIGURE_DEPENDS
                "${_cfdw_runtime_dir}/*.dll")
            foreach(_cfdw_runtime_dll IN LISTS _cfdw_runtime_dlls)
                string(TOLOWER "${_cfdw_runtime_dll}" _cfdw_runtime_dll_lower)
                if(_cfdw_runtime_dll_lower MATCHES "/debug/")
                    continue()
                endif()
                get_filename_component(_cfdw_runtime_name
                    "${_cfdw_runtime_dll}" NAME)
                list(FIND _cfdw_deployed_runtime_names
                    "${_cfdw_runtime_name}" _cfdw_runtime_name_index)
                if(_cfdw_runtime_name_index EQUAL -1)
                    list(APPEND _cfdw_deployed_runtime_names
                        "${_cfdw_runtime_name}")
                    add_custom_command(TARGET CFDWorkbench POST_BUILD
                        COMMAND ${CMAKE_COMMAND} -E copy_if_different
                            "${_cfdw_runtime_dll}"
                            "$<TARGET_FILE_DIR:CFDWorkbench>"
                        COMMENT "Deploying OpenCASCADE dependency ${_cfdw_runtime_name}"
                        VERBATIM
                    )
                endif()
            endforeach()
        endforeach()
    endif()

    set_target_properties(CFDWorkbench PROPERTIES
        OUTPUT_NAME "CFDWorkbench"
        WIN32_EXECUTABLE TRUE
    )

    install(TARGETS CFDWorkbench
        RUNTIME DESTINATION .
        BUNDLE DESTINATION .
    )

    # ShipMesher is a bundled Python tool invoked by the GUI. Keep it beside
    # the installed executable and in the build-tree run directory so the
    # action works from both an installed release and a developer build.
    add_custom_command(TARGET CFDWorkbench POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${PROJECT_SOURCE_DIR}/tools/ShipMesher"
            "$<TARGET_FILE_DIR:CFDWorkbench>/tools/ShipMesher"
        COMMENT "Deploying bundled ShipMesher Python runtime"
        VERBATIM
    )
    install(DIRECTORY "${PROJECT_SOURCE_DIR}/tools/ShipMesher/"
        DESTINATION tools/ShipMesher
        PATTERN "__pycache__" EXCLUDE
        PATTERN "*.pyc" EXCLUDE
        PATTERN ".pytest_cache" EXCLUDE
    )

    # Produce a deployable Windows install tree (Qt DLLs and platform plugins),
    # rather than requiring the Qt bin directory to be on the user's PATH.
    if(WIN32)
        qt_generate_deploy_app_script(
            TARGET CFDWorkbench
            OUTPUT_SCRIPT CFDWORKBENCH_DEPLOY_SCRIPT
        )
        install(SCRIPT "${CFDWORKBENCH_DEPLOY_SCRIPT}")

        # Deploy the Qt runtime next to the executable in the build tree too.
        # This makes the Debug/Release executable launchable without requiring
        # the developer to manually edit the global Windows PATH.
        if(_cfdw_qt_bin_dir)
            find_program(CFDWORKBENCH_WINDEPLOYQT_EXECUTABLE
                NAMES windeployqt.exe windeployqt
                HINTS "${_cfdw_qt_bin_dir}"
                NO_DEFAULT_PATH
            )
            if(CFDWORKBENCH_WINDEPLOYQT_EXECUTABLE)
                add_custom_command(TARGET CFDWorkbench POST_BUILD
                    COMMAND "${CFDWORKBENCH_WINDEPLOYQT_EXECUTABLE}"
                        --no-translations
                        --compiler-runtime
                        --dir "$<TARGET_FILE_DIR:CFDWorkbench>"
                        "$<TARGET_FILE:CFDWorkbench>"
                    COMMENT "Deploying Qt runtime and platform plugins beside CFDWorkbench.exe"
                    VERBATIM
                )
            else()
                message(STATUS
                    "windeployqt was not found; Qt runtime will be supplied through the configured Qt bin PATH for tests.")
            endif()
        endif()
    endif()
endif()

if(BUILD_TESTING)
    add_executable(cfdworkbench_core_tests
        tests/core_tests.cpp
    )
    target_link_libraries(cfdworkbench_core_tests PRIVATE cfdworkbench_core)
    cfdworkbench_apply_compiler_settings(cfdworkbench_core_tests)

    add_test(NAME core_contract COMMAND cfdworkbench_core_tests)

    add_executable(cfdworkbench_lid_driven_cavity_tests
        tests/lid_driven_cavity_case_generator_tests.cpp
    )
    target_link_libraries(cfdworkbench_lid_driven_cavity_tests PRIVATE cfdworkbench_core)
    cfdworkbench_apply_compiler_settings(cfdworkbench_lid_driven_cavity_tests)
    add_test(NAME lid_driven_cavity_case_generator_contract COMMAND cfdworkbench_lid_driven_cavity_tests)

    add_executable(cfdworkbench_case_scaffold_tests
        tests/case_scaffold_generator_tests.cpp
    )
    target_link_libraries(cfdworkbench_case_scaffold_tests PRIVATE cfdworkbench_core)
    cfdworkbench_apply_compiler_settings(cfdworkbench_case_scaffold_tests)
    add_test(NAME blank_case_scaffold_contract COMMAND cfdworkbench_case_scaffold_tests)

    add_executable(cfdworkbench_project_settings_tests
        tests/openfoam_project_settings_tests.cpp
    )
    target_link_libraries(cfdworkbench_project_settings_tests PRIVATE cfdworkbench_core)
    cfdworkbench_apply_compiler_settings(cfdworkbench_project_settings_tests)
    add_test(NAME openfoam_project_settings_contract COMMAND cfdworkbench_project_settings_tests)

    add_executable(cfdworkbench_reference_case
        tools/generate_poiseuille_reference.cpp
    )
    target_link_libraries(cfdworkbench_reference_case PRIVATE cfdworkbench_core)
    cfdworkbench_apply_compiler_settings(cfdworkbench_reference_case)

    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        execute_process(
            COMMAND ${Python3_EXECUTABLE} -c "import OCP"
            RESULT_VARIABLE _cfdw_python_ocp_result
            OUTPUT_QUIET ERROR_QUIET
        )
        if(_cfdw_python_ocp_result EQUAL 0)
            add_test(NAME cad_occt_python_fixture_validation
                COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/scripts/validate-cad-fixtures.py
            )
            set_tests_properties(cad_occt_python_fixture_validation PROPERTIES TIMEOUT 60)
        endif()

        add_test(NAME m17_3_windows_build_hotfix_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/m17_3_windows_build_hotfix_structure_test.py
        )
        set_tests_properties(m17_3_windows_build_hotfix_structure PROPERTIES TIMEOUT 10)

        add_test(NAME phase1_source_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/phase1_structure_test.py
        )
        add_test(NAME phase2_project_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/phase2_project_structure_test.py
        )
        add_test(NAME phase3_openfoam_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/phase3_openfoam_structure_test.py
        )
        add_test(NAME phase4_case_generator_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/phase4_case_generator_structure_test.py
        )
        add_test(NAME phase4_reference_case_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/phase4_example_case_test.py
        )
        add_test(NAME phase5_mesh_integration_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/phase5_mesh_integration_structure_test.py
        )
        add_test(NAME large_mesh_viewport_performance_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/large_mesh_viewport_performance_structure_test.py
        )
        add_test(NAME geometry_mesh_phase1_contract
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/geometry_mesh_phase1_contract_test.py
        )
        set_tests_properties(geometry_mesh_phase1_contract PROPERTIES TIMEOUT 10)
        add_test(NAME phase2_live_visualization_contract
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/phase2_live_visualization_structure_test.py
        )
        set_tests_properties(phase2_live_visualization_contract PROPERTIES TIMEOUT 10)
        add_test(NAME phase34_turbulence_temporal_contract
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/phase34_turbulence_temporal_structure_test.py
        )
        set_tests_properties(phase34_turbulence_temporal_contract PROPERTIES TIMEOUT 10)
        add_test(NAME phase6_physics_configuration_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/phase6_physics_configuration_structure_test.py
        )
        add_test(NAME case_flow_architecture_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/case_flow_architecture_structure_test.py
        )
        add_test(NAME phase7_solver_execution_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/phase7_solver_execution_structure_test.py
        )
        add_test(NAME phase8_solver_monitoring_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/phase8_solver_monitoring_structure_test.py
        )
        add_test(NAME milestone7_solver_monitoring_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone7_solver_monitoring_structure_test.py
        )
        add_test(NAME milestone7_workspace_redesign_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone7_workspace_redesign_structure_test.py
        )
        set_tests_properties(milestone7_workspace_redesign_structure PROPERTIES TIMEOUT 15)
        add_test(NAME milestone7_fvsolution_dynamic_editor
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone7_fvsolution_dynamic_editor_test.py
        )
        set_tests_properties(milestone7_fvsolution_dynamic_editor PROPERTIES TIMEOUT 15)
        add_test(NAME milestone7_native_dictionary_editor
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone7_native_dictionary_editor_test.py
        )
        set_tests_properties(milestone7_native_dictionary_editor PROPERTIES TIMEOUT 15)
        add_test(NAME milestone7_physics_scope_routing
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone7_physics_scope_routing_test.py
        )
        set_tests_properties(milestone7_physics_scope_routing PROPERTIES TIMEOUT 15)
        add_test(NAME m7_dictionary_scope_action_contract
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/m7_dictionary_scope_action_contract_test.py
        )
        set_tests_properties(m7_dictionary_scope_action_contract PROPERTIES TIMEOUT 15)
        add_test(NAME windows_runtime_deployment_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/windows_runtime_deployment_structure_test.py
        )
        set_tests_properties(windows_runtime_deployment_structure PROPERTIES TIMEOUT 15)
        add_test(NAME milestone8_visualization_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone8_visualization_structure_test.py
        )
        add_test(NAME blank_case_and_orientation_triad_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/blank_case_and_orientation_triad_structure_test.py
        )
        add_test(NAME persistent_ship_mesher_workflow_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/persistent_ship_mesher_workflow_structure_test.py
        )
        set_tests_properties(persistent_ship_mesher_workflow_structure PROPERTIES TIMEOUT 15)
        add_test(NAME project_first_case_workflow_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/project_first_case_workflow_structure_test.py
        )
        set_tests_properties(project_first_case_workflow_structure PROPERTIES TIMEOUT 15)
        add_test(NAME generated_mesh_viewport_auto_load_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/generated_mesh_viewport_auto_load_structure_test.py
        )
        set_tests_properties(generated_mesh_viewport_auto_load_structure PROPERTIES TIMEOUT 15)
        add_test(NAME milestone0_consolidation_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone0_consolidation_structure_test.py
        )
        add_test(NAME milestone1_workbench_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone1_workbench_structure_test.py
        )
        add_test(NAME milestone4_engineering_model_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone4_engineering_model_structure_test.py
        )
        add_test(NAME milestone5_3d_case_generation_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone5_3d_case_generation_structure_test.py
        )
        add_test(NAME milestone5_conversion_script_mock
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone5_conversion_script_mock_test.py
        )
        add_test(NAME milestone5_check_mesh_workflow_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone5_check_mesh_workflow_structure_test.py
        )
        add_test(NAME milestone11_end_to_end_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone11_end_to_end_structure_test.py
        )
        add_test(NAME milestone12_boundary_condition_scope
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone12_boundary_condition_scope_test.py
        )
        add_test(NAME milestone13_fluent_workflow_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone13_fluent_workflow_structure_test.py
        )
        add_test(NAME milestone14_mesh_utility_staging
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone14_mesh_utility_staging_test.py
        )
        if(UNIX)
            add_test(NAME milestone14_mesh_utility_copyback_integration
                COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone14_mesh_utility_copyback_integration_test.py
            )
            set_tests_properties(milestone14_mesh_utility_copyback_integration PROPERTIES TIMEOUT 45)
        endif()
        add_test(NAME phase_b_to_f_integrated_acceptance_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/phase_b_to_f_integrated_acceptance_structure_test.py
        )
        add_test(NAME milestone17_monitor_manager_ui_live_results_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone17_monitor_manager_ui_live_results_structure_test.py
        )
        add_test(NAME milestone17_2_configuration_architecture
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone17_2_configuration_architecture_test.py
        )
        set_tests_properties(milestone17_2_configuration_architecture PROPERTIES TIMEOUT 15)
        add_test(NAME milestone3_mesh_workflow_structure
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone3_mesh_workflow_structure_test.py
        )
        add_test(NAME cad_geometry_architecture
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/cad_geometry_preview_structure_test.py
        )
        add_test(NAME phase4_poiseuille_analytic_reference
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/scripts/compare_poiseuille.py
                ${PROJECT_SOURCE_DIR}/examples/PoiseuilleChannel/reference_profile.csv
                --height 0.02 --nu 1e-5 --delta-pressure 0.06 --length 2.0
                --max-relative-l2 1e-7
                --max-relative-bulk-error 5e-5 --max-relative-peak-error 1e-7
        )
    endif()

    add_executable(cfdworkbench_cad_geometry_tests
        tests/cad_geometry_tests.cpp
    )
    target_link_libraries(cfdworkbench_cad_geometry_tests PRIVATE cfdworkbench_core)
    target_compile_definitions(cfdworkbench_cad_geometry_tests PRIVATE
        CFDWORKBENCH_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    )
    cfdworkbench_apply_compiler_settings(cfdworkbench_cad_geometry_tests)
    add_test(NAME cad_geometry_contract COMMAND cfdworkbench_cad_geometry_tests)
    if(WIN32 AND CFDWORKBENCH_ENABLE_OCCT AND OpenCASCADE_FOUND)
        # Use CTest's path_list_prepend operation. Unlike a PATH assignment
        # embedded in `cmake -E env`, this safely handles Windows semicolon
        # path separators and preserves the caller's existing PATH.
        set(_cfdw_cad_test_path_modifications "")
        if(CFDWORKBENCH_OCCT_BIN_DIR)
            list(APPEND _cfdw_cad_test_path_modifications
                "PATH=path_list_prepend:${CFDWORKBENCH_OCCT_BIN_DIR}")
        endif()
        foreach(_cfdw_runtime_dir IN LISTS CFDWORKBENCH_OCCT_RUNTIME_DIRS)
            list(APPEND _cfdw_cad_test_path_modifications
                "PATH=path_list_prepend:${_cfdw_runtime_dir}")
        endforeach()
        if(_cfdw_cad_test_path_modifications)
            set_tests_properties(cad_geometry_contract PROPERTIES
                ENVIRONMENT_MODIFICATION "${_cfdw_cad_test_path_modifications}")
        endif()
    endif()

    add_executable(cfdworkbench_gmsh_meshing_tests
        tests/gmsh_meshing_tests.cpp
    )
    target_link_libraries(cfdworkbench_gmsh_meshing_tests PRIVATE cfdworkbench_core)
    target_compile_definitions(cfdworkbench_gmsh_meshing_tests PRIVATE
        CFDWORKBENCH_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    )
    cfdworkbench_apply_compiler_settings(cfdworkbench_gmsh_meshing_tests)
    add_test(NAME gmsh_meshing_contract COMMAND cfdworkbench_gmsh_meshing_tests)

    add_executable(cfdworkbench_mesh_io_tests
        tests/mesh_io_tests.cpp
    )
    target_link_libraries(cfdworkbench_mesh_io_tests PRIVATE cfdworkbench_core)
    target_compile_definitions(cfdworkbench_mesh_io_tests PRIVATE
        CFDWORKBENCH_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    )
    cfdworkbench_apply_compiler_settings(cfdworkbench_mesh_io_tests)
    add_test(NAME mesh_io_contract COMMAND cfdworkbench_mesh_io_tests)

    add_executable(cfdworkbench_physics_configuration_tests
        tests/physics_configuration_tests.cpp
    )
    target_link_libraries(cfdworkbench_physics_configuration_tests PRIVATE cfdworkbench_core)
    cfdworkbench_apply_compiler_settings(cfdworkbench_physics_configuration_tests)
    add_test(NAME physics_configuration_contract COMMAND cfdworkbench_physics_configuration_tests)

    add_executable(cfdworkbench_two_d_mesh_extruder_tests
        tests/two_d_mesh_extruder_tests.cpp
    )
    target_link_libraries(cfdworkbench_two_d_mesh_extruder_tests PRIVATE cfdworkbench_core)
    target_compile_definitions(cfdworkbench_two_d_mesh_extruder_tests PRIVATE
        CFDWORKBENCH_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    )
    cfdworkbench_apply_compiler_settings(cfdworkbench_two_d_mesh_extruder_tests)
    add_test(NAME two_d_mesh_extruder_contract COMMAND cfdworkbench_two_d_mesh_extruder_tests)

    add_executable(cfdworkbench_case_generation_workflow_tests
        tests/case_generation_workflow_tests.cpp
    )
    target_link_libraries(cfdworkbench_case_generation_workflow_tests PRIVATE cfdworkbench_core)
    target_compile_definitions(cfdworkbench_case_generation_workflow_tests PRIVATE
        CFDWORKBENCH_SOURCE_DIR="${PROJECT_SOURCE_DIR}")
    cfdworkbench_apply_compiler_settings(cfdworkbench_case_generation_workflow_tests)
    add_test(NAME unified_case_generation_workflow_contract COMMAND cfdworkbench_case_generation_workflow_tests)

    add_executable(cfdworkbench_three_d_case_generator_tests
        tests/three_d_case_generator_tests.cpp
    )
    target_link_libraries(cfdworkbench_three_d_case_generator_tests PRIVATE cfdworkbench_core)
    target_compile_definitions(cfdworkbench_three_d_case_generator_tests PRIVATE
        CFDWORKBENCH_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    )
    cfdworkbench_apply_compiler_settings(cfdworkbench_three_d_case_generator_tests)
    add_test(NAME three_d_case_generator_contract COMMAND cfdworkbench_three_d_case_generator_tests)

    add_executable(cfdworkbench_multiphase_vof_tests
        tests/multiphase_vof_tests.cpp
    )
    target_link_libraries(cfdworkbench_multiphase_vof_tests PRIVATE cfdworkbench_core)
    target_compile_definitions(cfdworkbench_multiphase_vof_tests PRIVATE
        CFDWORKBENCH_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    )
    cfdworkbench_apply_compiler_settings(cfdworkbench_multiphase_vof_tests)
    add_test(NAME multiphase_vof_contract COMMAND cfdworkbench_multiphase_vof_tests)

    add_executable(cfdworkbench_multiphase_eulerian_tests
        tests/multiphase_eulerian_tests.cpp
    )
    target_link_libraries(cfdworkbench_multiphase_eulerian_tests PRIVATE cfdworkbench_core)
    target_compile_definitions(cfdworkbench_multiphase_eulerian_tests PRIVATE
        CFDWORKBENCH_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    )
    cfdworkbench_apply_compiler_settings(cfdworkbench_multiphase_eulerian_tests)
    add_test(NAME multiphase_eulerian_contract COMMAND cfdworkbench_multiphase_eulerian_tests)

    add_executable(cfdworkbench_engineering_model_tests
        tests/engineering_model_setup_tests.cpp
    )
    target_link_libraries(cfdworkbench_engineering_model_tests PRIVATE cfdworkbench_core)
    target_compile_definitions(cfdworkbench_engineering_model_tests PRIVATE
        CFDWORKBENCH_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    )
    cfdworkbench_apply_compiler_settings(cfdworkbench_engineering_model_tests)
    add_test(NAME engineering_model_setup_contract COMMAND cfdworkbench_engineering_model_tests)

    add_executable(cfdworkbench_solver_execution_tests
        tests/solver_execution_tests.cpp
    )
    target_link_libraries(cfdworkbench_solver_execution_tests PRIVATE cfdworkbench_core)
    target_compile_definitions(cfdworkbench_solver_execution_tests PRIVATE
        CFDWORKBENCH_SOURCE_DIR="${PROJECT_SOURCE_DIR}"
    )
    cfdworkbench_apply_compiler_settings(cfdworkbench_solver_execution_tests)
    add_test(NAME solver_execution_contract COMMAND cfdworkbench_solver_execution_tests)

    add_executable(cfdworkbench_solver_monitoring_tests
        tests/solver_monitoring_tests.cpp
    )
    target_link_libraries(cfdworkbench_solver_monitoring_tests PRIVATE cfdworkbench_core)
    cfdworkbench_apply_compiler_settings(cfdworkbench_solver_monitoring_tests)
    add_test(NAME solver_monitoring_contract COMMAND cfdworkbench_solver_monitoring_tests)

    add_executable(cfdworkbench_solver_monitoring_benchmark
        tools/benchmark_solver_monitoring.cpp
    )
    target_link_libraries(cfdworkbench_solver_monitoring_benchmark PRIVATE cfdworkbench_core)
    cfdworkbench_apply_compiler_settings(cfdworkbench_solver_monitoring_benchmark)

    add_executable(cfdworkbench_visualization_case_tests
        tests/visualization_case_tests.cpp
    )
    target_link_libraries(cfdworkbench_visualization_case_tests PRIVATE cfdworkbench_core)
    cfdworkbench_apply_compiler_settings(cfdworkbench_visualization_case_tests)
    add_test(NAME visualization_case_contract COMMAND cfdworkbench_visualization_case_tests)

    add_executable(cfdworkbench_post_processing_tests
        tests/post_processing_tests.cpp
    )
    target_link_libraries(cfdworkbench_post_processing_tests PRIVATE cfdworkbench_core)
    cfdworkbench_apply_compiler_settings(cfdworkbench_post_processing_tests)
    add_test(NAME post_processing_contract COMMAND cfdworkbench_post_processing_tests)

    add_executable(cfdworkbench_visualization_case_benchmark
        tools/benchmark_visualization_case.cpp
    )
    target_link_libraries(cfdworkbench_visualization_case_benchmark PRIVATE cfdworkbench_core)
    cfdworkbench_apply_compiler_settings(cfdworkbench_visualization_case_benchmark)
    if(UNIX)
        add_test(NAME phase7_solver_process_control
            COMMAND bash ${PROJECT_SOURCE_DIR}/scripts/test-solver-process-control.sh
        )
        set_tests_properties(phase7_solver_process_control PROPERTIES TIMEOUT 20)
        add_test(NAME phase7_solver_wrapper_bash_syntax
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/scripts/test-wsl-solver-wrapper-syntax.py
        )
        set_tests_properties(phase7_solver_wrapper_bash_syntax PROPERTIES TIMEOUT 10)
        add_test(NAME phase7_solver_wrapper_live_sync
            COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/scripts/test-wsl-solver-live-sync.py
        )
        set_tests_properties(phase7_solver_wrapper_live_sync PROPERTIES TIMEOUT 20)
    endif()

    add_test(NAME multiphase_ui_integration_structure
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/multiphase_ui_integration_structure_test.py
    )
    set_tests_properties(multiphase_ui_integration_structure PROPERTIES TIMEOUT 10)
    add_test(NAME phase6_shared_workflow_regression
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/phase6_shared_workflow_regression_test.py
    )
    set_tests_properties(phase6_shared_workflow_regression PROPERTIES TIMEOUT 10)

    if(UNIX)
        add_test(NAME eulerian_foundation14_validation_script_syntax
            COMMAND bash -n ${PROJECT_SOURCE_DIR}/scripts/validate-eulerian-foundation14.sh
        )
        set_tests_properties(eulerian_foundation14_validation_script_syntax PROPERTIES TIMEOUT 10)
        add_test(NAME eulerian_foundation14_validation_script_mock
            COMMAND bash ${PROJECT_SOURCE_DIR}/tests/test-eulerian-foundation14-validation-script.sh
        )
        set_tests_properties(eulerian_foundation14_validation_script_mock PROPERTIES TIMEOUT 20)
    endif()

    add_test(NAME milestone9_post_processing_structure
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone9_post_processing_structure_test.py
    )
    set_tests_properties(milestone9_post_processing_structure PROPERTIES TIMEOUT 60)

    add_test(NAME milestone10_benchmark_harness
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone10_benchmark_harness_test.py
    )
    set_tests_properties(milestone10_benchmark_harness PROPERTIES TIMEOUT 30)
    add_test(NAME milestone10_runner_mock_integration
        COMMAND ${Python3_EXECUTABLE} ${PROJECT_SOURCE_DIR}/tests/milestone10_runner_mock_integration_test.py
    )
    set_tests_properties(milestone10_runner_mock_integration PROPERTIES TIMEOUT 120)

    if(CFDWORKBENCH_BUILD_GUI)
        # Configure the GUI smoke test with CTest-native environment
        # modifications. This preserves the caller's PATH and prepends Qt,
        # OCCT, and all discovered OCCT third-party runtime directories.
        add_test(NAME qt_widgets_startup_smoke
            COMMAND "$<TARGET_FILE:CFDWorkbench>" --self-test
        )
        set(_cfdw_qt_test_path_modifications "")
        if(_cfdw_qt_bin_dir)
            list(APPEND _cfdw_qt_test_path_modifications
                "PATH=path_list_prepend:${_cfdw_qt_bin_dir}")
        endif()
        if(WIN32 AND CFDWORKBENCH_OCCT_BIN_DIR)
            list(APPEND _cfdw_qt_test_path_modifications
                "PATH=path_list_prepend:${CFDWORKBENCH_OCCT_BIN_DIR}")
        endif()
        foreach(_cfdw_runtime_dir IN LISTS CFDWORKBENCH_OCCT_RUNTIME_DIRS)
            list(APPEND _cfdw_qt_test_path_modifications
                "PATH=path_list_prepend:${_cfdw_runtime_dir}")
        endforeach()
        # QVTKOpenGLNativeWidget requires the native Windows QPA/OpenGL context.
        # Qt's offscreen plugin is suitable for Widgets-only tests but does not
        # provide the WGL surface required by an embedded VTK native widget.
        set(_cfdw_qt_test_platform "offscreen")
        if(WIN32 AND CFDWORKBENCH_WITH_VTK)
            set(_cfdw_qt_test_platform "windows")
        endif()
        set(_cfdw_qt_test_environment "QT_QPA_PLATFORM=${_cfdw_qt_test_platform}")
        if(_cfdw_qt_root_dir)
            list(APPEND _cfdw_qt_test_environment
                "QT_QPA_PLATFORM_PLUGIN_PATH=${_cfdw_qt_root_dir}/plugins/platforms")
        endif()
        set_tests_properties(qt_widgets_startup_smoke PROPERTIES
            ENVIRONMENT "${_cfdw_qt_test_environment}"
            TIMEOUT 30
        )
        if(_cfdw_qt_test_path_modifications)
            set_tests_properties(qt_widgets_startup_smoke PROPERTIES
                ENVIRONMENT_MODIFICATION "${_cfdw_qt_test_path_modifications}")
        endif()
    endif()
endif()

message(STATUS "CFD Workbench version: ${PROJECT_VERSION}")
message(STATUS "Build GUI: ${CFDWORKBENCH_BUILD_GUI}")
message(STATUS "Build tests: ${BUILD_TESTING}")
if(CFDWORKBENCH_BUILD_GUI)
    message(STATUS "Qt version: ${Qt6_VERSION}")
endif()
