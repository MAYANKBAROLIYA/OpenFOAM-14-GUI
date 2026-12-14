// Schäfer-Turek / FeatFlow DFG 2D-1 cylinder benchmark, Re=20.
// Gmsh extrudes the planar fluid region by one layer (0.001 m) so
// gmshToFoam can create a valid 3D polyMesh with frontAndBack empty.
SetFactory("Built-in");

L = 2.2;
H = 0.41;
xc = 0.2;
yc = 0.2;
R = 0.05;
thickness = 0.001;
eps = 1e-6;

// Outer channel boundary (counter-clockwise).
Point(1) = {0, 0, 0, 0.005};
Point(2) = {L, 0, 0, 0.008};
Point(3) = {L, H, 0, 0.008};
Point(4) = {0, H, 0, 0.005};
Line(1) = {1, 2}; // bottom
Line(2) = {2, 3}; // outlet
Line(3) = {3, 4}; // top
Line(4) = {4, 1}; // inlet
Curve Loop(1) = {1, 2, 3, 4};

// Circular obstacle. The hole loop is reversed relative to the outer loop.
Point(5) = {xc, yc, 0, 0.0025};
Point(6) = {xc + R, yc, 0, 0.0025};
Point(7) = {xc, yc + R, 0, 0.0025};
Point(8) = {xc - R, yc, 0, 0.0025};
Point(9) = {xc, yc - R, 0, 0.0025};
Circle(5) = {6, 5, 7};
Circle(6) = {7, 5, 8};
Circle(7) = {8, 5, 9};
Circle(8) = {9, 5, 6};
Curve Loop(2) = {-8, -7, -6, -5};
Plane Surface(1) = {1, 2};

// A single through-thickness cell layer is the standard OpenFOAM 2D setup.
extruded[] = Extrude {0, 0, thickness} {
  Surface{1};
  Layers{1};
  Recombine;
};

// Uniform background spacing with a cylinder-scale resolution of ~20 cells/D.
Mesh.Algorithm = 6;
Mesh.MeshSizeMin = 0.0025;
Mesh.MeshSizeMax = 0.005;
Mesh.MshFileVersion = 2.2;
Mesh.Binary = 0;
Mesh.SaveAll = 0;

// Extrusion result: top surface, volume, then lateral faces. Use geometric
// bounding boxes to assign robust physical patch names independent of tags.
inlet() = Surface In BoundingBox{-eps, -eps, -eps, eps, H + eps, thickness + eps};
outlet() = Surface In BoundingBox{L - eps, -eps, -eps, L + eps, H + eps, thickness + eps};
bottomWall() = Surface In BoundingBox{-eps, -eps, -eps, L + eps, eps, thickness + eps};
topWall() = Surface In BoundingBox{-eps, H - eps, -eps, L + eps, H + eps, thickness + eps};
cylinderWall() = Surface In BoundingBox{xc - R - eps, yc - R - eps, -eps, xc + R + eps, yc + R + eps, thickness + eps};

Physical Volume("fluid", 1) = {extruded[1]};
Physical Surface("frontAndBack", 2) = {1, extruded[0]};
Physical Surface("inlet", 3) = {inlet()};
Physical Surface("outlet", 4) = {outlet()};
Physical Surface("walls", 5) = {bottomWall[], topWall[]};
Physical Surface("cylinder", 6) = {cylinderWall()};
