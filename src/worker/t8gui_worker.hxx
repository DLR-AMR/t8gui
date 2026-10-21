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

/** \file t8gui_worker.hxx
 * State of the t8code worker: the pipeline objects (cmeshes and forests) and the refinement schemes.
 *
 * Every rank executes every command, so every rank holds the same list of objects. The t8code handles inside
 * the objects are distributed as usual.
 */

#pragma once

#include <t8.h>
#include <t8_cmesh/t8_cmesh.h>
#include <t8_forest/t8_forest_general.h>
#include <t8_schemes/t8_scheme.hxx>

#include <nlohmann/json.hpp>

#include <map>
#include <string>
#include <vector>

using t8gui_json = nlohmann::json;

/** t8code defines T8_ENABLE_DEBUG (publicly) when it is built in debug mode: no optimization, many checks. */
#if T8_ENABLE_DEBUG
constexpr bool t8gui_t8code_debug = true;
#else
constexpr bool t8gui_t8code_debug = false;
#endif

/** The kind of a pipeline object. */
enum class t8gui_object_kind { cmesh, forest };

/** The refinement schemes a forest can be built with. */
enum class t8gui_scheme_kind {
  default_scheme = 0, /**< t8_scheme_new_default */
  standalone = 1,     /**< t8_scheme_new_standalone */
  subelement = 2      /**< t8_scheme_new_subelement (hanging node resolution for quads and triangles) */
};

/** Name of a scheme kind as used in the JSON protocol. */
const char *
t8gui_scheme_name (t8gui_scheme_kind kind);

/** Parse a scheme name. \return true on success. */
bool
t8gui_scheme_from_name (const std::string &name, t8gui_scheme_kind &kind);

/** Name of a shape/eclass as used in the JSON protocol ("vertex", "line", ..., "pyramid"). */
const char *
t8gui_eclass_name (t8_eclass_t eclass);

/** Parse an eclass name. \return true on success. */
bool
t8gui_eclass_from_name (const std::string &name, t8_eclass_t &eclass);

/** A field of element data: \a components doubles per local leaf element, in the forest's leaf order. */
struct t8gui_element_data
{
  std::string name;
  int components = 1;
  std::vector<double> values;
  t8gui_json generator; /**< How the values were created: {kind, params}. */
};

/** One cmesh or forest of the pipeline. */
struct t8gui_object
{
  int id = 0;
  t8gui_object_kind kind = t8gui_object_kind::cmesh;
  std::string name;
  int parent = -1;              /**< Object this one was derived from, -1 for sources. */
  t8gui_json source;            /**< The normalized command that created the object. */
  t8gui_json info;              /**< Summary computed collectively at creation, identical on all ranks. */
  t8_cmesh_t cmesh = nullptr;   /**< Owned reference (cmesh objects). */
  t8_forest_t forest = nullptr; /**< Owned reference (forest objects). */
  t8gui_scheme_kind scheme = t8gui_scheme_kind::default_scheme;
  bool has_ghosts = false;            /**< The forest was built with a face ghost layer. */
  bool has_subelements = false;       /**< The forest contains subelements (most queries are unavailable then). */
  bool balanced = false;              /**< The forest is known to be 2:1 balanced. */
  std::vector<t8_gloidx_t> ghost_ids; /**< Global ids of the ghost leaves, filled on demand (collectively). */
  bool ghost_ids_valid = false;
  std::vector<t8gui_element_data> data; /**< Element data of a forest (see t8gui_element_data.hxx). */
  int data_revision = 0;                /**< Counts the changes of \a data, so the GUI knows when to reload. */
};

/** The worker: MPI context, pipeline objects and schemes. */
struct t8gui_worker
{
  sc_MPI_Comm comm = sc_MPI_COMM_NULL; /**< Communicator for t8code. */
  sc_MPI_Comm ctrl = sc_MPI_COMM_NULL; /**< Duplicate of \a comm for the worker's own traffic. */
  int rank = 0;
  int size = 1;
  int package_id = -1;               /**< libsc package id of t8gui (for cmesh attributes). */
  long long max_elements = 50000000; /**< Refuse uniform refinements that would exceed this many elements. */
  std::string python = "python3";    /**< Interpreter for Python element data; empty if switched off. */
  std::map<int, t8gui_object> objects;
  int next_id = 1;

  /** Return a new reference to a scheme; the caller passes it on to a forest, which takes ownership. */
  const t8_scheme *
  scheme_reference (t8gui_scheme_kind kind);

  /** Borrow a scheme without taking a reference (for queries). */
  const t8_scheme *
  scheme (t8gui_scheme_kind kind);

  /** \return the object with the given id or nullptr. */
  t8gui_object *
  find (int id);

  /** Add an object and assign it the next id. \return the stored object. */
  t8gui_object &
  add (t8gui_object &&object);

  /** Release one object's t8code references and remove it. */
  void
  remove (int id);

  /** Release all objects and schemes. Must be called before sc_finalize. */
  void
  release_all ();

 private:
  const t8_scheme *schemes[3] = { nullptr, nullptr, nullptr };
};

/** Metadata of an object as sent to the server (no geometry). */
t8gui_json
t8gui_object_meta (const t8gui_object &object);
