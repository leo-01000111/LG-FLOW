// A quarter of a sphere of diameter 1 in a box of 15 x 5 x 5, for cases/sphere/case_re100.cfg.
// To make the mesh again: gmsh -3 -format msh22 sphere.geo
SetFactory("Built-in");
R = 0.5; W = 5; X0 = -5; X1 = 10;
Point(1) = {0, 0, 0};
Point(2) = {-R, 0, 0}; Point(3) = {0, R, 0}; Point(4) = {R, 0, 0}; Point(5) = {0, 0, R};
Point(11) = {X0, 0, 0}; Point(12) = {X1, 0, 0}; Point(13) = {X1, W, 0}; Point(14) = {X0, W, 0};
Point(21) = {X0, 0, W}; Point(22) = {X1, 0, W}; Point(23) = {X1, W, W}; Point(24) = {X0, W, W};
Circle(1) = {2, 1, 3}; Circle(2) = {3, 1, 4}; Circle(3) = {2, 1, 5}; Circle(4) = {5, 1, 4};
Circle(5) = {3, 1, 5};
Line(11) = {11, 2}; Line(12) = {4, 12}; Line(13) = {12, 13}; Line(14) = {13, 14}; Line(15) = {14, 11};
Line(21) = {21, 22}; Line(22) = {22, 23}; Line(23) = {23, 24}; Line(24) = {24, 21};
Line(31) = {11, 21}; Line(32) = {12, 22}; Line(33) = {13, 23}; Line(34) = {14, 24};
Curve Loop(1) = {11, 1, 2, 12, 13, 14, 15}; Plane Surface(1) = {1};       // z = 0
Curve Loop(2) = {11, 3, 4, 12, 32, -21, -31}; Plane Surface(2) = {2};     // y = 0
Curve Loop(3) = {21, 22, 23, 24}; Plane Surface(3) = {3};                 // z = W
Curve Loop(4) = {-14, 33, 23, -34}; Plane Surface(4) = {4};               // y = W
Curve Loop(5) = {-15, 34, 24, -31}; Plane Surface(5) = {5};               // inlet
Curve Loop(6) = {13, 33, -22, -32}; Plane Surface(6) = {6};               // outlet
Curve Loop(7) = {1, 5, -3}; Surface(7) = {7};
Curve Loop(8) = {2, -4, -5}; Surface(8) = {8};
Surface Loop(1) = {1, 2, 3, 4, 5, 6, 7, 8}; Volume(1) = {1};
Physical Surface("inlet") = {5};
Physical Surface("outlet") = {6};
Physical Surface("sides") = {3, 4};
Physical Surface("symmetry") = {1, 2};
Physical Surface("sphere") = {7, 8};
Physical Volume("fluid") = {1};

// Small cells at the sphere and behind it, larger ones away from it.
SPHERE = 0.09; WAKE = 0.2; FAR = 1.2;
Field[1] = Distance; Field[1].SurfacesList = {7, 8}; Field[1].Sampling = 40;
Field[2] = Threshold; Field[2].InField = 1;
Field[2].SizeMin = SPHERE; Field[2].SizeMax = FAR; Field[2].DistMin = 0.1; Field[2].DistMax = 4.5;
Field[3] = Cylinder; Field[3].XCenter = 1.6; Field[3].YCenter = 0; Field[3].ZCenter = 0;
Field[3].XAxis = 1.6; Field[3].YAxis = 0; Field[3].ZAxis = 0; Field[3].Radius = 0.8;
Field[3].VIn = WAKE; Field[3].VOut = FAR;
Field[4] = Min; Field[4].FieldsList = {2, 3};
Background Field = 4;
Mesh.MeshSizeExtendFromBoundary = 0; Mesh.MeshSizeFromPoints = 0; Mesh.MeshSizeFromCurvature = 0;
