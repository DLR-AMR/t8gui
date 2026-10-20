/*
  This file is part of t8gui, a web-based GUI for t8code.

  t8gui is free software; you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation; either version 2 of the License, or
  (at your option) any later version.

  t8gui is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with t8gui; if not, write to the Free Software Foundation, Inc.,
  51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
*/

#include "t8gui_sources.hxx"

#include <t8_cmesh/t8_cmesh_examples.h>
#include <t8_cmesh/t8_cmesh_io/t8_cmesh_readmshfile.h>
#include <t8_openfoam/t8_openfoam_reader.hxx>
#include <p4est_connectivity.h>
#include <p8est_connectivity.h>

#if T8_ENABLE_VTK
#include <t8_vtk/t8_with_vtk/t8_vtk_reader.hxx>
#endif

#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>
#include <vector>

namespace
{

enum class param_type { integer, real, boolean, eclass };

struct param_spec
{
  const char *name;
  const char *label;
  param_type type;
  double default_value; /**< For eclass parameters: the default eclass. */
  double min_value;
  double max_value;
  std::vector<t8_eclass_t> choices; /**< Allowed eclasses. */
};

using builder_t = std::function<void (t8_cmesh_t *pcmesh, const t8gui_json &p, sc_MPI_Comm comm, int package_id)>;
using checker_t = std::function<std::string (const t8gui_json &p)>;

struct example_spec
{
  const char *id;
  const char *label;
  const char *group;
  const char *description;
  std::vector<param_spec> params;
  builder_t build;
  checker_t check; /**< Optional check of parameter combinations; returns an error message or "". */
};

const std::vector<t8_eclass_t> all_eclasses = { T8_ECLASS_VERTEX, T8_ECLASS_LINE, T8_ECLASS_QUAD,  T8_ECLASS_TRIANGLE,
                                                T8_ECLASS_HEX,    T8_ECLASS_TET,  T8_ECLASS_PRISM, T8_ECLASS_PYRAMID };

const std::vector<t8_eclass_t> pad_eclasses
  = { T8_ECLASS_LINE, T8_ECLASS_QUAD, T8_ECLASS_TRIANGLE, T8_ECLASS_HEX, T8_ECLASS_TET, T8_ECLASS_PRISM };

param_spec
eclass_param (t8_eclass_t default_eclass, const std::vector<t8_eclass_t> &choices = all_eclasses)
{
  return { "eclass", "Element class", param_type::eclass, static_cast<double> (default_eclass), 0, 0, choices };
}

param_spec
int_param (const char *name, const char *label, int def, int min, int max)
{
  return {
    name, label, param_type::integer, static_cast<double> (def), static_cast<double> (min), static_cast<double> (max),
    {}
  };
}

param_spec
real_param (const char *name, const char *label, double def, double min, double max)
{
  return { name, label, param_type::real, def, min, max, {} };
}

param_spec
bool_param (const char *name, const char *label, bool def)
{
  return { name, label, param_type::boolean, def ? 1.0 : 0.0, 0, 1, {} };
}

t8_eclass_t
get_eclass (const t8gui_json &p)
{
  t8_eclass_t eclass = T8_ECLASS_HEX;
  t8gui_eclass_from_name (p.at ("eclass").get<std::string> (), eclass);
  return eclass;
}

int
get_int (const t8gui_json &p, const char *name)
{
  return p.at (name).get<int> ();
}

double
get_real (const t8gui_json &p, const char *name)
{
  return p.at (name).get<double> ();
}

int
get_bool (const t8gui_json &p, const char *name)
{
  return p.at (name).get<bool> () ? 1 : 0;
}

/** Fill a 3 * 2^dim array with the corners of the box [0,sx] x [0,sy] x [0,sz] in t8code's z-order. */
std::vector<double>
box_corners (int dim, double sx, double sy, double sz)
{
  const int num_corners = 1 << dim;
  std::vector<double> corners (3 * num_corners, 0.0);
  for (int i = 0; i < num_corners; ++i) {
    corners[3 * i + 0] = (i & 1) ? sx : 0.0;
    corners[3 * i + 1] = (i & 2) ? sy : 0.0;
    corners[3 * i + 2] = (i & 4) ? sz : 0.0;
  }
  return corners;
}

const std::vector<example_spec> &
examples ()
{
  static const std::vector<example_spec> list = {
    /* ---- Basic ---- */
    { "single_tree",
      "Single tree",
      "Basic",
      "One tree of the chosen element class.",
      { eclass_param (T8_ECLASS_HEX) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_from_class (*c, get_eclass (p), comm);
      },
      nullptr },
    { "hypercube",
      "Unit hypercube",
      "Basic",
      "The unit interval/square/cube built from trees of one class (2 triangles, 6 tets, 2 prisms, 3 pyramids).",
      { eclass_param (T8_ECLASS_HEX), bool_param ("periodic", "Periodic", false) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_hypercube (c, get_eclass (p), comm, 0, 0, get_bool (p, "periodic"));
      },
      [] (const t8gui_json &p) -> std::string {
        const t8_eclass_t eclass = get_eclass (p);
        if (get_bool (p, "periodic") && (eclass == T8_ECLASS_PYRAMID || eclass == T8_ECLASS_VERTEX)) {
          return "periodic hypercubes are not available for vertices and pyramids";
        }
        return "";
      } },
    { "hypercube_pad",
      "Box of hypercubes",
      "Basic",
      "A box subdivided into nx x ny x nz hypercubes, each made of trees of the chosen class.",
      { eclass_param (T8_ECLASS_HEX, pad_eclasses), real_param ("size_x", "Size x", 1.0, 1e-9, 1e9),
        real_param ("size_y", "Size y", 1.0, 1e-9, 1e9), real_param ("size_z", "Size z", 1.0, 1e-9, 1e9),
        int_param ("nx", "Cubes in x", 3, 1, 256), int_param ("ny", "Cubes in y", 2, 1, 256),
        int_param ("nz", "Cubes in z", 2, 1, 256), bool_param ("periodic_x", "Periodic in x", false),
        bool_param ("periodic_y", "Periodic in y", false), bool_param ("periodic_z", "Periodic in z", false),
        bool_param ("axis_aligned", "Axis-aligned geometry (quad/hex only)", false) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        const t8_eclass_t eclass = get_eclass (p);
        const int dim = t8_eclass_to_dimension[eclass];
        const std::vector<double> corners
          = box_corners (dim, get_real (p, "size_x"), get_real (p, "size_y"), get_real (p, "size_z"));
        t8_cmesh_new_hypercube_pad_ext (*c, eclass, comm, corners.data (), get_int (p, "nx"),
                                        dim > 1 ? get_int (p, "ny") : 0, dim > 2 ? get_int (p, "nz") : 0,
                                        get_bool (p, "periodic_x"), dim > 1 ? get_bool (p, "periodic_y") : 0,
                                        dim > 2 ? get_bool (p, "periodic_z") : 0, get_bool (p, "axis_aligned"), 0, 0);
      },
      [] (const t8gui_json &p) -> std::string {
        const t8_eclass_t eclass = get_eclass (p);
        if (get_bool (p, "axis_aligned") && eclass != T8_ECLASS_QUAD && eclass != T8_ECLASS_HEX) {
          return "the axis-aligned geometry is only available for quads and hexes";
        }
        const int dim = t8_eclass_to_dimension[eclass];
        const long long trees_per_cube[T8_ECLASS_COUNT] = { 1, 1, 1, 2, 1, 6, 2, 3 };
        const long long cubes = static_cast<long long> (get_int (p, "nx")) * (dim > 1 ? get_int (p, "ny") : 1)
                                * (dim > 2 ? get_int (p, "nz") : 1);
        if (cubes * trees_per_cube[eclass] > 2000000) {
          return "too many trees (limit 2e6)";
        }
        return "";
      } },
    { "brick_2d",
      "Brick (2D)",
      "Basic",
      "nx x ny quad trees, optionally periodic. The cmesh is partitioned.",
      { int_param ("nx", "Trees in x", 4, 1, 2048), int_param ("ny", "Trees in y", 3, 1, 2048),
        bool_param ("periodic_x", "Periodic in x", false), bool_param ("periodic_y", "Periodic in y", false) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_brick_2d (*c, get_int (p, "nx"), get_int (p, "ny"), get_bool (p, "periodic_x"),
                               get_bool (p, "periodic_y"), comm);
      },
      nullptr },
    { "brick_3d",
      "Brick (3D)",
      "Basic",
      "nx x ny x nz hex trees, optionally periodic. The cmesh is partitioned.",
      { int_param ("nx", "Trees in x", 3, 1, 256), int_param ("ny", "Trees in y", 2, 1, 256),
        int_param ("nz", "Trees in z", 2, 1, 256), bool_param ("periodic_x", "Periodic in x", false),
        bool_param ("periodic_y", "Periodic in y", false), bool_param ("periodic_z", "Periodic in z", false) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_brick_3d (*c, get_int (p, "nx"), get_int (p, "ny"), get_int (p, "nz"), get_bool (p, "periodic_x"),
                               get_bool (p, "periodic_y"), get_bool (p, "periodic_z"), comm);
      },
      nullptr },
    { "row_of_cubes",
      "Row of cubes",
      "Basic",
      "Unit cubes connected along the x-axis.",
      { int_param ("num_trees", "Number of cubes", 8, 1, 100000) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int package_id) {
        t8_cmesh_new_row_of_cubes (*c, get_int (p, "num_trees"), 0, 0, comm, package_id);
      },
      nullptr },
    /* ---- Hybrid ---- */
    { "hypercube_hybrid",
      "Hybrid cube",
      "Hybrid",
      "A unit cube made of 6 tets, 6 prisms and 4 hexes.",
      { bool_param ("periodic", "Periodic", false) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_hypercube_hybrid (*c, comm, get_bool (p, "periodic"));
      },
      nullptr },
    { "hypercube_hybrid_2d",
      "Hybrid square",
      "Hybrid",
      "A unit square made of 2 quads and 4 triangles.",
      {},
      [] (t8_cmesh_t *c, const t8gui_json &, sc_MPI_Comm comm, int) { t8_cmesh_new_hypercube_hybrid_2D (*c, comm); },
      nullptr },
    { "full_hybrid",
      "Full hybrid",
      "Hybrid",
      "One hex, one pyramid, one prism and one tet.",
      {},
      [] (t8_cmesh_t *c, const t8gui_json &, sc_MPI_Comm comm, int) { t8_cmesh_new_full_hybrid (*c, comm); },
      nullptr },
    { "hybrid_gate",
      "Hybrid gate",
      "Hybrid",
      "2 tets, 2 prisms and 1 hex.",
      {},
      [] (t8_cmesh_t *c, const t8gui_json &, sc_MPI_Comm comm, int) { t8_cmesh_new_hybrid_gate (*c, comm); },
      nullptr },
    { "hybrid_gate_deformed",
      "Hybrid gate (deformed)",
      "Hybrid",
      "The hybrid gate with deformed trees.",
      {},
      [] (t8_cmesh_t *c, const t8gui_json &, sc_MPI_Comm comm, int) { t8_cmesh_new_hybrid_gate_deformed (*c, comm); },
      nullptr },
    /* ---- Periodic ---- */
    { "periodic",
      "Periodic unit cube",
      "Periodic",
      "Unit interval, square or cube, periodic in every direction.",
      { int_param ("dim", "Dimension", 2, 1, 3) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_periodic (*c, comm, get_int (p, "dim"));
      },
      nullptr },
    { "periodic_tri",
      "Periodic triangles",
      "Periodic",
      "Unit square of two triangles, periodic in x and y.",
      {},
      [] (t8_cmesh_t *c, const t8gui_json &, sc_MPI_Comm comm, int) { t8_cmesh_new_periodic_tri (*c, comm); },
      nullptr },
    { "periodic_hybrid",
      "Periodic hybrid square",
      "Periodic",
      "Unit square of two quads and four triangles, periodic in x and y.",
      {},
      [] (t8_cmesh_t *c, const t8gui_json &, sc_MPI_Comm comm, int) { t8_cmesh_new_periodic_hybrid (*c, comm); },
      nullptr },
    { "periodic_line",
      "Periodic line",
      "Periodic",
      "A periodic unit interval of three trees.",
      {},
      [] (t8_cmesh_t *c, const t8gui_json &, sc_MPI_Comm comm, int) {
        t8_cmesh_new_periodic_line_more_trees (*c, comm);
      },
      nullptr },
    /* ---- Prisms, pyramids and special cases ---- */
    { "line_zigzag",
      "Zigzag lines",
      "Special",
      "Three connected askew lines.",
      {},
      [] (t8_cmesh_t *c, const t8gui_json &, sc_MPI_Comm comm, int) { t8_cmesh_new_line_zigzag (*c, comm); },
      nullptr },
    { "prism_cake",
      "Prism cake",
      "Special",
      "Prisms arranged around a common edge.",
      { int_param ("num", "Number of prisms", 6, 3, 256) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_prism_cake (*c, comm, get_int (p, "num"));
      },
      nullptr },
    { "prism_cake_funny",
      "Prism cake (oriented)",
      "Special",
      "Six connected, non-canonically oriented prisms.",
      {},
      [] (t8_cmesh_t *c, const t8gui_json &, sc_MPI_Comm comm, int) {
        t8_cmesh_new_prism_cake_funny_oriented (*c, comm);
      },
      nullptr },
    { "prism_deformed",
      "Deformed prism",
      "Special",
      "A single deformed prism.",
      {},
      [] (t8_cmesh_t *c, const t8gui_json &, sc_MPI_Comm comm, int) { t8_cmesh_new_prism_deformed (*c, comm); },
      nullptr },
    { "prism_geometry",
      "Prism geometry",
      "Special",
      "Prisms with a non-trivial geometry.",
      {},
      [] (t8_cmesh_t *c, const t8gui_json &, sc_MPI_Comm comm, int) { t8_cmesh_new_prism_geometry (*c, comm); },
      nullptr },
    { "pyramid_deformed",
      "Deformed pyramid",
      "Special",
      "A single deformed pyramid.",
      {},
      [] (t8_cmesh_t *c, const t8gui_json &, sc_MPI_Comm comm, int) { t8_cmesh_new_pyramid_deformed (*c, comm); },
      nullptr },
    { "pyramid_cake",
      "Pyramid cake",
      "Special",
      "Pyramids arranged in a circle.",
      { int_param ("num", "Number of pyramids", 6, 3, 256) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_pyramid_cake (*c, comm, get_int (p, "num"));
      },
      nullptr },
    { "long_brick_pyramid",
      "Pyramid brick",
      "Special",
      "A row of cubes, each made of pyramids.",
      { int_param ("num_cubes", "Number of cubes", 3, 1, 1000) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_long_brick_pyramid (*c, comm, get_int (p, "num_cubes"));
      },
      nullptr },
    { "tet_orientation_test",
      "Tet orientations",
      "Special",
      "Tetrahedra with every possible face connection and orientation.",
      {},
      [] (t8_cmesh_t *c, const t8gui_json &, sc_MPI_Comm comm, int) { t8_cmesh_new_tet_orientation_test (*c, comm); },
      nullptr },
    /* ---- Curved geometries ---- */
    { "disk",
      "Quadrangulated disk",
      "Curved",
      "A disk of quads with a curved boundary.",
      { real_param ("radius", "Radius", 1.0, 1e-9, 1e9) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_quadrangulated_disk (*c, get_real (p, "radius"), comm);
      },
      nullptr },
    { "sphere_octahedron",
      "Sphere (octahedron)",
      "Curved",
      "Triangulated spherical surface from an octahedron.",
      { real_param ("radius", "Radius", 1.0, 1e-9, 1e9) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_triangulated_spherical_surface_octahedron (*c, get_real (p, "radius"), comm);
      },
      nullptr },
    { "sphere_icosahedron",
      "Sphere (icosahedron)",
      "Curved",
      "Triangulated spherical surface from an icosahedron.",
      { real_param ("radius", "Radius", 1.0, 1e-9, 1e9) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_triangulated_spherical_surface_icosahedron (*c, get_real (p, "radius"), comm);
      },
      nullptr },
    { "sphere_cube_triangles",
      "Sphere (cube, triangles)",
      "Curved",
      "Triangulated spherical surface from a cube.",
      { real_param ("radius", "Radius", 1.0, 1e-9, 1e9) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_triangulated_spherical_surface_cube (*c, get_real (p, "radius"), comm);
      },
      nullptr },
    { "sphere_cube_quads",
      "Sphere (cube, quads)",
      "Curved",
      "Quadrangulated spherical surface.",
      { real_param ("radius", "Radius", 1.0, 1e-9, 1e9) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_quadrangulated_spherical_surface (*c, get_real (p, "radius"), comm);
      },
      nullptr },
    { "shell_prisms_octahedron",
      "Prism shell (octahedron)",
      "Curved",
      "Spherical shell of prisms.",
      { real_param ("inner_radius", "Inner radius", 1.0, 1e-9, 1e9),
        real_param ("thickness", "Shell thickness", 0.25, 1e-9, 1e9), int_param ("levels", "Patch levels", 1, 0, 5),
        int_param ("layers", "Layers", 2, 1, 64) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_prismed_spherical_shell_octahedron (*c, get_real (p, "inner_radius"), get_real (p, "thickness"),
                                                         get_int (p, "levels"), get_int (p, "layers"), comm);
      },
      nullptr },
    { "shell_prisms_icosahedron",
      "Prism shell (icosahedron)",
      "Curved",
      "Spherical shell of prisms.",
      { real_param ("inner_radius", "Inner radius", 1.0, 1e-9, 1e9),
        real_param ("thickness", "Shell thickness", 0.25, 1e-9, 1e9), int_param ("levels", "Patch levels", 1, 0, 5),
        int_param ("layers", "Layers", 2, 1, 64) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_prismed_spherical_shell_icosahedron (*c, get_real (p, "inner_radius"), get_real (p, "thickness"),
                                                          get_int (p, "levels"), get_int (p, "layers"), comm);
      },
      nullptr },
    { "shell_cubed",
      "Cubed shell",
      "Curved",
      "Spherical shell of hexes on the six cube faces.",
      { real_param ("inner_radius", "Inner radius", 1.0, 1e-9, 1e9),
        real_param ("thickness", "Shell thickness", 0.25, 1e-9, 1e9),
        int_param ("trees", "Trees per patch direction", 2, 1, 64), int_param ("layers", "Layers", 2, 1, 64) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_cubed_spherical_shell (*c, get_real (p, "inner_radius"), get_real (p, "thickness"),
                                            get_int (p, "trees"), get_int (p, "layers"), comm);
      },
      nullptr },
    { "cubed_sphere",
      "Cubed sphere",
      "Curved",
      "A full ball of hexes.",
      { real_param ("radius", "Radius", 1.0, 1e-9, 1e9) },
      [] (t8_cmesh_t *c, const t8gui_json &p, sc_MPI_Comm comm, int) {
        t8_cmesh_new_cubed_sphere (*c, get_real (p, "radius"), comm);
      },
      nullptr },
  };
  return list;
}

const example_spec *
find_example (const std::string &id)
{
  for (const example_spec &spec : examples ()) {
    if (id == spec.id) {
      return &spec;
    }
  }
  return nullptr;
}

struct p4est_entry
{
  const char *name;
  int dim;
  const char *description;
};

const std::vector<p4est_entry> p4est_connectivities = {
  { "unit", 2, "Unit square" },
  { "brick23", 2, "2 x 3 brick" },
  { "corner", 2, "Three trees meeting at a corner" },
  { "cubed", 2, "Six trees of a cube surface" },
  { "disk", 2, "Five trees forming a disk" },
  { "disk2d", 2, "Disk (2D embedding)" },
  { "icosahedron", 2, "Icosahedron surface" },
  { "moebius", 2, "Moebius strip" },
  { "periodic", 2, "Periodic unit square" },
  { "pillow", 2, "Two trees glued at their faces" },
  { "rotwrap", 2, "Periodic with rotation" },
  { "shell2d", 2, "Annulus" },
  { "star", 2, "Six trees forming a star" },
  { "bowtie", 2, "Bowtie" },
  { "unit", 3, "Unit cube" },
  { "brick235", 3, "2 x 3 x 5 brick" },
  { "periodic", 3, "Periodic unit cube" },
  { "rotcubes", 3, "Six rotated cubes" },
  { "rotwrap", 3, "Periodic with rotation" },
  { "pillow", 3, "Two trees glued at their faces" },
  { "shell", 3, "Spherical shell (24 trees)" },
  { "sphere", 3, "Solid sphere (13 trees)" },
  { "twocubes", 3, "Two cubes" },
  { "twowrap", 3, "Two cubes, periodic" },
};

/** A setting that t8code applies to a cmesh between t8_cmesh_init and its commit. All options are switches for now.
 * To add one, add an entry to cmesh_options: validation, the GUI's controls and the replay follow from it. */
struct cmesh_option_spec
{
  const char *name;
  const char *label;
  const char *description;
  bool default_value;                           /**< t8code's default. */
  bool debug_only;                              /**< t8code honors the option only in a debug build. */
  void (*apply) (t8_cmesh_t cmesh, bool value); /**< Set the value on an initialized, uncommitted cmesh. */
};

const cmesh_option_spec cmesh_options[] = {
  { "negative_volume_check", "Check for negative volumes",
    "When it commits the cmesh, t8code aborts if a tree has a negative volume (its vertices are in the wrong order).",
    true, true,
    [] (t8_cmesh_t cmesh, bool value) {
      if (!value) {
        t8_cmesh_disable_negative_volume_check (cmesh);
      }
    } },
};

}  // namespace

