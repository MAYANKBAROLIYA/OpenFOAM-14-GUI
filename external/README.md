# External dependencies

No third-party source is vendored in Phase 0 or Phase 1. The Qt 6.12 Widgets SDK is consumed as an installed CMake package from the MSVC 2022 64-bit Qt kit.

Future dependencies should be added only after checking Windows/MSVC compatibility, licence, package provenance, binary distribution requirements and reproducible version pinning. VTK is planned for the later embedded visualization phase; it is not required by the current interface shell. Keep generated build output outside this directory.
