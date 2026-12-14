#!/usr/bin/env python3
"""Phase 2 contracts: responsive live OpenFOAM result discovery and rendering."""
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]

def read(path):
    p = ROOT / path
    assert p.is_file(), f"missing source: {path}"
    return p.read_text(encoding="utf-8")

def need(source, token, context):
    assert token in source, f"{context}: missing {token!r}"

main = read("src/app/main_window.cpp")
main_h = read("src/app/main_window.h")
viewport = read("src/ui/results_viewport_vtk.cpp")
viewport_h = read("src/ui/results_viewport.h")
stub = read("src/ui/results_viewport_stub.cpp")
inspector = read("src/backends/openfoam/visualization_case.cpp")
inspector_tests = read("tests/visualization_case_tests.cpp")

# First-result discovery, manual loading, and final post-exit scan must all be off the GUI thread.
need(main, "inspectVisualizationCase(", "background first-result discovery")
need(main, "QThreadPool::globalInstance()->start(task, QThread::LowPriority)", "discovery task dispatch")
need(main, "m_finalLiveResultsDiscovery", "one-shot final result discovery after solver exit")
need(main, "m_resultsViewport->clearOpenFoamCase()", "new run clears the previous result session before non-blocking attach")
start = main[main.find("void MainWindow::startSimulationForCase"):main.find("void MainWindow::showAnimationWorkspace")]
assert "loadOpenFoamCase(caseDirectory, &resultsError)" not in start, "solver startup must not inspect a large result case synchronously"
manual = viewport[viewport.find("bool ResultsViewport::loadOpenFoamCase(const QString& caseDirectory, QString* error)"):viewport.find("bool ResultsViewport::loadOpenFoamCase(", viewport.find("bool ResultsViewport::loadOpenFoamCase(const QString& caseDirectory, QString* error)")+20)]
need(manual, "requestSnapshot(0.0, true, true)", "manual result-case attach delegates inspection to background snapshot reader")

# Background reader does all expensive geometry and field preparation.
for token, context in (
    ("QRunnable::create", "VTK snapshot worker"),
    ("QThreadPool::globalInstance()->start(task, QThread::LowPriority)", "background VTK read dispatch"),
    ("preparedSurfacePointData", "worker-prepared exterior surface and point fields"),
    ("preparedSlicePointData", "worker-prepared 3D wake slice"),
    ("surfacePointFilter->Update()", "surface cell-to-point conversion in worker"),
    ("slicePointFilter->Update()", "slice cell-to-point conversion in worker"),
    ("collectDataSetStatistics", "precompute large-array ranges in the worker"),
    ("surfaceStatistics = std::move(result.surfaceStatistics)", "commit precomputed surface statistics with the result snapshot"),
    ("result.output->ShallowCopy(readerOutput)", "retain VTK volume blocks without a full multi-million-cell DeepCopy"),
    ("SetCreateCellToPoint(false)", "avoid duplicate reader-side volume point-field materialization"),
    ("latestCheck.info.latest_time > result.latestCompletedTime", "latest-frame recheck"),
    ("std::abs(result.time - inspection.info.latest_time)", "reject reader output that did not match the inspected latest complete time"),
    ("A single pending slot is intentional", "latest-request coalescing without a stale frame queue"),
    ("pendingLatest = requestLatest", "coalesced latest-time request"),
    ("result.stale", "discard a frame superseded during worker read"),
    ("hasConfiguredCamera", "preserve camera during live time updates"),
    ("configureCasePipeline(!hadLoadedSnapshot)", "camera reset only on initial snapshot"),
): need(viewport, token, context)

