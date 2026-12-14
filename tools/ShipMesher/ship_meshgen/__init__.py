"""Parametric ship CFD meshing helper for OpenFOAM Foundation v14."""

__version__ = "0.1.0"

from .generator import generate_case

__all__ = ["generate_case", "__version__"]
