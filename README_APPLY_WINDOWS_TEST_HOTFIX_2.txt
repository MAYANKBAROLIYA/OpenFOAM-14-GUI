CFDWorkbenchNEW - Focused Windows test hotfix 2
================================================

Apply this ZIP to the root of the existing C:\CFDWorkbenchNEW source tree.
Allow replacement of the listed files. No application C++ files or solver
numerics are modified by this patch.

Changes
-------
1. M9 Windows/WSL test: defines the translated mock executable path before
   chmod; writes generated Bash scripts as LF bytes so WSL does not see CRLF
   shebangs or commands.
2. M10 Windows/WSL mock test: writes fake Foundation tools as LF bytes and
   explicitly enables deterministic mock mode.
3. M10 runner: supports CFDWORKBENCH_M10_SKIP_OPENFOAM_ENV=1 for tests only,
   so sourcing the real OpenFOAM bashrc cannot put real solver executables in
   front of the mock tools. Normal solver runs still source Foundation 14.
4. Adds scripts/diagnose-qt-smoke.ps1. It runs only the native Qt smoke test
   with verbose CTest output and appends recent Windows Application Error / WER
   events so the faulting module can be identified. It does not suppress or
   skip the smoke test.

Apply from PowerShell:
  Expand-Archive .\CFDWorkbenchNEW_Windows_Test_Hotfix_2.zip C:\CFDWorkbenchNEW -Force

Run only the two fixed tests first:
  cd C:\CFDWorkbenchNEW
  $env:CFDWORKBENCH_WSL_DISTRIBUTION = "Ubuntu-24.04"
  ctest --test-dir .\build\windows-msvc2022 -C Debug -R "^(milestone9_post_processing_structure|milestone10_runner_mock_integration)$" --output-on-failure -VV

Then diagnose the independent native Qt startup crash:
  .\scripts\diagnose-qt-smoke.ps1 -Configuration Debug

Send qt_widgets_startup_smoke_Debug.log if the Qt test still exits with
0xc0000409. The Application Error event should identify the faulting module
and exception details. Do not disable qt_widgets_startup_smoke to get a green
CTest result.

Validation performed by the patch author
----------------------------------------
- M9 test: passed on the Linux host.
- M10 mock runner integration test: passed on the Linux host.
- Bash syntax check: passed.
- The Windows/WSL execution path and native Qt crash still require validation
  on the user's Windows machine; this patch does not claim those as passed.