t8gui_json
t8gui_cmesh_option_catalog ()
{
  t8gui_json catalog = t8gui_json::array ();
  for (const cmesh_option_spec &spec : cmesh_options) {
    t8gui_json option = {
      { "name", spec.name }, { "label", spec.label },           { "description", spec.description },
      { "type", "bool" },    { "default", spec.default_value }, { "effective", !spec.debug_only || t8gui_t8code_debug }
    };
    if (spec.debug_only && !t8gui_t8code_debug) {
      option["note"] = "Only a debug build of t8code applies this option.";
    }
    catalog.push_back (option);
  }
  return catalog;
}

bool
t8gui_cmesh_options_validate (t8gui_json &options, std::string &error)
{
  if (options.is_null ()) {
    options = t8gui_json::object ();
  }
  if (!options.is_object ()) {
    error = "options must be an object";
    return false;
  }
  for (const auto &[name, value] : options.items ()) {
    const auto known = [&name] (const cmesh_option_spec &spec) { return name == spec.name; };
    if (std::none_of (std::begin (cmesh_options), std::end (cmesh_options), known)) {
      error = "unknown cmesh option '" + name + "'";
      return false;
    }
    if (!value.is_boolean ()) {
      error = "cmesh option '" + name + "' must be true or false";
      return false;
    }
  }
  t8gui_json normalized = t8gui_json::object ();
  for (const cmesh_option_spec &spec : cmesh_options) {
    normalized[spec.name] = options.value (spec.name, spec.default_value);
  }
  options = normalized;
  return true;
}

