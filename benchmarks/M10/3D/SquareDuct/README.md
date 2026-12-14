# M10 benchmark — fully 3D square duct

A 2.0 m long square duct with 0.02 m × 0.02 m cross-section, no-slip on all four duct walls, pressure-driven inlet/outlet, one fluid region, and a 120 × 24 × 24 hexahedral mesh. This is a fully 3D volume mesh: unlike the 2D cases, there is no `empty` or spanwise symmetry boundary. Kinematic viscosity is 1e-5 m²/s and the inlet-to-outlet kinematic pressure difference is 0.06 m²/s².

A centreline profile is sampled at x=1.0 m and z=0.01 m. The reference is the fully developed analytical solution for a rectangular duct, evaluated at the mid-span plane. The exact-series comparator is `scripts/compare_rectangular_duct.py`. The x=1 m sample is downstream of the nominal laminar hydrodynamic entrance length for the intended Reynolds-number range, but the actual profile must still demonstrate development independence before being accepted as fully developed.

The benchmark is intended to test 3D mesh generation, all-wall no-slip treatment, case execution, field output and M8/M9 integration. Review `checkMesh`, residuals, flow balance and profile error; refine the axial/cross-sectional grid and sampling station if required.
