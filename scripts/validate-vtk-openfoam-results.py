#!/usr/bin/env python3
"""Validate OpenFOAM fields and a VTK mid-plane contour pipeline.

Run with the Python environment that has VTK's OpenFOAM reader installed:
    python scripts/validate-vtk-openfoam-results.py path/to/case.foam

This is a diagnostic/acceptance aid. It does not validate CFD convergence or
physical correctness, and it does not modify the OpenFOAM case.
"""

from __future__ import annotations

import argparse
import math
import sys
from pathlib import Path
from typing import Iterable

try:
    import vtk
except ImportError as exc:  # pragma: no cover - depends on the target runtime
    raise SystemExit(
        "ERROR: Python VTK is not available in this environment. Install/use a "
        "VTK Python package that includes vtkOpenFOAMReader."
    ) from exc


def iter_datasets(data_object: vtk.vtkDataObject) -> Iterable[vtk.vtkDataSet]:
    if isinstance(data_object, vtk.vtkDataSet):
        yield data_object
        return
    if isinstance(data_object, vtk.vtkCompositeDataSet):
        iterator = data_object.NewIterator()
        iterator.SkipEmptyNodesOn()
        iterator.InitTraversal()
        while not iterator.IsDoneWithTraversal():
            child = iterator.GetCurrentDataObject()
            if isinstance(child, vtk.vtkDataSet):
                yield child
            iterator.GoToNextItem()


def find_internal_mesh(output: vtk.vtkMultiBlockDataSet) -> vtk.vtkDataSet:
    # vtkOpenFOAMReader places its internal volume mesh before patch surfaces.
    # Prefer a volume unstructured grid, then the largest non-empty dataset.
    datasets = [ds for ds in iter_datasets(output) if ds.GetNumberOfCells() > 0]
    if not datasets:
        raise RuntimeError("reader returned no non-empty dataset")
    unstructured = [ds for ds in datasets if isinstance(ds, vtk.vtkUnstructuredGrid)]
    candidates = unstructured if unstructured else datasets
    return max(candidates, key=lambda ds: ds.GetNumberOfCells())


def finite_array(dataset: vtk.vtkDataSet, name: str, components: int) -> tuple[vtk.vtkDataArray, str]:
    cell = dataset.GetCellData().GetArray(name)
    if cell is not None and cell.GetNumberOfTuples() == dataset.GetNumberOfCells():
        array, association = cell, "cell"
    else:
        point = dataset.GetPointData().GetArray(name)
        if point is None or point.GetNumberOfTuples() != dataset.GetNumberOfPoints():
            raise RuntimeError(
                f"{name}: no complete cell/point array (cells={dataset.GetNumberOfCells()}, "
                f"points={dataset.GetNumberOfPoints()})"
            )
        array, association = point, "point"
    if array.GetNumberOfComponents() != components:
        raise RuntimeError(
            f"{name}: expected {components} components, got {array.GetNumberOfComponents()}"
        )
    for i in range(array.GetNumberOfTuples()):
        for c in range(components):
            if not math.isfinite(array.GetComponent(i, c)):
                raise RuntimeError(f"{name}: non-finite value at tuple {i}, component {c}")
    return array, association


def get_scalar_max_speed(velocity: vtk.vtkDataArray) -> float:
    maximum = 0.0
    for i in range(velocity.GetNumberOfTuples()):
        x, y, z = velocity.GetTuple3(i)
        maximum = max(maximum, math.hypot(x, y, z))
    return maximum