void
t8gui_cmesh_options_apply (t8_cmesh_t cmesh, const t8gui_json &options)
{
  for (const cmesh_option_spec &spec : cmesh_options) {
    spec.apply (cmesh, options.at (spec.name).get<bool> ());
  }
}

t8gui_json
t8gui_example_catalog ()
{
  t8gui_json catalog = t8gui_json::array ();
  for (const example_spec &spec : examples ()) {
    t8gui_json params = t8gui_json::array ();
    for (const param_spec &ps : spec.params) {
      t8gui_json param = { { "name", ps.name }, { "label", ps.label } };
      switch (ps.type) {
      case param_type::integer:
        param["type"] = "int";
        param["default"] = static_cast<int> (ps.default_value);
        param["min"] = static_cast<int> (ps.min_value);
        param["max"] = static_cast<int> (ps.max_value);
        break;
      case param_type::real:
        param["type"] = "real";
        param["default"] = ps.default_value;
        param["min"] = ps.min_value;
        param["max"] = ps.max_value;
        break;
      case param_type::boolean:
        param["type"] = "bool";
        param["default"] = ps.default_value != 0.0;
        break;
      case param_type::eclass: {
        param["type"] = "eclass";
        param["default"] = t8gui_eclass_name (static_cast<t8_eclass_t> (ps.default_value));
        t8gui_json choices = t8gui_json::array ();
        for (const t8_eclass_t eclass : ps.choices) {
          choices.push_back (t8gui_eclass_name (eclass));
        }
        param["choices"] = choices;
        break;
      }
      }
      params.push_back (param);
    }
    catalog.push_back ({ { "id", spec.id },
                         { "label", spec.label },
                         { "group", spec.group },
                         { "description", spec.description },
                         { "params", params } });
  }
  return catalog;
}

