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

/** \file t8gui_python.hxx
 * Element data from Python functions the user writes.
 *
 * Every rank starts its own Python interpreter (the one given with --python, so it can be one with numpy or
 * pandas) for the elements it owns. A small runner script, which uses only Python's standard library, reads the
 * code and the elements from stdin, runs the code of both fields in one module, calls setup () once and then
 * element_callback (data, coords, level, element_id, eclass) for every element, and writes the values to stdout.
 * print () in the code goes to stderr, which the interpreter shares with the worker, so it shows up in the log.
 */

#pragma once

#include "t8gui_worker.hxx"

#include <cstdint>
#include <string>
#include <vector>

/** The elements a Python callback is called for. */
struct t8gui_python_elements
{
  std::vector<double> centers; /**< Element centers, 3 per element. */
  std::vector<int32_t> levels; /**< Refinement levels. */
  std::vector<int64_t> ids;    /**< Global element ids. */
  std::vector<uint8_t> shapes; /**< Element shapes (t8_element_shape_t). */
};

/** The code the Setup field starts with. */
extern const char *const t8gui_python_setup_template;

/** The code the Element callback field starts with. */
extern const char *const t8gui_python_element_template;

/** Code for both fields that the dialog offers to start from. */
struct t8gui_python_example
{
  const char *label;   /**< What it does, for the dialog. */
  int components;      /**< Number of values element_callback () returns. */
  const char *setup;   /**< Code that defines setup (). */
  const char *element; /**< Code that defines element_callback (). */
};

/** The examples, the empty templates first. */
const std::vector<t8gui_python_example> &
t8gui_python_examples ();

/** Run the user's code for \a elements. Non-collective.
 * \param [in]  python      The interpreter.
 * \param [in]  setup       Code that defines setup ().
 * \param [in]  element     Code that defines element_callback (data, coords, level, element_id, eclass).
 * \param [in]  components  Number of values element_callback () returns.
 * \param [in]  elements    The elements.
 * \param [out] values      \a components values per element.
 * \param [out] error       Python's traceback, or why Python could not run.
 */
bool
t8gui_python_run (const std::string &python, const std::string &setup, const std::string &element, int components,
                  const t8gui_python_elements &elements, std::vector<double> &values, std::string &error);

/** The interpreter for the GUI: {path, version}, or {error} if it is switched off or does not run. */
t8gui_json
t8gui_python_info (const std::string &python);
