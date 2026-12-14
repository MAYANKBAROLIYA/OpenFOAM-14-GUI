// CFD Workbench Milestone 3 — reference 3D rectangular duct.
// Open with Gmsh or select this .geo file in Geometry > Generate Gmsh Mesh.
// Model units are metres. This is a simple, axis-aligned single-fluid domain.

SetFactory("OpenCASCADE");

L = 2.0;
H = 0.20;
W = 0.20;
lc = 0.05;

Box(1) = {0, 0, 0, L, H, W};

// Identify the end caps using a tolerance relative to the model size.
eps = 1e-7 * (L + H + W + 1);
surfaces() = Boundary{ Volume{1}; };
inlet() = Surface In BoundingBox {-eps, -eps, -eps, eps, H + eps, W + eps};
outlet() = Surface In BoundingBox {L - eps, -eps, -eps, L + eps, H + eps, W + eps};
walls() = surfaces();
walls() -= inlet();
walls() -= outlet();

Physical Volume("fluid") = {1};
Physical Surface("inlet") = {inlet()};
Physical Surface("outlet") = {outlet()};
Physical Surface("walls") = {walls()};

Mesh.MeshSizeMin = lc;
Mesh.MeshSizeMax = lc;