t8gui_json
t8gui_p4est_catalog ()
{
  t8gui_json catalog = t8gui_json::array ();
  for (const p4est_entry &entry : p4est_connectivities) {
    catalog.push_back ({ { "name", entry.name }, { "dim", entry.dim }, { "description", entry.description } });
  }
  return catalog;
}

bool
t8gui_example_validate (const std::string &example, t8gui_json &params, std::string &error)
{
  const example_spec *spec = find_example (example);
  if (spec == nullptr) {
    error = "unknown example '" + example + "'";
    return false;
  }
  if (params.is_null ()) {
    params = t8gui_json::object ();
  }
  if (!params.is_object ()) {
    error = "params must be an object";
    return false;
  }
  t8gui_json normalized = t8gui_json::object ();
  for (const param_spec &ps : spec->params) {
    const bool given = params.contains (ps.name);
    const t8gui_json &value = given ? params[ps.name] : t8gui_json ();
    const std::string where = std::string ("parameter '") + ps.name + "'";
    switch (ps.type) {
    case param_type::integer: {
      if (!given) {
        normalized[ps.name] = static_cast<int> (ps.default_value);
        break;
      }
      if (!value.is_number ()) {
        error = where + " must be an integer";
        return false;
      }
      const double v = value.get<double> ();
      if (v != std::floor (v) || v < ps.min_value || v > ps.max_value) {
        error = where + " must be an integer in [" + std::to_string (static_cast<int> (ps.min_value)) + ", "
                + std::to_string (static_cast<int> (ps.max_value)) + "]";
        return false;
      }
      normalized[ps.name] = static_cast<int> (v);
      break;
    }
    case param_type::real: {
      if (!given) {
        normalized[ps.name] = ps.default_value;
        break;
      }
      if (!value.is_number () || !std::isfinite (value.get<double> ()) || value.get<double> () < ps.min_value
          || value.get<double> () > ps.max_value) {
        error = where + " must be a number in [" + std::to_string (ps.min_value) + ", " + std::to_string (ps.max_value)
                + "]";
        return false;
      }
      normalized[ps.name] = value.get<double> ();
      break;
    }
    case param_type::boolean:
      if (!given) {
        normalized[ps.name] = ps.default_value != 0.0;
        break;
      }
      if (!value.is_boolean ()) {
        error = where + " must be true or false";
        return false;
      }
      normalized[ps.name] = value.get<bool> ();
      break;
    case param_type::eclass: {
      if (!given) {
        normalized[ps.name] = t8gui_eclass_name (static_cast<t8_eclass_t> (ps.default_value));
        break;
      }
      t8_eclass_t eclass;
      if (!value.is_string () || !t8gui_eclass_from_name (value.get<std::string> (), eclass)
          || std::find (ps.choices.begin (), ps.choices.end (), eclass) == ps.choices.end ()) {
        error = where + " is not an allowed element class";
        return false;
      }
      normalized[ps.name] = t8gui_eclass_name (eclass);
      break;
    }
    }
  }
  if (spec->check) {
    error = spec->check (normalized);
    if (!error.empty ()) {
      return false;
    }
  }
  params = normalized;
  return true;
}

