CFDWorkbenchNEW — Windows CTest integration hotfix

Apply to the existing C:\CFDWorkbenchNEW project root.

1. Back up the current folder or commit your current changes.
2. Extract this ZIP directly into C:\CFDWorkbenchNEW and replace the four files.
3. In PowerShell:

   cd C:\CFDWorkbenchNEW
   $env:CFDWORKBENCH_WSL_DISTRIBUTION = "Ubuntu-24.04"
   .\scripts\verify-phase7.ps1 -QtRoot "C:\Qt\6.12.0\msvc2022_64" -Launch

Changes:
- RELEASE_METADATA.txt now records the uploaded Git baseline commit/tag expected by M0 provenance validation.
- M9/M10 mock tests now use the explicit Ubuntu-24.04 WSL distribution, matching verify-phase scripts.
- Mock executables are chmod'ed from inside WSL before the Linux runner tries to execute them.
- M9 CTest timeout is raised from 10 s to 60 s; M10 integration timeout is raised from 75 s to 120 s to cover WSL startup on Windows.
- When building Windows with VTK enabled, the Qt startup smoke test uses the native Windows QPA platform instead of Qt's offscreen plugin. QVTKOpenGLNativeWidget requires a native WGL/OpenGL surface; the offscreen platform cannot provide the same native context.

Validation performed on the patch source:
- milestone0_consolidation_structure_test.py: PASS
- milestone9_post_processing_structure_test.py: PASS
- milestone10_runner_mock_integration_test.py: PASS (Linux fake-tool path, not a real OpenFOAM run)
- Python syntax compilation: PASS
- CMake configure (GUI disabled): PASS

Not validated here:
- Windows MSVC/Qt/VTK GUI build and runtime.
- Native Windows Qt/VTK startup smoke test.
- Real Foundation 14 solver and foamPostProcess execution.