# Full volume interpolation is asynchronous and generation guarded.
need(viewport_h, "requestInternalRepresentation()", "full-volume representation API")
need(viewport, "void ResultsViewport::requestInternalRepresentation()", "full-volume worker implementation")
need(viewport, "current.requestGeneration", "discard stale on-demand volume-preparation result")
need(viewport, "preparedInternalPointData", "cached prepared volume representation")
need(viewport, "if (!surfaceOnly) requestInternalRepresentation()", "surface-only toggle launches a background full-volume preparation")
need(viewport, "Boundary-patches-only snapshots intentionally omit the volume mesh.", "vector modes recover from patch-only result snapshots")
need(viewport, 'findData(QStringLiteral("surface"))', "vector modes restore the volume-capable result representation")
need(viewport, "if (vectorMode || streamlineMode) {", "both vector and streamline workspaces use the internal-mesh path")
need(viewport, 'vectorMask->SetInputData(preparedInternalPointData)', "vector glyphs are sampled from the prepared internal volume rather than the exterior wall")
need(viewport, 'vtkDataSet* vectorData = preparedInternalPointData', "vector and streamline fields use the same prepared internal representation")
need(viewport, 'const auto& ranges = internalStatistics.pointScalarRanges', "vector scaling uses worker-precomputed internal velocity statistics")
need(viewport, 'caseActor->GetProperty()->SetOpacity(0.20)', "vector and streamline overlays remain visible through the translucent mesh skin")
need(viewport, 'caseActor->GetProperty()->SetOpacity(1.0)', "scalar visualization restores the original opaque mesh appearance")

# Live controls, selected fields, pause behaviour, and no-VTK interface parity.
for token in ("resultsAutoRefreshToggle", "resultsLiveUpdateInterval", "resultsVisualizationQuality",
              "setAutoRefreshInterval(int intervalMs)", "autoRefreshIntervalChanged",
              "The selected time has no complete internal-mesh", "Full internal-mesh result representation is ready."):
    need(viewport, token, "live result viewer controls and diagnostics")
need(main, "m_resultsViewport->autoRefreshInterval()", "discovery interval follows user choice")
need(main, "ResultsViewport::vtkVisualizationAvailable()", "no-VTK builds do not run needless background result discovery")
need(viewport, "if (!enabled && m_visualization->pendingRead && m_visualization->pendingLatest)", "pausing live follow clears queued latest requests but does not stop the solver")
for field in ("k", "omega", "epsilon", "nut", "nuTilda"):
    need(viewport, f'QStringLiteral("{field}")', "common turbulence result field support")
    need(viewport, f'QStringLiteral("{field}.")', "phase-qualified turbulence result field support")
    need(inspector, field, "time-directory field discovery")
    need(inspector_tests, field, "turbulence field inspection regression")
for field in ("k.water", "omega.water", "epsilon.water", "nut.water", "nuTilda.water"):
    need(inspector_tests, field, "phase-qualified turbulence field inspection regression")
need(viewport_h, "setAutoRefreshInterval(int intervalMs)", "shared interval API")
need(stub, "void ResultsViewport::setAutoRefreshInterval(int)", "no-VTK stub API parity")
need(stub, "int ResultsViewport::autoRefreshInterval() const noexcept", "no-VTK interval API parity")

# No long expensive data conversion remains in configureCasePipeline itself.
configure_start = viewport.find("void configureCasePipeline(bool resetCameraOnBuild)")
configure_end = viewport.find("\n    }\n};", configure_start)
configure = viewport[configure_start:configure_end]
update_start = viewport.find("    void updateField()")
update_end = viewport.find("    void updateRepresentation()", update_start)
update_field = viewport[update_start:update_end]
assert "finiteScalarRange(" not in update_field, "field range scans must be completed in the read worker"
assert "displayStatistics()" in update_field, "field selection must use worker-precomputed ranges"
assert "velocity->GetRange(" not in viewport[viewport.find("    void updateVectorScale()") : viewport.find("    void updateStreamlineSeeds()")], "vector scaling must not scan full velocity arrays on GUI thread"
assert "surfacePointData->Update()" not in configure, "surface interpolation must be completed in the read worker"
assert "midPlaneCutter->Update()" not in configure, "3D mid-plane cutter must be completed in the read worker"
assert "internalPointData->Update()" not in configure, "full-volume interpolation must not run in the UI pipeline"

print("PASS: Phase 2 live discovery, asynchronous VTK preparation, latest-frame coalescing, configurable polling, full-volume on-demand mode, and turbulence field contracts")