t8_cmesh_t
t8gui_example_build (const t8gui_worker &worker, const std::string &example, const t8gui_json &params,
                     const t8gui_json &options)
{
  const example_spec *spec = find_example (example);
  T8_ASSERT (spec != nullptr);
  t8_cmesh_t cmesh;
  t8_cmesh_init (&cmesh);
  t8gui_cmesh_options_apply (cmesh, options);
  spec->build (&cmesh, params, worker.comm, worker.package_id);
  return cmesh;
}

t8_cmesh_t
t8gui_msh_read (const std::string &path, int dim, bool use_cad, const t8gui_json &options, sc_MPI_Comm comm)
{
  /* t8code appends ".msh" to the prefix itself. The server guarantees the extension. */
  const std::string prefix = path.substr (0, path.size () - 4);
  t8_cmesh_t cmesh;
  t8_cmesh_init (&cmesh);
  t8gui_cmesh_options_apply (cmesh, options);
  /* partition = 1 with master 0: only rank 0 parses the file and a failure is known on all ranks. */
  t8_cmesh_from_msh_file (&cmesh, prefix.c_str (), 1, comm, dim, 0, use_cad ? 1 : 0);
  return cmesh;
}

t8_cmesh_t
t8gui_openfoam_read (const std::string &path, sc_MPI_Comm comm)
{
  /* Every rank reads the whole case and builds the same replicated cmesh. */
  t8_openfoam_reader reader (path, comm);
  return reader.read ();
}

