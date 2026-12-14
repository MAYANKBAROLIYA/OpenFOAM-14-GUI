CFD Workbench M10 — Native Windows GUI compile-fix bundle

This archive contains ONLY the corrected replacement files, with paths relative to
the project root. Extract into:
  C:\CFDWorkbench_M10_Integration_Validation

Allow the archive to overwrite the matching files when prompted.

Files included:
- src/backends/openfoam/post_processing.h/.cpp
- src/backends/openfoam/solver_monitoring.h/.cpp
- src/ui/post_processing_widgets.cpp
- src/ui/results_viewport_vtk.cpp
- tests/post_processing_tests.cpp
- tests/solver_monitoring_tests.cpp
- tests/milestone9_post_processing_structure_test.py

Corrections:
1. Give table-reader and solver-monitoring read limits distinct type names:
   PostProcessingTableReadLimits and PostProcessingMonitoringReadLimits.
2. Declare the four missing PostProcessingPlotWidget data members and include
   QPointF, QString and QVector explicitly.
3. Remove vtkOpenFOAMReader::SetDecomposePolyhedra call, which is not part of
   the installed VTK 9.4 public API.
4. Use the VTK 9.4 zero-argument lookup-table GetRange() API.

Safety:
- This is a targeted source replacement bundle, not a complete project archive.
- Back up the listed existing files before extraction.
- No other project files are included or intended to be replaced.
- The changes have been applied to the source archive supplied in this chat.
  They have NOT yet been compiled on your Windows machine; run the GUI target
  build after extraction to validate against your exact local tree.