def validate_time(reader: vtk.vtkOpenFOAMReader, time_value: float, threshold: float) -> tuple[int, int, float, int]:
    reader.SetTimeValue(time_value)
    reader.Modified()
    reader.Update()
    output = reader.GetOutput()
    if output is None:
        raise RuntimeError(f"time {time_value:g}: reader returned no output")
    internal = find_internal_mesh(output)
    u, u_association = finite_array(internal, "U", 3)
    if internal.GetCellData().GetArray("p") is not None or internal.GetPointData().GetArray("p") is not None:
        _, p_association = finite_array(internal, "p", 1)
    else:
        p_association = "not present"
    speed_max = get_scalar_max_speed(u)

    bounds = [0.0] * 6
    internal.GetBounds(bounds)
    spans = [max(0.0, bounds[1] - bounds[0]),
             max(0.0, bounds[3] - bounds[2]),
             max(0.0, bounds[5] - bounds[4])]
    normal_axis = min(range(3), key=spans.__getitem__)
    if spans[normal_axis] <= 1.0e-12:
        raise RuntimeError(f"time {time_value:g}: volume has no finite span for a mid-plane cut")
    origin = [(bounds[0] + bounds[1]) * 0.5,
              (bounds[2] + bounds[3]) * 0.5,
              (bounds[4] + bounds[5]) * 0.5]
    normal = [0.0, 0.0, 0.0]
    normal[normal_axis] = 1.0

    plane = vtk.vtkPlane()
    plane.SetOrigin(origin)
    plane.SetNormal(normal)
    cutter = vtk.vtkCutter()
    cutter.SetCutFunction(plane)
    cutter.SetInputData(internal)
    cutter.Update()
    if cutter.GetOutput() is None or cutter.GetOutput().GetNumberOfCells() == 0:
        raise RuntimeError(f"time {time_value:g}: mid-plane cut produced no cells")

    ctp = vtk.vtkCellDataToPointData()
    ctp.SetInputConnection(cutter.GetOutputPort())
    ctp.PassCellDataOn()
    ctp.Update()
    sliced = ctp.GetOutput()
    velocity_points = sliced.GetPointData().GetArray("U")
    if velocity_points is None or velocity_points.GetNumberOfTuples() != sliced.GetNumberOfPoints():
        raise RuntimeError(f"time {time_value:g}: slice has no complete point-associated U array")

    magnitude = vtk.vtkDoubleArray()
    magnitude.SetName("U_Magnitude")
    magnitude.SetNumberOfComponents(1)
    magnitude.SetNumberOfTuples(velocity_points.GetNumberOfTuples())
    for i in range(velocity_points.GetNumberOfTuples()):
        x, y, z = velocity_points.GetTuple3(i)
        magnitude.SetValue(i, math.hypot(x, y, z))
    sliced.GetPointData().AddArray(magnitude)
    sliced.GetPointData().SetActiveScalars("U_Magnitude")

    banded = vtk.vtkBandedPolyDataContourFilter()
    banded.SetInputData(sliced)
    banded.SetInputArrayToProcess(
        0, 0, 0, vtk.vtkDataObject.FIELD_ASSOCIATION_POINTS, "U_Magnitude"
    )
    banded.SetScalarModeToValue()
    banded.GenerateValues(13, magnitude.GetRange())
    banded.GenerateContourEdgesOff()
    banded.Update()
    contour_cells = banded.GetOutput().GetNumberOfCells()
    if contour_cells == 0:
        raise RuntimeError(f"time {time_value:g}: filled contour filter produced no cells")

    axis_name = "XYZ"[normal_axis]
    print(
        f"PASS time={time_value:g} cells={internal.GetNumberOfCells()} "
        f"points={internal.GetNumberOfPoints()} U={u_association} p={p_association} "
        f"max|U|={speed_max:.6g} m/s slice=normal-{axis_name} "
        f"sliceCells={sliced.GetNumberOfCells()} contourCells={contour_cells}"
    )
    if speed_max > threshold:
        print(
            f"WARNING time={time_value:g}: max|U| exceeds diagnostic threshold "
            f"{threshold:g} m/s. This is a solver/field-quality warning, not a VTK range setting."
        )
    return internal.GetNumberOfCells(), internal.GetNumberOfPoints(), speed_max, contour_cells


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("case_marker", type=Path, help="OpenFOAM case .foam marker file")
    parser.add_argument("--times", type=float, nargs="+", help="Specific physical times to validate")
    parser.add_argument("--all-times", action="store_true",
                        help="Validate every time directory discovered by vtkOpenFOAMReader")
    parser.add_argument("--warning-speed", type=float, default=1.0e4,
                        help="Warn if max velocity exceeds this value in m/s (default: 1e4)")
    args = parser.parse_args()

    marker = args.case_marker.expanduser().resolve()
    if not marker.is_file():
        print(f"ERROR: marker file does not exist: {marker}", file=sys.stderr)
        return 2

    reader = vtk.vtkOpenFOAMReader()
    reader.SetFileName(str(marker))
    reader.SetCreateCellToPoint(True)
    reader.SetCacheMesh(True)
    reader.SetRefresh()
    reader.UpdateInformation()
    for name in ("U", "p", "p_rgh"):
        reader.SetCellArrayStatus(name, 1)
        reader.SetPointArrayStatus(name, 1)
    reader.UpdateInformation()

    time_values = reader.GetTimeValues()
    available = [] if time_values is None else [
        float(time_values.GetValue(i)) for i in range(time_values.GetNumberOfValues())
    ]
    if not available:
        print("ERROR: reader discovered no time values", file=sys.stderr)
        return 3
    if args.times and args.all_times:
        print("ERROR: use either --times or --all-times, not both", file=sys.stderr)
        return 4
    if args.all_times:
        selected = available
    elif args.times:
        selected = args.times
        missing = [value for value in selected if min(available, key=lambda t: abs(t - value)) != value]
        if missing:
            print(f"ERROR: requested times are not exact reader times: {missing}; available={available}", file=sys.stderr)
            return 4
    else:
        nonzero = [value for value in available if value > 0.0]
        selected = []
        if nonzero:
            selected.append(nonzero[0])
            if len(nonzero) > 2:
                selected.append(nonzero[min(1, len(nonzero) // 3)])
            selected.append(nonzero[-1])
        else:
            selected = [available[-1]]
        selected = list(dict.fromkeys(selected))

    print(f"VTK {vtk.vtkVersion.GetVTKVersion()} | case={marker.parent} | availableTimes={len(available)}")
    failures = 0
    last_readable_time = None
    for time_value in selected:
        try:
            validate_time(reader, time_value, args.warning_speed)
            last_readable_time = time_value
        except Exception as exc:  # diagnostics should continue through all requested times
            failures += 1
            print(f"FAIL time={time_value:g}: {exc}", file=sys.stderr)
    if args.all_times:
        print(f"LATEST_VTK_READABLE_TIME: {last_readable_time}")
    if failures:
        print(f"RESULT: {failures}/{len(selected)} requested time(s) failed field or VTK pipeline validation", file=sys.stderr)
        return 1
    print(f"RESULT: all {len(selected)} requested time(s) passed the VTK field/slice/contour pipeline check")
    print("NOTE: passing this script does not establish that the CFD solution is numerically stable or physically valid.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
