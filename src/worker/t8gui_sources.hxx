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

/** \file t8gui_sources.hxx
 * Everything that creates a cmesh: t8code's example meshes, Gmsh files, OpenFOAM cases, p4est connectivities and
 * VTK files.
 *
 * Each source has a validation function that runs on rank 0 before the command is broadcast (it fills in
 * defaults and rejects anything that would make t8code abort or misbehave) and a construction function that
 * runs collectively on all ranks.
 *
 * The sources that initialize the cmesh in t8gui (examples, Gmsh files, p4est connectivities) also take cmesh
 * options, which are set before t8code fills and commits the cmesh. t8code's OpenFOAM and VTK readers initialize
 * the cmesh themselves, so they take none.
 */

#pragma once

#include "t8gui_worker.hxx"

#include <string>

/** The catalog of example cmeshes with their parameters, as sent to the GUI. */
t8gui_json
t8gui_example_catalog ();

/** The catalog of p4est/p8est built-in connectivities. */
t8gui_json
t8gui_p4est_catalog ();

/** The catalog of cmesh options, as sent to the GUI: [{name, label, description, type ("bool"), default (t8code's),
 * effective (false if this t8code ignores the option), note (why, if not effective)}]. */
t8gui_json
t8gui_cmesh_option_catalog ();

/** Validate and complete cmesh options. Non-collective.
 * \param [in,out] options  {name: value}; missing options are filled with their defaults.
 * \param [out]    error    Reason for rejection (an unknown option or a value of the wrong type).
 * \return true if the options can be applied.
 */
bool
t8gui_cmesh_options_validate (t8gui_json &options, std::string &error);

/** Set validated cmesh options on an initialized, uncommitted cmesh. */
void
t8gui_cmesh_options_apply (t8_cmesh_t cmesh, const t8gui_json &options);

/** Validate and complete the parameters of an example. Non-collective.
 * \param [in]     example  Id of the example.
 * \param [in,out] params   Parameters; missing ones are filled with defaults.
 * \param [out]    error    Reason for rejection.
 * \return true if the example can be built.
 */
bool
t8gui_example_validate (const std::string &example, t8gui_json &params, std::string &error);

/** Build an example cmesh from validated parameters and cmesh options. Collective. */
t8_cmesh_t
t8gui_example_build (const t8gui_worker &worker, const std::string &example, const t8gui_json &params,
                     const t8gui_json &options);

/** Read a Gmsh file (ASCII MSH 4.x). Only rank 0 parses the file; failure is reported on all ranks.
 * \return the cmesh or nullptr. Collective. */
t8_cmesh_t
t8gui_msh_read (const std::string &path, int dim, bool use_cad, const t8gui_json &options, sc_MPI_Comm comm);

/** Read the mesh of an OpenFOAM case (constant/polyMesh next to the .foam file \a path). Every rank reads the files.
 * \return the replicated cmesh or nullptr. Collective. */
t8_cmesh_t
t8gui_openfoam_read (const std::string &path, sc_MPI_Comm comm);

/** Validate a p4est/p8est connectivity name. Non-collective. */
bool
t8gui_p4est_validate (const std::string &name, int dim, std::string &error);

/** Build a cmesh from a p4est (dim 2) or p8est (dim 3) built-in connectivity with validated cmesh options.
 * Collective. */
t8_cmesh_t
t8gui_p4est_build (const std::string &name, int dim, const t8gui_json &options, sc_MPI_Comm comm);

/** Whether the linked t8code can read VTK files. */
bool
t8gui_have_vtk ();

/** Whether the linked t8code supports CAD geometries. */
bool
t8gui_have_occ ();

/** Whether the linked t8code was built with Eigen (RBF mesh deformation). */
bool
t8gui_have_eigen ();

/** Whether the linked t8code was built with Gmsh (Delaunay graph mapping mesh deformation). */
bool
t8gui_have_gmsh ();

/** Read a VTK file (.vtu, .vtp, .pvtu, .pvtp) if t8code was built with VTK. Collective. */
t8_cmesh_t
t8gui_vtk_read (const t8gui_worker &worker, const std::string &path);