bool
t8gui_p4est_validate (const std::string &name, int dim, std::string &error)
{
  for (const p4est_entry &entry : p4est_connectivities) {
    if (name == entry.name && dim == entry.dim) {
      return true;
    }
  }
  error = "unknown p4est connectivity '" + name + "' for dimension " + std::to_string (dim);
  return false;
}

t8_cmesh_t
t8gui_p4est_build (const std::string &name, int dim, const t8gui_json &options, sc_MPI_Comm comm)
{
  t8_cmesh_t cmesh;
  t8_cmesh_init (&cmesh);
  t8gui_cmesh_options_apply (cmesh, options);
  if (dim == 2) {
    p4est_connectivity_t *conn = p4est_connectivity_new_byname (name.c_str ());
    t8_cmesh_new_from_p4est (cmesh, conn, comm, 0);
    p4est_connectivity_destroy (conn);
  }
  else {
    p8est_connectivity_t *conn = p8est_connectivity_new_byname (name.c_str ());
    t8_cmesh_new_from_p8est (cmesh, conn, comm, 0);
    p8est_connectivity_destroy (conn);
  }
  return cmesh;
}

bool
t8gui_have_vtk ()
{
#if T8_ENABLE_VTK
  return true;
#else
  return false;
#endif
}

bool
t8gui_have_occ ()
{
#if T8_ENABLE_OCC
  return true;
#else
  return false;
#endif
}

t8_cmesh_t
t8gui_vtk_read ([[maybe_unused]] const t8gui_worker &worker, [[maybe_unused]] const std::string &path)
{
#if T8_ENABLE_VTK
  vtk_file_type_t type = VTK_SERIAL_FILE;
  const auto ends_with = [&path] (const char *suffix) {
    const std::string s (suffix);
    return path.size () >= s.size () && path.compare (path.size () - s.size (), s.size (), s) == 0;
  };
  if (ends_with (".vtp")) {
    type = VTK_POLYDATA_FILE;
  }
  else if (ends_with (".pvtu")) {
    type = VTK_PARALLEL_UNSTRUCTURED_FILE;
  }
  else if (ends_with (".pvtp")) {
    type = VTK_PARALLEL_POLYDATA_FILE;
  }
  return t8_vtk_reader_cmesh (path.c_str (), 0, 0, worker.comm, type, worker.package_id, 0);
#else
  return nullptr;
#endif
}
